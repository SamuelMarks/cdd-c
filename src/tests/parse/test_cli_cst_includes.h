/**
 * @file test_cli_cst_includes.h
 * @brief Local template includes, depfiles, escaped includes, C++ fragments,
 * and DLL export CLI tests.
 */

#ifndef TEST_CLI_CST_INCLUDES_H
#define TEST_CLI_CST_INCLUDES_H

/* clang-format off */
#include "parse/test_cli_cst.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies `--transform-local-includes` propagates parent TU `#include`
 * and `#define` macro context into mid-file included `.c` / `.inc` template
 * sources (e.g. `xatonum_template.c` and nested `unxz/xz_dec_stream.c`).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_transform_local_c_template_includes(void) {
  char *args[8];
  char *tmpl_out = NULL;
  char *xz_out = NULL;
  size_t out_sz = 0;

  g_cdd_last_alloc_err = makedir("test_tmpl_root");
  g_cdd_last_alloc_err = makedir("test_tmpl_root/inc");
  g_cdd_last_alloc_err = makedir("test_tmpl_root/unxz");

  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/inc/libbb.h",
                          "#define bb_isspace(a) ({ unsigned char _c = (a) - "
                          "9; _c == 23 || _c <= 4; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/xz_private.h",
                          "#define get_le32(p) ({ const unsigned char *_b = "
                          "(const unsigned char *)(p); (unsigned)_b[0]; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/xatonum_template.c",
                          "int parse_num(int c) { return bb_isspace(c); }\n"
                          "#include \"unxz/xz_dec_stream.c\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_tmpl_root/unxz/xz_dec_stream.c",
                    "unsigned rd32(const void *p, int c) { return get_le32(p) "
                    "+ (unsigned)bb_isspace(c); }\n"
                    "#include \"tail.inc\"\n"
                    "#include \"noext_hdr\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/tail.inc",
                          "int inc_fn(int c) { return bb_isspace(c); }\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/noext_hdr", "int noext_v;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_tmpl_root/xatonum.c",
                                         "#include \"libbb.h\"\n"
                                         "#include \"unxz/xz_private.h\"\n"
                                         "#include \"xatonum_template.c\"\n"));

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--with-auto-win-msvc");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_tmpl_root");
  args[4] = cdd_test_mut_str("--out-dir=test_tmpl_out");
  args[5] = cdd_test_mut_str("-Itest_tmpl_root/inc");
  args[6] = cdd_test_mut_str("test_tmpl_root/xatonum.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_tmpl_out/xatonum_template.c",
                                        "rb", &tmpl_out, &out_sz));
  ASSERT(tmpl_out != NULL);
  ASSERT(strstr(tmpl_out, "bb_isspace(") == NULL);
  ASSERT(strstr(tmpl_out, "({") == NULL);
  C_CDD_FREE(tmpl_out);

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_tmpl_out/unxz/xz_dec_stream.c",
                                        "rb", &xz_out, &out_sz));
  ASSERT(xz_out != NULL);
  ASSERT(strstr(xz_out, "get_le32(") == NULL);
  ASSERT(strstr(xz_out, "bb_isspace(") == NULL);
  ASSERT(strstr(xz_out, "({") == NULL);
  C_CDD_FREE(xz_out);

  /* Exercise `with_auto_win_msvc` pipeline without `CDD_PASS_MACROS` */
  {
    cdd_cst_tree_t *pt = NULL;
    cdd_transform_config_t pcfg;
    memset(&pcfg, 0, sizeof(pcfg));
    pcfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;\n"), &pt));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(pt, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &pcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(pt));
  }

#ifdef CDD_BUILD_TESTS
  {
    int k;
    char *mini_args[5];
    for (k = 1; k <= 30; k++) {
      cdd_cst_tree_t *rt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int x;\n"), &rt));
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err =
          cdd_transform_pipeline(rt, CDD_PASS_MACROS | CDD_PASS_GNU, NULL);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_tmpl_root/mini_t.c", "int mt_x;\n"));
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_tmpl_root/mini_p.c",
                                           "#include \"mini_t.c\"\n"));
    mini_args[0] = cdd_test_mut_str("--passes=macros");
    mini_args[1] = cdd_test_mut_str("--transform-local-includes");
    mini_args[2] = cdd_test_mut_str("--root-dir=test_tmpl_root");
    mini_args[3] = cdd_test_mut_str("--out-dir=test_tmpl_out");
    mini_args[4] = cdd_test_mut_str("test_tmpl_root/mini_p.c");
    for (k = 1; k <= 80; k++) {
      cdd_c_error_t orc;
      g_cdd_alloc_fail = k;
      orc = cli_cst_transform_pipeline_main(5, mini_args);
      g_cdd_alloc_fail = 0;
      if (orc == CDD_C_SUCCESS)
        break;
    }
    remove("test_tmpl_out/mini_t.c");
    remove("test_tmpl_out/mini_p.c");
    remove("test_tmpl_root/mini_t.c");
    remove("test_tmpl_root/mini_p.c");
  }
#endif

  remove("test_tmpl_out/unxz/tail.inc");
  remove("test_tmpl_out/unxz/noext_hdr");
  remove("test_tmpl_root/unxz/tail.inc");
  remove("test_tmpl_root/unxz/noext_hdr");

  remove("test_tmpl_out/inc/libbb.h");
  remove("test_tmpl_out/unxz/xz_private.h");
  remove("test_tmpl_out/unxz/xz_dec_stream.c");
  remove("test_tmpl_out/xatonum_template.c");
  remove("test_tmpl_out/xatonum.c");
  remove("test_tmpl_root/inc/libbb.h");
  remove("test_tmpl_root/unxz/xz_private.h");
  remove("test_tmpl_root/unxz/xz_dec_stream.c");
  remove("test_tmpl_root/xatonum_template.c");
  remove("test_tmpl_root/xatonum.c");
#ifdef _WIN32
  _rmdir("test_tmpl_out/inc");
  _rmdir("test_tmpl_out/unxz");
  _rmdir("test_tmpl_out");
  _rmdir("test_tmpl_root/inc");
  _rmdir("test_tmpl_root/unxz");
  _rmdir("test_tmpl_root");
#else
  rmdir("test_tmpl_out/inc");
  rmdir("test_tmpl_out/unxz");
  rmdir("test_tmpl_out");
  rmdir("test_tmpl_root/inc");
  rmdir("test_tmpl_root/unxz");
  rmdir("test_tmpl_root");
#endif
  PASS();
}

/**
 * @brief Verifies C++ source/header detection (`is_cxx_filepath`) and
 * `cdd_transform_cxx_pipeline` across `.cc`, `.cpp`, `.cxx`, `.hh`, `.hpp`,
 * and `.hxx` extensions including OOM and step-fail paths.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_cxx_pipeline_and_extensions(void) {
  static const char *const k_exts[] = {".cc", ".cpp", ".cxx",
                                       ".hh", ".hpp", ".hxx"};
  static const char k_cxx_src[] =
      "struct Writer { int (*write)(int); void nop() const override {} };\n"
      "int lex_ch(int c, struct Writer *w) {\n"
      "  switch (c) {\n"
      "    case 'a' ... 'c': return w->write(c);\n"
      "    default: return 0;\n"
      "  }\n"
      "}\n";
  size_t ei;
  char *args[6];

  g_cdd_last_alloc_err = makedir("test_cxx_in");
  for (ei = 0; ei < sizeof(k_exts) / sizeof(k_exts[0]); ei++) {
    char in_p[64];
    char out_p[64];
    char *emitted = NULL;
    size_t esz = 0;
    CDD_SNPRINTF(in_p, sizeof(in_p), "test_cxx_in/unit%s", k_exts[ei]);
    CDD_SNPRINTF(out_p, sizeof(out_p), "test_cxx_out/unit%s", k_exts[ei]);
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(in_p, k_cxx_src));
    args[0] = cdd_test_mut_str("--passes=gnu,msvc_port");
    args[1] = cdd_test_mut_str("--with-auto-win-msvc");
    args[2] = cdd_test_mut_str("--bsd-compat");
    args[3] = cdd_test_mut_str("--root-dir=test_cxx_in");
    args[4] = cdd_test_mut_str("--out-dir=test_cxx_out");
    args[5] = in_p;
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
    ASSERT_EQ(CDD_C_SUCCESS, read_to_file(out_p, "rb", &emitted, &esz));
    ASSERT(emitted != NULL);
    ASSERT(strstr(emitted, "case 'b':") != NULL);
    ASSERT(strstr(emitted, "(w->write)(c)") != NULL);
    ASSERT(strstr(emitted, "override") != NULL);
    C_CDD_FREE(emitted);
    remove(out_p);
  }

  /* Cover pass combinations: msvc_port-only, gnu-only, none */
  args[0] = cdd_test_mut_str("--passes=msvc_port");
  args[5] = cdd_test_mut_str("test_cxx_in/unit.cc");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

  args[0] = cdd_test_mut_str("--passes=gnu");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

  args[0] = cdd_test_mut_str("--passes=none");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    args[0] = cdd_test_mut_str("--passes=gnu,msvc_port");
    for (fk = 1; fk <= 150; fk++) {
      cdd_c_error_t rc_f;
      g_cdd_alloc_fail = fk;
      rc_f = cli_cst_transform_pipeline_main(6, args);
      g_cdd_alloc_fail = 0;
      if (rc_f == CDD_C_SUCCESS)
        break;
    }
    remove("test_cxx_out/unit.cc");
    for (fk = 1; fk <= 220; fk++) {
      cdd_c_error_t rc_f;
      g_cdd_step_fail = fk;
      rc_f = cli_cst_transform_pipeline_main(6, args);
      g_cdd_step_fail = 0;
      if (rc_f == CDD_C_SUCCESS)
        break;
    }
    remove("test_cxx_out/unit.cc");
  }
#endif

  for (ei = 0; ei < sizeof(k_exts) / sizeof(k_exts[0]); ei++) {
    char in_p[64];
    CDD_SNPRINTF(in_p, sizeof(in_p), "test_cxx_in/unit%s", k_exts[ei]);
    remove(in_p);
  }
#ifdef _WIN32
  _rmdir("test_cxx_out/test_cxx_in");
  _rmdir("test_cxx_out");
  _rmdir("test_cxx_in");
#else
  rmdir("test_cxx_out/test_cxx_in");
  rmdir("test_cxx_out");
  rmdir("test_cxx_in");
#endif
  PASS();
}

/**
 * @brief Exercises `--target-msvc=iso-c11`, `--depfile <path.d>`, and
 * parent-relative `#include "../..."` canonicalization under
 * `--transform-local-includes` (including space/backslash escaping and
 * out-of-root traversal rejection).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_iso_c11_depfile_and_parent_rel_includes(void) {
  char *args[10];
  char *emitted = NULL;
  char *dep_txt = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_rel_root/ext dir"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_rel_root/missing_d"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_rel_root/missing_d/fnmatch.h",
                                         "typedef int gawk_fnm_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_rel_root/missing_d/strptime.c",
                                         "#if __STDC_VERSION__ >= 201112L\n"
                                         "_Atomic int g_c11_at;\n"
                                         "#endif\n"
                                         "__thread int g_c11_tls;\n"
                                         "_Thread_local int g_c11_tls2;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_rel_root/ext dir/time.c",
                          "#include \"../missing_d/fnmatch.h\"\n"
                          "#include \"../missing_d/fnmatch.h\"\n"
                          "#include \"../missing_d/strptime.c\"\n"
                          "#include \"../../../outside_not_exist.h\"\n"
                          "gawk_fnm_t use_fnm(void) { return 0; }\n"));

  args[0] = cdd_test_mut_str("--target-msvc=iso-c11");
  args[1] = cdd_test_mut_str("--passes=all");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_rel_root");
  args[4] = cdd_test_mut_str("--out-dir=test_rel_out");
  args[5] = cdd_test_mut_str("--depfile=test_rel_out/time.c.d");
  args[6] = cdd_test_mut_str("test_rel_root/ext dir/time.c");
  args[7] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_rel_out/missing_d/strptime.c",
                                        "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "_Atomic int g_c11_at;") != NULL);
  ASSERT(strstr(emitted, "_Thread_local int g_c11_tls;") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_rel_out/time.c.d", "rb", &dep_txt, &sz));
  ASSERT(strstr(dep_txt, "ext\\ dir/time.c:") != NULL);
  ASSERT(strstr(dep_txt, "test_rel_root/missing_d/fnmatch.h") != NULL);
  ASSERT(strstr(dep_txt, "test_rel_root/missing_d/strptime.c") != NULL);
  C_CDD_FREE(dep_txt);
  dep_txt = NULL;

  /* `--root-dir=.` and prefix-mismatch (`test_rel_ro`) + backslash depfile */
  args[3] = cdd_test_mut_str("--root-dir=.");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[3] = cdd_test_mut_str("--root-dir=test_rel_ro");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[3] = cdd_test_mut_str("--root-dir=test_rel_root");

  /* `--depfile` with `--dry-run`, `-o` backslash path, and `--fix` */
  args[7] = cdd_test_mut_str("--dry-run");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("-o");
  args[2] = cdd_test_mut_str("test_rel_out/bs\\out.h");
  args[3] = cdd_test_mut_str("--depfile=test_rel_out/bs.d");
  args[4] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, args));
  remove("test_rel_out/bs\\out.h");
  remove("test_rel_out/bs/out.h");
#ifdef _WIN32
  _rmdir("test_rel_out/bs");
#else
  rmdir("test_rel_out/bs");
#endif
  remove("test_rel_out/bs.d");

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--fix");
  args[2] = cdd_test_mut_str("--depfile=test_rel_out/fix.d");
  args[3] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, args));

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 200; fk++) {
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(4, args);
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 200; fk++) {
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(4, args);
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    remove("test_rel_out/fix.d");

    args[0] = cdd_test_mut_str("--passes=none");
    args[1] = cdd_test_mut_str("--transform-local-includes");
    args[2] = cdd_test_mut_str("--root-dir=test_rel_root");
    args[3] = cdd_test_mut_str("--out-dir=test_rel_out");
    args[4] = cdd_test_mut_str("--depfile=test_rel_out/time.c.d");
    args[5] = cdd_test_mut_str("test_rel_root/ext dir/time.c");
    for (fk = 1; fk <= 400; fk++) {
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(6, args);
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 400; fk++) {
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(6, args);
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  remove("test_rel_out/fnmatch.h");
  remove("test_rel_out/time.c");
  remove("test_rel_out/test_rel_root/ext dir/time.c");
  remove("test_rel_out/test_rel_root/missing_d/fnmatch.h");
  remove("test_rel_out/test_rel_root/missing_d/strptime.c");
  remove("test_rel_out/time.c.d");
  remove("test_rel_out/ext dir/time.c");
  remove("test_rel_out/missing_d/fnmatch.h");
  remove("test_rel_out/missing_d/strptime.c");
  remove("test_rel_root/ext dir/time.c");
  remove("test_rel_root/missing_d/fnmatch.h");
  remove("test_rel_root/missing_d/strptime.c");
#ifdef _WIN32
  _rmdir("test_rel_out/test_rel_root/ext dir");
  _rmdir("test_rel_out/test_rel_root/missing_d");
  _rmdir("test_rel_out/test_rel_root");
  _rmdir("test_rel_out/ext dir");
  _rmdir("test_rel_out/missing_d");
  _rmdir("test_rel_out");
  _rmdir("test_rel_root/ext dir");
  _rmdir("test_rel_root/missing_d");
  _rmdir("test_rel_root");
#else
  rmdir("test_rel_out/test_rel_root/ext dir");
  rmdir("test_rel_out/test_rel_root/missing_d");
  rmdir("test_rel_out/test_rel_root");
  rmdir("test_rel_out/ext dir");
  rmdir("test_rel_out/missing_d");
  rmdir("test_rel_out");
  rmdir("test_rel_root/ext dir");
  rmdir("test_rel_root/missing_d");
  rmdir("test_rel_root");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 1 (`3.4`) multi-hop transitive header discovery,
 * `--out-dir`/`--root-dir` shadow include precedence, mid-function `.h`
 * template context balancing (`gawk` `eval.c -> awk.h -> gawkapi.h +
 * interpret.h`), `freebsd` `microlzma_decoder.c -> lzma_decoder.h -> common.h`,
 * and `valkey` `config.h -> arch.h -> cache.h` `CACHE_LINE_SIZE` alignment.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_multihop_shadow_and_midfn_headers(void) {
  char *args[12];
  char *emitted = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_root/include/sub"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_root/xz"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_out/include"));

  /* 1. Pre-populate `test_mh_out/include/shadow_bb.h` (`char *`) shadowing raw
        `test_mh_root/include/shadow_bb.h` (`int`) so Elvis `x ?: "lit"` sees
        `char *` return type from the already-transformed `--out-dir` header! */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/shadow_bb.h",
                                         "int bb_get_msg(void);\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_out/include/shadow_bb.h",
                                         "const char *bb_get_msg(void);\n"));

  /* 2. Multi-hop `config.h -> sub/arch_cfg.h -> cache_cfg.h`
     (`CACHE_LINE_SIZE`)
        + `lzma_decoder.h -> ../include/common_lz.h` (`LZMA_STMT_INIT`) */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/config_vk.h",
                                         "#include \"sub/arch_cfg.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/sub/arch_cfg.h",
                                         "#include \"cache_cfg.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/sub/cache_cfg.h",
                                         "#define CACHE_LINE_SIZE 64\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/include/common_lz.h",
                    "#define LZMA_STMT_INIT() ({ int __lz = 7; __lz; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/xz/lzma_decoder.h",
                          "#include \"../include/common_lz.h\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file(
          "test_mh_root/xz/microlzma_decoder.c",
          "#include \"shadow_bb.h\"\n"
          "#include \"config_vk.h\"\n"
          "#include \"lzma_decoder.h\"\n"
          "struct __attribute__((aligned(CACHE_LINE_SIZE))) vk_entry {\n"
          "  int used;\n"
          "};\n"
          "const char *decode_msg(void) {\n"
          "  int v = LZMA_STMT_INIT();\n"
          "  return (v > 0) ? (bb_get_msg() ?: \"fallback\") : \"none\";\n"
          "}\n"));

  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[1] = cdd_test_mut_str("--passes=macros,gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--with-auto-win-msvc");
  args[3] = cdd_test_mut_str("-I");
  args[4] = cdd_test_mut_str("test_mh_root/include");
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");
  args[6] = cdd_test_mut_str("--out-dir=test_mh_out");
  args[7] = cdd_test_mut_str("test_mh_root/xz/microlzma_decoder.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_mh_out/xz/microlzma_decoder.c",
                                        "rb", &emitted, &sz));
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "__declspec(align(64))") != NULL);
  ASSERT(strstr(emitted, "LZMA_STMT_INIT(") == NULL);
  ASSERT(strstr(emitted, "const char * __cdd_cond_") != NULL ||
         strstr(emitted, "const char *__cdd_cond_") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 3. Mid-function `.h` template include (`gawk` `eval.c -> awk.h ->
     gawkapi.h`
        + mid-function `#include "interpret.h"` inside unclosed braces/parens)
   */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/include/gawkapi.h",
                    "typedef struct awk_val { int kind; } awk_value_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/awk.h",
                                         "#include \"gawkapi.h\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/interpret.h",
                    "static int interp_step(void) {\n"
                    "  int r = ({ awk_value_t av; av.kind = 3; av.kind; });\n"
                    "  return r;\n"
                    "}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/frag.def", "int g_def_frag;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/inffixed_t.h",
                          "static const awk_value_t lenfix[1] = {{7}};\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/in_paren_t.h", "({ 5; })\n"));
  {
    static const char *const k_ev_parts[] = {
        "#endif\n"
        "#else\n"
        "#if defined (__cplusplus)\n"
        "extern \"C\" {\n"
        "#endif\n"
        "#if !defined(__cplusplus) || 0\n"
        "#endif\n"
        "# include \"awk.h\"\n"
        "#ifndef Z_GUARD_ONLY\n"
        "#include \"frag.def\"\n"
        "#endif\n"
        "/* block * comment */\n"
        "// line comment\n"
        "#define EVAL_PFX_M \\\n  1\n"
        "#if 0\n"
        "#abc{1}\n"
        "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n"
        "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n"
        "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
        "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n",
        "  ) ] } ( ] )\n"
        "  (((((((((((((((((((((((((((((((((((((((((((((((((("
        "(((((((((((((("
        "  ))))))))))))))))))))))))))))))))))))))))))))))))))"
        "))))))))))))))\n"
        "#endif\n"
        "static void fixedtables(void) {\n"
        "#\tifdef BUILDFIXED\n"
        "  int virgin = 1;\n"
        "  if (virgin) { virgin = 0; }\n"
        "#elif 0\n"
        "#elifdef Z_OPT\n"
        "#elifndef Z_NO_FIXED\n"
        "  int alt_b = 0;\n"
        "#else\n"
        "#   include \"inffixed_t.h\"\n"
        "  (void)lenfix;\n"
        "#endif\n"
        "}\n",
        "#ifdef WRAP_EVAL_FN\n"
        "static int wfn_eval(void) {\n"
        "  int q = (\n"
        "#include \"in_paren_t.h\"\n"
        "  + 1);\n"
        "  return q;\n"
        "}\n"
        "#endif\n"
        "const char *g_es = \"a\\\"b\";\n"
        "char g_ec = '\\'';\n"
        "int run_eval(int op) {\n"
        "  int tab[2] = { 10 / 2, 20 };\n"
        "  int y = tab[0];\n"
        "  int arr[2] = { (tab[\n"
        "#include \"interpret.h\"\n"
        "  0]), y };\n"
        "  fixedtables();\n"
        "  return arr[0] + op;\n"
        "}\n"};
    char ev_buf[2048];
    CDD_SNPRINTF(ev_buf, sizeof(ev_buf), "%s%s%s", k_ev_parts[0], k_ev_parts[1],
                 k_ev_parts[2]);
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/eval.c", ev_buf));
  }

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("-I");
  args[4] = cdd_test_mut_str("test_mh_root/include");
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");
  args[6] = cdd_test_mut_str("--out-dir=test_mh_out");
  args[7] = cdd_test_mut_str("test_mh_root/eval.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_mh_out/interpret.h", "rb", &emitted, &sz));
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "({") == NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_mh_out/inffixed_t.h", "rb", &emitted, &sz));
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "lenfix") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* `--root-dir=.` with `-I` and `--out-dir` exercises `strcmp(norm_root, ".")`
     in `cli_prepare_shadow_include_dirs` */
  args[5] = cdd_test_mut_str("--root-dir=.");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");

  /* External `-I test_mh_gen` ahead of `-I test_mh_root` and `-I
     test_mh_root/include` must preserve caller `-I` priority (`gawk`
     `gawk_generated/config.h` ahead of `pc/config.h`). */
  {
    char *pargs[13];
    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_gen"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mh_gen/config.h", "#define HAVE_MEMSET 1\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mh_out/include/config.h", "\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mh_root/strftime_chk.c",
                            "#if !defined HAVE_MEMSET\n"
                            "#define BAD_ZERO(p) ({ (p) = zeroes; })\n"
                            "#else\n"
                            "#define BAD_ZERO(p) ({ (p) = 77; })\n"
                            "#endif\n"
                            "int chk_sf(int p) { BAD_ZERO(p); return p; }\n"));
    pargs[0] = cdd_test_mut_str("--target-msvc=modern");
    pargs[1] = cdd_test_mut_str("--with-auto-win-msvc");
    pargs[2] = cdd_test_mut_str("-I");
    pargs[3] = cdd_test_mut_str("test_mh_gen");
    pargs[4] = cdd_test_mut_str("-I");
    pargs[5] = cdd_test_mut_str("test_mh_root");
    pargs[6] = cdd_test_mut_str("-I");
    pargs[7] = cdd_test_mut_str("test_mh_root");
    pargs[8] = cdd_test_mut_str("-I");
    pargs[9] = cdd_test_mut_str("test_mh_root/include");
    pargs[10] = cdd_test_mut_str("--root-dir=test_mh_root");
    pargs[11] = cdd_test_mut_str("--out-dir=test_mh_out");
    pargs[12] = cdd_test_mut_str("test_mh_root/strftime_chk.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(13, pargs));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_mh_out/strftime_chk.c", "rb", &emitted, &sz));
    ASSERT(strstr(emitted, "= 77") != NULL);
    ASSERT(strstr(strstr(emitted, "chk_sf"), "zeroes") == NULL);
    C_CDD_FREE(emitted);
    emitted = NULL;
    remove("test_mh_gen/config.h");
    remove("test_mh_out/include/config.h");
    remove("test_mh_out/strftime_chk.c");
    remove("test_mh_root/strftime_chk.c");
#ifdef _WIN32
    _rmdir("test_mh_gen");
#else
    rmdir("test_mh_gen");
#endif
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    args[1] = cdd_test_mut_str("--passes=none");
    args[8] = cdd_test_mut_str("--dry-run");
    for (fk = 1; fk <= 600; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(9, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 250; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(9, args);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_mh_out/test_mh_root/include/gawkapi.h");
  remove("test_mh_out/test_mh_root/include/awk.h");
  remove("test_mh_out/test_mh_root/frag.def");
  remove("test_mh_out/test_mh_root/inffixed_t.h");
  remove("test_mh_out/test_mh_root/in_paren_t.h");
  remove("test_mh_out/test_mh_root/interpret.h");
  remove("test_mh_out/test_mh_root/eval.c");
  remove("test_mh_out/frag.def");
  remove("test_mh_out/inffixed_t.h");
  remove("test_mh_out/in_paren_t.h");
  remove("test_mh_root/frag.def");
  remove("test_mh_root/inffixed_t.h");
  remove("test_mh_root/in_paren_t.h");

  remove("test_mh_out/include/gawkapi.h");
  remove("test_mh_out/include/awk.h");
  remove("test_mh_out/include/shadow_bb.h");
  remove("test_mh_out/xz/microlzma_decoder.c");
  remove("test_mh_out/interpret.h");
  remove("test_mh_out/eval.c");
  remove("test_mh_root/include/sub/cache_cfg.h");
  remove("test_mh_root/include/sub/arch_cfg.h");
  remove("test_mh_root/include/config_vk.h");
  remove("test_mh_root/include/common_lz.h");
  remove("test_mh_root/include/shadow_bb.h");
  remove("test_mh_root/include/gawkapi.h");
  remove("test_mh_root/include/awk.h");
  remove("test_mh_root/xz/lzma_decoder.h");
  remove("test_mh_root/xz/microlzma_decoder.c");
  remove("test_mh_root/interpret.h");
  remove("test_mh_root/eval.c");
#ifdef _WIN32
  _rmdir("test_mh_out/test_mh_root/include");
  _rmdir("test_mh_out/test_mh_root");
  _rmdir("test_mh_out/include");
  _rmdir("test_mh_out/xz");
  _rmdir("test_mh_out");
  _rmdir("test_mh_root/include/sub");
  _rmdir("test_mh_root/include");
  _rmdir("test_mh_root/xz");
  _rmdir("test_mh_root");
#else
  rmdir("test_mh_out/test_mh_root/include");
  rmdir("test_mh_out/test_mh_root");
  rmdir("test_mh_out/include");
  rmdir("test_mh_out/xz");
  rmdir("test_mh_out");
  rmdir("test_mh_root/include/sub");
  rmdir("test_mh_root/include");
  rmdir("test_mh_root/xz");
  rmdir("test_mh_root");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 2 (`4.3` & `4.4`): canonicalized `visited_hdrs`
 * deduplication & primary cycle prevention, out-of-root traversal rejection vs.
 * `--rewrite-escaped-relative-includes` staging (`freebsd` `localedef`),
 * textual-fragment staging (`.inc`/`.def`/`.tab`/`.src.h` & X-macros with C89
 * comment sanitization), and C++-only `.h` adapter pass-through (`valkey`
 * `adapters/qt.h`).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_escaped_includes_fragments_and_cxx_headers(void) {
  char *args[14];
  char *emitted = NULL;
  FILE *probe = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/lib/libc/locale"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/lib/libc/include"));
  ASSERT_EQ(CDD_C_SUCCESS,
            makedirs("test_w2_fbsd/usr.bin/localedef/bootstrap"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/usr.bin/localedef/adapters"));

  /* Escaped libc headers outside `--root-dir=test_w2_fbsd/usr.bin/localedef` */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/lib/libc/include/runetype.h",
                          "typedef int __typeof__(1) fbsd_rune_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/lib/libc/locale/ctypeio.h",
                          "#include \"../include/runetype.h\"\n"
                          "typedef fbsd_rune_t fbsd_ctype_t;\n"));

  /* Bootstrap header with escaped relative include + mutual cycle `cyc.h` */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/bootstrap/xlocale_priv.h",
                    "#include \"../../../lib/libc/locale/ctypeio.h\"\n"
                    "#include \"../../../lib/libc/locale/no_such_esc.h\"\n"
                    "#include \"../localedef.c\"\n"
                    "#include \"./xlocale_priv.h\"\n"));

  /* Textual fragments: `lessmsg.inc`, `applets.h`, `ops.tab`, `tbl.src.h` */
  {
    static const char *const k_inc_lines[] = {
        "/* keep block */\n",
        "{ \"http://ok\\\"x\", '/' }, // line *x */ comment\n",
        "{ \"quit\", '\\'' }\n"};
    char inc_buf[256];
    CDD_SNPRINTF(inc_buf, sizeof(inc_buf), "%s%s%s", k_inc_lines[0],
                 k_inc_lines[1], k_inc_lines[2]);
    ASSERT_EQ(
        CDD_C_SUCCESS,
        write_to_file("test_w2_fbsd/usr.bin/localedef/lessmsg.inc", inc_buf));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/applets.h",
                          "IF_TEST(APPLET_NOFORK([, test, BB_DIR_USR_BIN))\n"
                          "IF_ASH(APPLET(ash, BB_DIR_BIN))\n"
                          "// trailing applet comment"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/ops.tab",
                          "OP_FIRST = 1, OP_SECOND = 2\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/tbl.src.h", ", 42\n"));

  /* C++-only `.h` headers + dual C/C++ `#ifdef __cplusplus` header */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/qt.h",
                          "#ifndef __VALKEY_QT_H__\n"
                          "#define __VALKEY_QT_H__\n"
                          "#include <QSocketNotifier>\n"
                          "class ValkeyQtAdapter : public QObject {\n"
                          "  int signals;\n"
                          "  private slots:\n"
                          "    void read() {}\n"
                          "  signals:\n"
                          "    void ready();\n"
                          "};\n"
                          "#endif\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/stl_ns.h",
                          "#include <iostream>\n"
                          "#include <vector>\n"
                          "#include <string>\n"
                          "#include <memory>\n"
                          "template <typename T> struct TopBox {};\n"
                          "namespace vk { class Box {}; }\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/c_dual.h",
                          "#ifdef __cplusplus\n"
                          "#include <vector>\n"
                          "extern \"C\" {\n"
                          "#elif !defined(__cplusplus)\n"
                          "#endif\n"
                          "#ifndef __cplusplus\n"
                          "typedef __typeof__(1) dual_c_t;\n"
                          "#else\n"
                          "class CppOnlyBranch {};\n"
                          "#endif\n"
                          "#ifdef __cplusplus\n"
                          "}\n"
                          "#endif\n"));

  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/localedef.c",
                    "#include \"bootstrap/xlocale_priv.h\"\n"
                    "#include \"adapters/qt.h\"\n"
                    "#include \"adapters/stl_ns.h\"\n"
                    "#include \"adapters/c_dual.h\"\n"
                    "enum loc_ops {\n"
                    "#include \"ops.tab\"\n"
                    "#include \"tbl.src.h\"\n"
                    "};\n"
                    "struct lmsg { const char *s; char c; };\n"
                    "static struct lmsg g_msgs[] = {\n"
                    "#include \"lessmsg.inc\"\n"
                    "};\n"
                    "int loc_main(void) { return g_msgs[0].c + OP_FIRST; }\n"));

  /* 1. Without `--rewrite-escaped-relative-includes`: out-of-root `ctypeio.h`
        MUST be strictly rejected (not staged), while fragments & C++ `.h`
        pass through cleanly under `--target-msvc=legacy` (strict C89). */
  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[4] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/applets.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

#if defined(_MSC_VER)
  if (fopen_s(&probe, "test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h",
              "rb") != 0)
    probe = NULL;
#else
  probe = fopen("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h", "rb");
#endif
  ASSERT(probe == NULL);

  /* Verify `lessmsg.inc` and `applets.h` had `//` comments sanitized to C89 */
  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/lessmsg.inc", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "//") != NULL); /* `http://ok` inside string kept! */
  ASSERT(strstr(emitted, "http://ok") != NULL);
  ASSERT(strstr(emitted, "/* line *x * / comment */") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/applets.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "APPLET_NOFORK([, test") != NULL);
  ASSERT(strstr(emitted, "/* trailing applet comment */") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* Verify `adapters/qt.h` staged verbatim while `c_dual.h` lowered
   * `__typeof__` */
  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/adapters/qt.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "class ValkeyQtAdapter : public QObject") != NULL);
  ASSERT(strstr(emitted, "private slots:") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/adapters/c_dual.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "__typeof__") == NULL);
  ASSERT(strstr(emitted, "typedef int dual_c_t;") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 2. With `--rewrite-escaped-relative-includes` (and modern C11 non-C89
        fragment copy): stages `ctypeio.h` & `runetype.h` into `__cdd_escaped`
        and rewrites `#include` relative to `dest_path`. */
  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[4] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[5] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/applets.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_w2_out/bootstrap/xlocale_priv.h",
                                        "rb", &emitted, &sz));
  ASSERT(strstr(emitted,
                "#include \"../__cdd_escaped/lib/libc/locale/ctypeio.h\"") !=
         NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h",
                         "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "#include \"../include/runetype.h\"") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      read_to_file("test_w2_out/__cdd_escaped/lib/libc/include/runetype.h",
                   "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "__typeof__") == NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 3. Cover `--out-dir=.` (`norm_from == "."`), `-o` / missing `--root-dir`
        with `--rewrite-escaped-relative-includes`, `--root-dir=.` absolute &
        drive-colon include checks, `.inc` fragments starting with string/char/
        number literals, CRLF & unterminated comment/string fragments, `#elif`
        C++ guards, orphan `#endif`, `<stdio.h>`, and `fail_fast == 0` OOM. */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/bad_parse.inc",
                          "void f_bp(void) { int a = 1; }\n}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/bad_rp.inc",
                          "void f_rp(void) { int a = (1)); } // crlf\r\n"
                          "/* unterm blk"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc",
                          "void f_ub(void) {\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc",
                          "int f_up = (1 +\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_s.inc",
                          "\"str_frag\"\n#include \"unterm_nl\n"
                          "// crlf\r\n/* unterm blk\n#include \"unterm_eof"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_c.inc",
                          "'c' \"a\\\"b\"\n\"unterm_bs\\"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_n.inc",
                          "123 / 2 /* closed * blk */ // eof_cmt"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc",
                          "// comment only\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/raw_blob",
                          "int g_raw_blob;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/sub_cxx.hpp",
                          "int g_sub_cxx;\n"));
  {
    static const char *const k_cg_a = "#endif\n"
                                      "#else\n"
                                      "#include <stdio.h>\n"
                                      "#include <Q>\n"
                                      "#include <Q5>\n"
                                      "#include <Qa>\n"
                                      "#include <Q_>\n"
                                      "#include <unclosed\n"
                                      "#include \"../ops.tab\"\n"
                                      "#if !defined(__cplusplus)\n"
                                      "int g_bang_c;\n"
                                      "#elif defined(__cplusplus)\n"
                                      "class GuardedElif {};\n"
                                      "#else\n"
                                      "int g_c_elif;\n"
                                      "#endif\n";
    static const char *const k_cg_b =
        "#warning test_macro_tok\n"
        "#   include   \"\"\n"
        "#   include   <stdio.h>\n"
        "#   define    X_INC 1\n"
        "struct GWrap { int inner_s; };\n"
        "int g_cl_w2 = (int)sizeof((struct GWrap){ 0 });\n"
        "void empty_fn(int a, int b) { for (; a < b; a++) {} }\n"
        "int g_after1 = 1, g_after2 = 2;\n";
    char cg_buf[1024];
    CDD_SNPRINTF(cg_buf, sizeof(cg_buf), "%s%s", k_cg_a, k_cg_b);
    ASSERT_EQ(
        CDD_C_SUCCESS,
        write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h",
                      cg_buf));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h",
                          "static void only_fn(void) {}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/xmac_bal.def",
                          "#if 1\n}\n#endif\nX_ITEM(A, 1)\nX_ITEM(B, 2)\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("t_i.h", "int g_ti;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("t_s.h", "#include \"t_i.h\"\nint g_ts;\n"));

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=none");
  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[3] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[4] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/bad_parse.inc");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/bad_rp.inc");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc");
  args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  args[9] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_c.inc");
  args[10] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_n.inc");
  args[11] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(12, args));
  args[4] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/xmac_bal.def");
  args[6] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[2] = cdd_test_mut_str("--root-dir=.");
  args[4] = cdd_test_mut_str("--dry-run");
  args[5] = cdd_test_mut_str("--transform-local-includes");
  args[6] = cdd_test_mut_str("t_s.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  remove("t_s.h");
  remove("t_i.h");

  /* `-o` (no `--out-dir`) and `--out-dir` without `--root-dir` with
     `--rewrite-escaped-relative-includes` */
  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[2] = cdd_test_mut_str("-o");
  args[3] = cdd_test_mut_str("test_w2_out/single_o.h");
  args[4] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, args));
  remove("test_w2_out/single_o.h");

  args[2] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[3] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, args));
  remove("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");

  /* `--root-dir=.` with `/` (`-I/no_such_abs`), `C:`, and `..` escaped paths,
     deep subdir relative include computation, `--out-dir=.` (`norm_from == "."`
     and `common_len == 0`), and `../` escaped tail from nested working dir */
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/usr.bin/localedef/d1/d2"));
  ASSERT_EQ(CDD_C_SUCCESS,
            makedirs("test_w2_fbsd/usr.bin/localedef/__cdd_esc"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c",
                          "#include \"../../../lib/libc/include/runetype.h\"\n"
                          "int g_pfx_esc;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c",
                    "#include \"../../../../lib/libc/include/runetype.h\"\n"
                    "int g_deep_esc;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/dot_esc.c",
                    "#include \"/no_such_abs_w2.h\"\n"
                    "#include \"C:/no_such_drv_w2.h\"\n"
                    "#include \"../../../../no_such_up_w2.h\"\n"
                    " \t# \tinclude\t\"../../lib/libc/include/runetype.h\"\n"
                    "#include\"../../lib/libc/locale/ctypeio.h\"\n"
                    "#include_next <stdio.h>\n"
                    "#include \"raw_blob\"\n"
                    "#include \"sub_cxx.hpp\"\n"
                    "#include <stdio.h>\n"
                    "#include \"\"\n"
                    "#define NOT_INC_W2 1\n"
                    "int g_dot_esc;\n"));
  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--transform-local-includes");
  args[2] = cdd_test_mut_str("-I/no_such_abs_inc_w2");
  args[3] = cdd_test_mut_str("--root-dir=.");
  args[4] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[5] = cdd_test_mut_str("--dry-run");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[3] = cdd_test_mut_str("--out-dir=.");
  args[4] = cdd_test_mut_str("--dry-run");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(9, args));

  args[3] = cdd_test_mut_str("--out-dir=test_w2_out");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));

  {
    int cd_rc;
#ifdef _WIN32
    cd_rc = _chdir("test_w2_fbsd/usr.bin");
#else
    cd_rc = chdir("test_w2_fbsd/usr.bin");
#endif
    ASSERT_EQ(0, cd_rc);
    args[0] = cdd_test_mut_str("--passes=none");
    args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
    args[2] = cdd_test_mut_str("--root-dir=localedef");
    args[3] = cdd_test_mut_str("--out-dir=../../test_w2_out");
    args[4] = cdd_test_mut_str("--dry-run");
    args[5] = cdd_test_mut_str("localedef/dot_esc.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
#ifdef _WIN32
    cd_rc = _chdir("../..");
#else
    cd_rc = chdir("../..");
#endif
    ASSERT_EQ(0, cd_rc);
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    char *std_args[4];
    std_args[0] = cdd_test_mut_str("--dry-run");
    std_args[1] = cdd_test_mut_str("--fix");
    std_args[2] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
    std_args[3] = NULL;
    for (fk = 1; fk <= 40; fk++) {
      g_cdd_alloc_fail = fk;
      g_cdd_last_alloc_err = cli_standardize_gnu_main(3, std_args);
      g_cdd_alloc_fail = 0;
    }

    args[0] = cdd_test_mut_str("--target-msvc=legacy");
    args[1] = cdd_test_mut_str("--passes=none");
    args[2] = cdd_test_mut_str("--transform-local-includes");
    args[3] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
    args[4] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
    args[5] = cdd_test_mut_str("--out-dir=test_w2_out");
    args[6] = cdd_test_mut_str("--dry-run");
    args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/qt.h");
    args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
    args[9] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
    for (fk = 1; fk <= 800; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(10, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 400; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(10, args);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_w2_out/empty_cmt.inc");
  remove("test_w2_out/xmac_bal.def");
  remove("test_w2_out/adapters/only_fn.h");
  remove("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c");
  remove("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c");
  remove("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc");
  remove("test_w2_fbsd/usr.bin/localedef/xmac_bal.def");
  remove("test_w2_fbsd/usr.bin/localedef/raw_blob");
  remove("test_w2_fbsd/usr.bin/localedef/sub_cxx.hpp");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h");

  remove("test_w2_out/dot_esc.c");
  remove("test_w2_out/bad_parse.inc");
  remove("test_w2_out/bad_rp.inc");
  remove("test_w2_out/unclosed_b.inc");
  remove("test_w2_out/unclosed_p.inc");
  remove("test_w2_out/lit_s.inc");
  remove("test_w2_out/lit_c.inc");
  remove("test_w2_out/lit_n.inc");
  remove("test_w2_out/adapters/c_guards.h");
  remove("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  remove("test_w2_fbsd/usr.bin/localedef/bad_rp.inc");
  remove("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc");
  remove("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_c.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_n.inc");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  remove("test_w2_out/localedef.c");
  remove("test_w2_out/lessmsg.inc");
  remove("test_w2_out/applets.h");
  remove("test_w2_out/ops.tab");
  remove("test_w2_out/tbl.src.h");
  remove("test_w2_out/bootstrap/xlocale_priv.h");
  remove("test_w2_out/adapters/qt.h");
  remove("test_w2_out/adapters/stl_ns.h");
  remove("test_w2_out/adapters/c_dual.h");
  remove("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h");
  remove("test_w2_out/__cdd_escaped/lib/libc/include/runetype.h");
  remove("test_w2_fbsd/usr.bin/localedef/bad_parse.inc");
  remove("test_w2_fbsd/usr.bin/localedef/localedef.c");
  remove("test_w2_fbsd/usr.bin/localedef/lessmsg.inc");
  remove("test_w2_fbsd/usr.bin/localedef/applets.h");
  remove("test_w2_fbsd/usr.bin/localedef/ops.tab");
  remove("test_w2_fbsd/usr.bin/localedef/tbl.src.h");
  remove("test_w2_fbsd/usr.bin/localedef/bootstrap/xlocale_priv.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/qt.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/stl_ns.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/c_dual.h");
  remove("test_w2_fbsd/lib/libc/locale/ctypeio.h");
  remove("test_w2_fbsd/lib/libc/include/runetype.h");
#ifdef _WIN32
  _rmdir("test_w2_fbsd/usr.bin/localedef/__cdd_esc");
  _rmdir("test_w2_fbsd/usr.bin/localedef/d1/d2");
  _rmdir("test_w2_fbsd/usr.bin/localedef/d1");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin");
  _rmdir("test_w2_out/test_w2_fbsd");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc/locale");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc/include");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc");
  _rmdir("test_w2_out/__cdd_escaped/lib");
  _rmdir("test_w2_out/__cdd_escaped");
  _rmdir("test_w2_out/bootstrap");
  _rmdir("test_w2_out/adapters");
  _rmdir("test_w2_out");
  _rmdir("test_w2_fbsd/usr.bin/localedef/bootstrap");
  _rmdir("test_w2_fbsd/usr.bin/localedef/adapters");
  _rmdir("test_w2_fbsd/usr.bin/localedef");
  _rmdir("test_w2_fbsd/usr.bin");
  _rmdir("test_w2_fbsd/lib/libc/locale");
  _rmdir("test_w2_fbsd/lib/libc/include");
  _rmdir("test_w2_fbsd/lib/libc");
  _rmdir("test_w2_fbsd/lib");
  _rmdir("test_w2_fbsd");
#else
  rmdir("test_w2_fbsd/usr.bin/localedef/__cdd_esc");
  rmdir("test_w2_fbsd/usr.bin/localedef/d1/d2");
  rmdir("test_w2_fbsd/usr.bin/localedef/d1");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin");
  rmdir("test_w2_out/test_w2_fbsd");
  rmdir("test_w2_out/__cdd_escaped/lib/libc/locale");
  rmdir("test_w2_out/__cdd_escaped/lib/libc/include");
  rmdir("test_w2_out/__cdd_escaped/lib/libc");
  rmdir("test_w2_out/__cdd_escaped/lib");
  rmdir("test_w2_out/__cdd_escaped");
  rmdir("test_w2_out/bootstrap");
  rmdir("test_w2_out/adapters");
  rmdir("test_w2_out");
  rmdir("test_w2_fbsd/usr.bin/localedef/bootstrap");
  rmdir("test_w2_fbsd/usr.bin/localedef/adapters");
  rmdir("test_w2_fbsd/usr.bin/localedef");
  rmdir("test_w2_fbsd/usr.bin");
  rmdir("test_w2_fbsd/lib/libc/locale");
  rmdir("test_w2_fbsd/lib/libc/include");
  rmdir("test_w2_fbsd/lib/libc");
  rmdir("test_w2_fbsd/lib");
  rmdir("test_w2_fbsd");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.7 CLI flags (`--dll-export-macro`,
 * `--dll-exports-guard`, `--dll-static-guard`, `--dll-data-symbol`,
 * `--dll-data-symbols`) and OOM/error handling in `cli_cst.c`.
 * @return greatest_test_res
 */
TEST test_cli_cst_ws5_7_7_dll_extern_data_cli(void) {
  char *args[14];
  char *out_txt = NULL;
  size_t out_sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_dll_77_in.h",
                          "#ifndef TEST_DPV_77_H\n#define TEST_DPV_77_H\n"
                          "extern int dpv_interrupt, dpv_abort, dpv_keep;\n"
                          "extern int xo_emit(const char *fmt, ...);\n"
                          "extern const char *dpv_title;\n"
                          "#endif\n"));

  args[0] = cdd_test_mut_str("--passes=msvc_port");
  args[1] = cdd_test_mut_str("--dll-export-macro=_FBSD_DPV_DATA");
  args[2] = cdd_test_mut_str("--dll-exports-guard");
  args[3] = cdd_test_mut_str("DPV_EXPORTS");
  args[4] = cdd_test_mut_str("--dll-static-guard=DPV_STATIC");
  args[5] = cdd_test_mut_str("--dll-data-symbols=dpv_interrupt,dpv_abort");
  args[6] = cdd_test_mut_str("--dll-data-symbol");
  args[7] = cdd_test_mut_str("dpv_title");
  args[8] = cdd_test_mut_str("test_dll_77_in.h");
  args[9] = cdd_test_mut_str("-o");
  args[10] = cdd_test_mut_str("test_dll_77_out.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(11, args));

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_dll_77_out.h", "rb", &out_txt, &out_sz));
  ASSERT(out_txt != NULL);
  ASSERT(strstr(out_txt, "#ifndef _FBSD_DPV_DATA\n") != NULL);
  ASSERT(strstr(out_txt, "!defined(DPV_STATIC)") != NULL);
  ASSERT(strstr(out_txt, "#ifdef DPV_EXPORTS\n") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA int dpv_interrupt;") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA int dpv_abort;") != NULL);
  ASSERT(strstr(out_txt, "extern int dpv_keep;") != NULL);
  ASSERT(strstr(out_txt, "extern int xo_emit(const char *fmt, ...);") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA const char *dpv_title;") != NULL);
  C_CDD_FREE(out_txt);
  out_txt = NULL;

  /* Invalid empty symbol entries */
  {
    char *bad_a[4];
    bad_a[0] = cdd_test_mut_str("--dll-data-symbols");
    bad_a[1] = cdd_test_mut_str("a,,b");
    bad_a[2] = cdd_test_mut_str("test_dll_77_in.h");
    bad_a[3] = cdd_test_mut_str("--stdout");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));

    bad_a[1] = cdd_test_mut_str("a,");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));

    bad_a[0] = cdd_test_mut_str("--dll-data-symbol");
    bad_a[1] = cdd_test_mut_str("");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 40; fk++) {
      cdd_c_error_t orc;
      int rem;
      g_cdd_alloc_fail = fk;
      orc = cli_cst_transform_pipeline_main(11, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (orc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_dll_77_out.h");
  remove("test_dll_77_in.h");
  PASS();
}

/**
 * @brief CLI CST router test suite.
 */
SUITE(cli_cst_suite) {
  RUN_TEST(test_cli_cst_extern_c_audit);
  RUN_TEST(test_cli_cst_extern_c_fix);
  RUN_TEST(test_cli_cst_extern_c_dry_run);
  RUN_TEST(test_cli_cst_errors);
  RUN_TEST(test_cli_standardize_gnu);
  RUN_TEST(test_cli_cst_process_errors);
  RUN_TEST(test_cli_cst_pipeline_api);
  RUN_TEST(test_cli_cst_out_of_tree_and_dispatch);
  RUN_TEST(test_cli_cst_zero_patch_porting_pipeline);
  RUN_TEST(test_cli_cst_zero_patch_micro_faults);
  RUN_TEST(test_cli_cst_transform_local_c_template_includes);
  RUN_TEST(test_cli_cst_cxx_pipeline_and_extensions);
  RUN_TEST(test_cli_cst_iso_c11_depfile_and_parent_rel_includes);
  RUN_TEST(test_cli_cst_multihop_shadow_and_midfn_headers);
  RUN_TEST(test_cli_cst_escaped_includes_fragments_and_cxx_headers);
  RUN_TEST(test_cli_cst_ws5_7_7_dll_extern_data_cli);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CLI_CST_INCLUDES_H */
