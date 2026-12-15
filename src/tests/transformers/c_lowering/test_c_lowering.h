/**
 * @file test_c_lowering.h
 * @brief Unit and OOM tests for C99/C11/C23 to Legacy & Modern MSVC CST
 * lowering passes.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_H
#define TEST_CDD_TRANSFORM_C_LOWERING_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <stdlib.h>
#include <string.h>
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/emit/cdd_cst_emit.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_type_eval.h"
#include "transformers/c_lowering/c_lowering_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
/** @brief External semantic fault-injection step counter. */
extern C_CDD_EXPORT int g_cdd_sem_fail_step;
/** @brief External type-eval fault-injection step counter. */
extern C_CDD_EXPORT int g_cdd_te_fail_step;

/**
 * @brief Computes a lightweight FNV-1a fingerprint over `tree->base_tokens`
 * (`size`, token `kind`/`length`/`start` pointer, and `leading_trivia` pointer)
 * to detect whether a lowering phase mutated the token stream in-memory.
 *
 * @param[in] tree Parsed CST tree.
 * @param[out] out_hash Receives computed 32-bit token-stream fingerprint.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t test_c_low_token_hash(const cdd_cst_tree_t *tree,
                                           unsigned long *out_hash) {
  unsigned long h = 2166136261UL;
  size_t i;
  h = (h ^ (unsigned long)tree->base_tokens->size) * 16777619UL;
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    h = (h ^ (unsigned long)tk->kind) * 16777619UL;
    h = (h ^ (unsigned long)tk->length) * 16777619UL;
    if (tk->length > 0 && tk->start != NULL) {
      h = (h ^ (unsigned long)tk->start[0]) * 16777619UL;
      h = (h ^ (unsigned long)tk->start[tk->length - 1]) * 16777619UL;
    }
    h = (h ^ (unsigned long)(tk->leading_trivia != NULL ? 1UL : 0UL)) *
        16777619UL;
  }
  *out_hash = h;
  return CDD_C_SUCCESS;
}

/**
 * @brief Sweeps `g_cdd_step_fail` across `c_lower_modern_passes`,
 * `c_lower_legacy_passes`, and (when `with_dce != 0`) `c_lower_const_zero_dce`
 * independently in-memory without re-lexing injected runtime shims.
 *
 * @param[in] tu_src C source snippet to parse and sweep.
 * @param[in] cfg Lowering configuration.
 * @param[in] with_dce Non-zero to also sweep `c_lower_const_zero_dce`.
 * @return CDD_C_SUCCESS or error code on unexpected setup failure.
 */
static cdd_c_error_t test_c_low_sweep_phases(const char *tu_src,
                                             const cdd_transform_config_t *cfg,
                                             int with_dce) {
  int is_msvc = 0;
  int is_legacy_c89 = 0;
  int is_iso_c89 = 0;
  int mod_steps = 0;
  int leg_steps = 0;
  int dce_steps = 0;
  int mod_mutated = 0;
  int leg_mutated = 0;
  int fi;
  unsigned long h0 = 0;
  unsigned long h1 = 0;
  unsigned long h2 = 0;
  cdd_cst_tree_t *t = NULL;
  struct c_lowering_ctx_t lctx;
  cdd_c_error_t rc;

  if (cfg) {
    if (cfg->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        cfg->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
        cfg->msvc_ver > 0) {
      is_msvc = 1;
    }
    if (cfg->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        cfg->target_profile == CDD_TARGET_PROFILE_WATCOM ||
        cfg->target_profile == CDD_TARGET_PROFILE_ISO_C89 || cfg->target_c89) {
      is_legacy_c89 = 1;
    }
    if (!is_msvc && is_legacy_c89) {
      is_iso_c89 = 1;
    }
  }

  if (!is_legacy_c89 && is_msvc && with_dce) {
    int tot_ms = 0;
    rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_step_fail = 100000;
    rc = cdd_transform_c_lowering(t, cfg);
    tot_ms = 100000 - g_cdd_step_fail;
    g_cdd_step_fail = 0;
    rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
    t = NULL;
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (fi = 1; fi <= tot_ms; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      g_cdd_step_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
      g_cdd_step_fail = 0;
      rc = cdd_cst_tree_free(t);
      t = NULL;
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }

  rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(&lctx, 0, sizeof(lctx));
  lctx.tree = t;
  lctx.config = cfg;
  lctx.is_msvc = is_msvc;
  lctx.is_legacy_c89 = is_legacy_c89;
  lctx.is_iso_c89 = is_iso_c89;
  rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                      cfg ? cfg->num_include_dirs : 0,
                                      &lctx.sem_env);
  if (rc != CDD_C_SUCCESS)
    return cdd_c_keep_err(rc, cdd_cst_tree_free(t));

  rc = test_c_low_token_hash(t, &h0);
  if (rc != CDD_C_SUCCESS) {
    rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
    return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
  }
  g_cdd_step_fail = 100000;
  rc = c_lower_modern_passes(&lctx);
  mod_steps = 100000 - g_cdd_step_fail;
  g_cdd_step_fail = 0;
  if (rc == CDD_C_SUCCESS)
    rc = test_c_low_token_hash(t, &h1);
  mod_mutated = (h1 != h0) ? 1 : 0;

  if (rc == CDD_C_SUCCESS && is_legacy_c89) {
    g_cdd_step_fail = 100000;
    rc = c_lower_legacy_passes(&lctx);
    leg_steps = 100000 - g_cdd_step_fail;
    g_cdd_step_fail = 0;
    if (rc == CDD_C_SUCCESS)
      rc = test_c_low_token_hash(t, &h2);
    leg_mutated = (h2 != h1) ? 1 : 0;
  }

  if (rc == CDD_C_SUCCESS && with_dce && (is_msvc || is_legacy_c89)) {
    g_cdd_step_fail = 100000;
    rc = c_lower_const_zero_dce(&lctx);
    dce_steps = 100000 - g_cdd_step_fail;
    g_cdd_step_fail = 0;
  }

  rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
  rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
  t = NULL;
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (mod_mutated || !leg_mutated) {
    for (fi = 1; fi <= mod_steps; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS)
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      g_cdd_step_fail = fi;
      g_cdd_last_alloc_err = c_lower_modern_passes(&lctx);
      g_cdd_step_fail = 0;
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  if (is_legacy_c89 && (leg_mutated || !mod_mutated)) {
    for (fi = 1; fi <= leg_steps; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS)
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      if (mod_mutated) {
        rc = c_lower_modern_passes(&lctx);
        if (rc != CDD_C_SUCCESS) {
          rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
          return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
        }
      }
      g_cdd_step_fail = fi;
      g_cdd_last_alloc_err = c_lower_legacy_passes(&lctx);
      g_cdd_step_fail = 0;
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  if (with_dce && dce_steps > 1) {
    for (fi = 1; fi <= dce_steps; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS)
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      if (mod_mutated) {
        rc = c_lower_modern_passes(&lctx);
        if (rc != CDD_C_SUCCESS) {
          rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
          return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
        }
      }
      if (leg_mutated && is_legacy_c89) {
        rc = c_lower_legacy_passes(&lctx);
        if (rc != CDD_C_SUCCESS) {
          rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
          return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
        }
      }
      g_cdd_step_fail = fi;
      g_cdd_last_alloc_err = c_lower_const_zero_dce(&lctx);
      g_cdd_step_fail = 0;
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;
}
#endif

/**
 * @brief Golden regression test for Phase 3.1 Modern & Legacy MSVC passes
 * (VLAs + hybrid mode + `sizeof(vla)`, array param qualifiers `[static N]` /
 * `[restrict N]`, `_Complex`, `_Atomic`, `_Thread_local`, `restrict`, and C23
 * `[[...]]` / `nullptr` / `constexpr` / `1'000` / `<stdckdint.h>`).
 * @return Greatest test result.
 */
TEST test_c_lowering_phase_3_1_modern_and_vla_hybrid(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  const char *src1 =
      "#include <complex.h>\n"
      "#include <stdckdint.h>\n"
      "_Thread_local int g_tls = 0;\n"
      "constexpr int k_cap = 1'000;\n"
      "_Atomic(int) g_counter = 0;\n"
      "[[nodiscard]] int proc_arr(int rows, int cols, int buf[static 16],\n"
      "                           char p[restrict 8], int vla_p[rows]) {\n";
  const char *src2 = "  void *np = nullptr;\n"
                     "  int mat[rows][cols + 1];\n"
                     "  size_t msz = sizeof(mat);\n"
                     "  double _Complex z1 = 2.0i;\n"
                     "  double _Complex z2 = z1 + 3.0;\n"
                     "  int ov_out = 0;\n"
                     "  int ov = ckd_add(&ov_out, rows, cols);\n"
                     "  g_counter += 2;\n"
                     "  g_counter++;\n"
                     "  if (np == nullptr && creal(z2) > 0.0) {\n"
                     "    return atomic_load ? (int)msz + ov : g_counter;\n"
                     "  }\n"
                     "  return g_counter;\n"
                     "}\n";
  char full_src[1536];
  CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s", src1, src2);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.vla_mode = CDD_VLA_MODE_HYBRID;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "__declspec(thread) int g_tls") != NULL);
  ASSERT(strstr(out, "const int k_cap = 1000;") != NULL);
  ASSERT(strstr(out, "volatile int g_counter") != NULL);
  ASSERT(strstr(out, "_Check_return_ int proc_arr") != NULL);
  ASSERT(strstr(out, "int *buf") != NULL);
  ASSERT(strstr(out, "char * __restrict p") != NULL);
  ASSERT(strstr(out, "int *vla_p") != NULL);
  ASSERT(strstr(out, "((void *)0)") != NULL);
  ASSERT(strstr(out, "__cdd_vla_hp_mat") != NULL);
  ASSERT(strstr(out, "((rows) * (cols + 1)) * sizeof(*mat)") != NULL);
  ASSERT(strstr(out, "_Dcomplex") != NULL);
  ASSERT(strstr(out, "z1 = awm_cmake(0.0, (double)(2.0))") != NULL);
  ASSERT(strstr(out, "awm_cadd(") != NULL);
  ASSERT(strstr(out, "awm_creal(") != NULL);
  ASSERT(strstr(out, "__cdd_ckd_add(") != NULL);
  ASSERT(strstr(out, "atomic_fetch_add(&(g_counter), (2))") != NULL);
  ASSERT(strstr(out, "atomic_fetch_add(&(g_counter), 1)") != NULL);
  ASSERT(strstr(out, "atomic_load(&(g_counter))") != NULL);
  ASSERT(strstr(out, "if (__cdd_vla_hp_mat) free(mat);") != NULL);

  free(out);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Golden regression test for Phase 3.2 Legacy MSVC (`2005-2017` / C89)
 * passes (mixed declarations & `for`-init hoisting with collision renaming,
 * designated struct & array initializers, compound literals, legacy keywords,
 * `UI64`/`I64` suffixes, `//` line comments, and `%zu`/`%lld` printf strings).
 * @return Greatest test result.
 */
TEST test_c_lowering_phase_3_2_legacy_msvc_c89(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  const char *src1 = "// Top-level C99 line comment\n"
                     "struct Vec2 { int x; int y; };\n"
                     "_Static_assert(sizeof(int) >= 4, \"int32\");\n"
                     "static struct Vec2 g_v = { .y = 20, .x = 10 };\n"
                     "static int g_tbl[5] = { [1] = 11, [3] = 33 };\n"
                     "_Noreturn void fatal_stop(void);\n";
  const char *src2 = "static inline int legacy_fn(int n) {\n"
                     "  int acc = 1;\n"
                     "  acc += 2; // mid-line C99 comment\n"
                     "  _Alignas(16) int mid_x = n + 5;\n"
                     "  unsigned long long big = 42ULL;\n"
                     "  struct Vec2 cl_v = (struct Vec2){ .y = 9, .x = 7 };\n"
                     "  int arr_d[4] = { [2] = mid_x };\n"
                     "  for (int i = 0; i < 3; i++) { acc += i; }\n"
                     "  for (int i = 1; i < 4; i++) { acc += i; }\n"
                     "  const char *fn = __func__;\n"
                     "  size_t al = _Alignof(double);\n"
                     "  printf(\"%zu %lld %s\\n\", al, (long long)big, fn);\n"
                     "  return acc + cl_v.x + arr_d[2] + g_v.x + g_tbl[1];\n"
                     "}\n";
  char full_src[2048];
  CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s", src1, src2);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.msvc_ver = 1310;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Verify zero remaining `//` comments */
  ASSERT(strstr(out, "//") == NULL);
  ASSERT(strstr(out, "/*  Top-level C99 line comment */") != NULL ||
         strstr(out, "/* Top-level C99 line comment */") != NULL);
  /* Static assert & _Noreturn & inline */
  ASSERT(strstr(out, "typedef char __cdd_sa_1[(sizeof(int) >= 4) ? 1 : -1]") !=
         NULL);
  ASSERT(strstr(out, "__declspec(noreturn) void fatal_stop") != NULL);
  ASSERT(strstr(out, "static __inline int legacy_fn") != NULL);
  /* Ordered C89 positional static designated initializers */
  ASSERT(strstr(out, "static struct Vec2 g_v = { 10, 20 }") != NULL);
  ASSERT(strstr(out, "static int g_tbl[5] = { 0, 11, 0, 33 }") != NULL);
  /* Compound literal, collision-safe `for` hoisting, mid-block decl hoisting */
  ASSERT(strstr(out, "__cdd_cl_1") != NULL);
  ASSERT(strstr(out, "__cdd_for_i_1") != NULL);
  ASSERT(strstr(out, "int mid_x;") != NULL);
  ASSERT(strstr(out, "mid_x = n + 5;") != NULL);
  ASSERT(strstr(out, "arr_d[2] = mid_x;") != NULL);
  /* Legacy literals, keywords & printf format specifiers */
  ASSERT(strstr(out, "42UI64") != NULL);
  ASSERT(strstr(out, "\"legacy_fn\"") != NULL);
  ASSERT(strstr(out, "__alignof(double)") != NULL);
  ASSERT(strstr(out, "\"%Iu %I64d %s\\n\"") != NULL);

  free(out);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Golden regression test for Phase 3.3 `msvc_port`
 * (`--with-auto-win-msvc`, 2-arg `mkdir` vs 1-arg `setmode` vs 2-arg `setmode`,
 * `--rename-main`, empty TU `typedef int __awm_nonempty_tu;`) and `safe_crt`
 * (`CDD_SAFE_CRT_MSVC_ONLY`).
 * @return Greatest test result.
 */
TEST test_c_lowering_phase_3_3_interop(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. `--with-auto-win-msvc` + `--rename-main` + 1-arg BSD `setmode` */
  {
    const char *awm_src = "#include <unistd.h>\n"
                          "int main(int argc, char **argv) {\n"
                          "  void *m = setmode(\"0755\");\n"
                          "  mkdir(\"/tmp/d\", 0755);\n"
                          "  read(0, m, 1);\n"
                          "  return argc;\n"
                          "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = 1;
    cfg.rename_main = "awm_tool_main";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(awm_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#ifndef _MSC_VER") == NULL);
    ASSERT(strstr(out, "int awm_tool_main(int argc") != NULL);
    ASSERT(strstr(out, "bsd_setmode(\"0755\")") != NULL);
    ASSERT(strstr(out, "mkdir(\"/tmp/d\", 0755)") != NULL);
    ASSERT(strstr(out, "read(0, m, 1)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Without `auto-win-msvc`: 2-arg `mkdir(p, m)` -> `_mkdir(p)` and 2-arg
     `setmode(fd, m)` -> `_setmode(fd, m)` */
  {
    const char *raw_src = "void fs_ops(int fd) {\n"
                          "  mkdir(\"dir\", 0755);\n"
                          "  setmode(fd, 0x8000);\n"
                          "}\n";
    memset(&cfg, 0, sizeof(cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(raw_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "_mkdir(\"dir\")") != NULL);
    ASSERT(strstr(out, "_setmode(fd, 0x8000)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Empty TU `typedef int __awm_nonempty_tu;` injection */
  {
    const char *empty_src = "/* only comment in translation unit */\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(empty_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "typedef int __awm_nonempty_tu;") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. `safe_crt` `--safe-crt=msvc-only` (`CDD_SAFE_CRT_MSVC_ONLY`) */
  {
    const char *sc_src = "void copy_s(void) {\n"
                         "  char buf[32];\n"
                         "  strcpy(buf, \"abc\");\n"
                         "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.safe_crt_mode = CDD_SAFE_CRT_MSVC_ONLY;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(sc_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "strcpy_s(") != NULL);
    ASSERT(strstr(out, "#ifdef _MSC_VER") == NULL);
    ASSERT(strstr(out, "#else") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Error-percolation and OOM fault-injection suite for
 * `cdd_transform_c_lowering`.
 * @return Greatest test result.
 */
TEST test_c_lowering_errors_and_oom(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  int fail_at;
  const char *oom_src = "struct P { int a; int b; };\n"
                        "int f(int n, int arr[static 4]) {\n"
                        "  int v[n + 1];\n"
                        "  _Atomic int ac = 0;\n"
                        "  double _Complex z = 1.0i;\n"
                        "  ac += 1;\n"
                        "  struct P p = (struct P){ .b = 2, .a = 1 };\n"
                        "  for (int i = 0; i < 2; i++) { p.a += i; }\n"
                        "  printf(\"%zu\\n\", sizeof(v));\n"
                        "  return p.a + (int)creal(z) + ac + arr[0];\n"
                        "}\n";

  memset(&cfg, 0, sizeof(cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_c_lowering(NULL, &cfg));
  cfg.msvc_ver = -1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  cfg.msvc_ver = 1310;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.vla_mode = CDD_VLA_MODE_HYBRID;
  for (fail_at = 1; fail_at <= 60; fail_at++) {
    cdd_c_error_t rc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(oom_src), &tree));
    g_cdd_alloc_fail = fail_at;
    rc = cdd_transform_c_lowering(tree, &cfg);
    g_cdd_alloc_fail = 0;
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
#endif
  PASS();
}

/**
 * @brief Exhaustive branch test covering `float _Complex`, all `_Atomic` ops,
 * VLA `malloc`/`alloca` + loop `break`/`continue`, union designators, array &
 * file-scope compound literals, and full `cdd_transform_pipeline` under strict
 * ISO C89.
 * @return Greatest test result.
 */
TEST test_c_lowering_branches_and_pipeline_c89(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  const char *src1 =
      "struct Item { int k; int v; };\n"
      "union Val { int i; double d; };\n"
      "static struct Item *g_item_ptr = &(struct Item){ 3, 4 };\n"
      "float _Complex cf_ops(float _Complex a, float _Complex b) {\n"
      "  float _Complex c = a - b;\n"
      "  float _Complex d = c * 2.0fi;\n"
      "  float _Complex q = d / a;\n"
      "  return (q == c || q != a) ? conjf(q) : awm_cmakef(cimagf(q), 0.0f);\n"
      "}\n";
  const char *src2 =
      "int full_pipeline_fn(int n, const int ro[const 4], int dyn_a[*]) {\n"
      "  _Atomic int st = 0;\n"
      "  ++st;\n"
      "  --st;\n"
      "  st--;\n"
      "  st -= 1;\n"
      "  st |= 2;\n"
      "  st &= 3;\n"
      "  st ^= 1;\n"
      "  st = 9;\n"
      "  for (int k = 0; k < n; k++) {\n"
      "    int vbuf[n + 2];\n"
      "    if (k == 1) continue;\n"
      "    if (k == 2) break;\n"
      "    vbuf[0] = ro[0] + dyn_a[0];\n"
      "  }\n"
      "  union Val u = { .d = 1.5 };\n"
      "  int *arr_cl = (int[]){ 7, 8 };\n"
      "  int ex = ({ int inner = 4; inner + 1; });\n"
      "  return st + (int)u.d + arr_cl[0] + ex + g_item_ptr->k;\n"
      "}\n";
  char full_src[2048];
  CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s", src1, src2);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
  cfg.vla_mode = CDD_VLA_MODE_MALLOC;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(
                               tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "static struct Item __cdd_cl_1") != NULL);
  ASSERT(strstr(out, "_Fcomplex") != NULL);
  ASSERT(strstr(out, "awm_csubf(") != NULL);
  ASSERT(strstr(out, "awm_cmulf(") != NULL);
  ASSERT(strstr(out, "awm_cdivf(") != NULL);
  ASSERT(strstr(out, "awm_ceqf(") != NULL);
  ASSERT(strstr(out, "const int * const ro") != NULL);
  ASSERT(strstr(out, "int *dyn_a") != NULL);
  ASSERT(strstr(out, "atomic_fetch_sub(") != NULL);
  ASSERT(strstr(out, "atomic_fetch_or(") != NULL);
  ASSERT(strstr(out, "atomic_fetch_and(") != NULL);
  ASSERT(strstr(out, "atomic_fetch_xor(") != NULL);
  ASSERT(strstr(out, "atomic_store(") != NULL);
  ASSERT(strstr(out, "{ free(vbuf); continue; }") != NULL);
  ASSERT(strstr(out, "{ free(vbuf); break; }") != NULL);
  ASSERT(strstr(out, "u.d = 1.5;") != NULL);
  ASSERT(strstr(out, "__cdd_cl_2[0] = 7;") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr_") != NULL);

  free(out);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Golden CST regression test covering all remaining Legacy MSVC, Modern
 * MSVC, Watcom, and ISO C89 branches in `c_lowering_modern.c` and
 * `c_lowering_legacy.c`.
 * @return Greatest test result.
 */
TEST test_c_lowering_golden_exhaustive_legacy_modern(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Modern MSVC: scoped C23 attributes, enum/sizeof non-VLA, void-return &
        hybrid loop VLA unwind, long double complex, _Complex_I, scalar + z */
  {
    const char *m1 =
        "#include <complex.h>\n"
        "enum { K_DIM = 4 };\n"
        "thread_local int g_t1 = 0;\n"
        "__thread int g_t2 = 0;\n"
        "[[gnu::noreturn]] void halt_now(void);\n"
        "[[__deprecated__]] int old_api(int * restrict p) { return *p; }\n";
    const char *m2 =
        "void vla_void_fn(int n) {\n"
        "  int fixed_b[sizeof(int) + K_DIM];\n"
        "  [[maybe_unused]] int v_loc[n + 1];\n"
        "  fixed_b[0] = 1;\n"
        "  if (n <= 0) return;\n"
        "  for (int i = 0; i < n; i++) {\n"
        "    int hv[n + 2];\n"
        "    hv[0] = i;\n"
        "    switch (i) { case 0: [[fallthrough]]; default: break; }\n"
        "    if (i == 1) continue;\n"
        "    if (i == 2) break;\n"
        "  }\n"
        "}\n";
    const char *m3 =
        "double complex cplx_more(long double complex ld, float _Complex fz) "
        "{\n"
        "  double complex z = _Complex_I;\n"
        "  double complex s = 3.0 + z;\n"
        "  int ov = 0;\n"
        "  int r = ckd_sub(&ov, 5, 2) + ckd_mul(&ov, 3, 4);\n"
        "  return (cimag(s) > (double)crealf(fz) + (double)r) ? conj(s) : z;\n"
        "}\n";
    char m_src[2048];
    CDD_SNPRINTF(m_src, sizeof(m_src), "%s%s%s", m1, m2, m3);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_HYBRID;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(m_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__declspec(noreturn) void halt_now") != NULL);
    ASSERT(strstr(out, "__declspec(deprecated) int old_api") != NULL);
    ASSERT(strstr(out, "int * __restrict p") != NULL);
    ASSERT(strstr(out, "fixed_b[sizeof(int) + K_DIM]") != NULL);
    ASSERT(strstr(out, "awm_cimag(") != NULL);
    ASSERT(strstr(out, "awm_crealf(") != NULL);
    ASSERT(strstr(out, "awm_conj(") != NULL);
    ASSERT(strstr(out, "__cdd_ckd_sub(") != NULL);
    ASSERT(strstr(out, "__cdd_ckd_mul(") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Legacy MSVC + ISO C99 + Watcom: mixed positional/designated inits,
        multi-var for hoisting, all printf format specifiers, LL -> I64 */
  {
    const char *l1 = "enum { E_TWO = 2 };\n"
                     "typedef int my_item_t;\n"
                     "struct Pair3 { int a; const void *p; int c; };\n"
                     "static struct Pair3 g_p3 = { 1, .c = sizeof(my_item_t) + "
                     "E_TWO, .p = NULL };\n"
                     "static int g_mix[4] = { 9, [2] = E_TWO };\n";
    const char *l2 =
        "int leg_more(int n) {\n"
        "  long long s64 = 12LL;\n"
        "  int plain = 1;\n"
        "  plain++;\n"
        "  struct Pair3 d_p = { n, .c = n + 1 };\n"
        "  int d_arr[4] = { 5, [2] = n };\n"
        "  for (int i = 0, j = 3; i < j; i++) { plain += i; }\n"
        "  printf(\"plain %s\\n\", \"ok\");\n"
        "  printf(\"100%% \\\" %08zx %-4td %ti %llu %llX %lli %jd %ji\\n\",\n"
        "         (size_t)1, (ptrdiff_t)2, (ptrdiff_t)3, 4ULL, 5ULL, 6LL, 7LL, "
        "8LL);\n"
        "  return plain + d_p.c + d_arr[0] + g_p3.a + g_mix[0] + (int)s64;\n"
        "}\n";
    char l_src[2048];
    CDD_SNPRINTF(l_src, sizeof(l_src), "%s%s", l1, l2);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1310;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(l_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "12I64") != NULL);
    ASSERT(strstr(out, "%08Ix") != NULL);
    ASSERT(strstr(out, "%-4Id") != NULL);
    ASSERT(strstr(out, "%I64u") != NULL);
    ASSERT(strstr(out, "%I64X") != NULL);
    ASSERT(strstr(out, "%I64d") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Strict ISO C89 + ISO C99 + Watcom dialect variations */
  {
    const char *iso_src = "static_assert(1, \"ok\");\n"
                          "__thread int tls_v = 0;\n"
                          "_Noreturn inline void c89_die(int * restrict p) {\n"
                          "  _Alignas(8) int x = (int)_Alignof(double);\n"
                          "  *p = x;\n"
                          "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(iso_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "/* thread_local */") != NULL);
    ASSERT(strstr(out, "struct { char _c; double _x; }") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("[[noreturn]] void c99_die(void);\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "_Noreturn void c99_die") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "inline int wfn(void) { return 0; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__inline int wfn") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Comprehensive coverage test for remaining branches in
 * `c_lowering_modern.c` and `c_lowering_legacy.c`, including VLA modes, array
 * parameter qualifiers, `_Complex` & `_Atomic` forms, C23 features, legacy
 * hoisting/designators/literals/suffixes/formats, and 5-way OOM sweeps.
 * @return Greatest test result.
 */
TEST test_c_lowering_complete_coverage(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Modern C lowering: VLA modes (alloca, fallback malloc, hybrid) across
        MSVC & ISO_C89, bare sizeof vla, multi-dim VLA, void/value return VLA
        cleanup, array param qualifiers, _Complex, _Atomic, and C23 */
  {
    const char *m_s1 =
        "#include <complex.h>\n"
        "#include <stdckdint.h>\n"
        "/* lead */ constexpr int k_mil = 1'000'000;\n"
        "thread_local int g_tl1 = 0;\n"
        "_Thread_local int g_tl2 = 0;\n"
        "__thread int g_tl3 = 0;\n"
        "[[nodiscard]] [[warn_unused_result]] int mod_arr(\n"
        "    int a[static 4][8], int b[restrict], int c[volatile],\n"
        "    int d[const static 8], int e[sizeof(int[2])]) {\n"
        "  return a[0][0] + b[0] + c[0] + d[0] + e[0] + k_mil;\n"
        "}\n";
    const char *m_s2 =
        "[[noreturn]] void mod_die(void);\n"
        "[[deprecated(\"x\")]] [[vendor::attr(a[0])]] void vla_void(int r, int "
        "c) {\n"
        "  /* c */ [[maybe_unused]] int ext_a[] = { 1, 2 };\n"
        "  int m[r][c];\n"
        "  int v2[ext_a[0] + r];\n"
        "  size_t sz = sizeof m + sizeof v2;\n"
        "  int k;\n"
        "  for (k = 0; k < r; k++) ext_a[0] += (int)sz;\n"
        "  do { m[0][0] = ext_a[0] + v2[0]; } while (0);\n"
        "  if (r == 1) { [[fallthrough]]; return; }\n"
        "}\n";
    const char *m_s3 =
        "int mod_cplx_atom(int r, int c) {\n"
        "  void *np = nullptr;\n"
        "  int vla[r + 1];\n"
        "  size_t vsz = sizeof vla;\n"
        "  float _Complex zf1 = 2.0fi;\n"
        "  float _Complex zf2 = (zf1 - 1.0f) * (2.0fi + zf1) / zf1;\n"
        "  double _Complex z1 = 3.0i;\n"
        "  double _Complex z2 = 4.0j;\n"
        "  double _Complex z3 = (z1 + z2) / (z1 - z2) + (z1 * z2);\n"
        "  long double _Complex zld = 5.0i;\n";
    const char *m_s4 =
        "  _Atomic(int) ac0 = 0;\n"
        "  _Atomic long al0 = 1;\n"
        "  _Atomic int a = 1, b = 2;\n"
        "  int mul_v = r * a;\n"
        "  ++a; a++; --a; a--;\n"
        "  a += (1 + 2); a -= 1; a |= 2; a &= 3; a ^= 4;\n"
        "  b = (a + 1);\n"
        "  int ov = 0;\n"
        "  int ok = ckd_add(&ov, r, c) + ckd_sub(&ov, r, 1) + ckd_mul(&ov, r, "
        "2);\n"
        "  if (np == nullptr && z1 == z2 && zf1 != zf2 && creall(zld) >= 0.0)\n"
        "    return (int)vsz + mul_v + ac0 + (int)al0 + b + ok + "
        "(int)creal(z3);\n"
        "  return a + b;\n"
        "}\n";
    char m_src[2048];
    int m_case;
    CDD_SNPRINTF(m_src, sizeof(m_src), "%s%s%s%s", m_s1, m_s2, m_s3, m_s4);

    for (m_case = 0; m_case < 6; m_case++) {
      memset(&cfg, 0, sizeof(cfg));
      if (m_case == 0) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
      } else if (m_case == 1) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
        cfg.fallback_vla_to_malloc = 1;
      } else if (m_case == 2) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.vla_mode = CDD_VLA_MODE_HYBRID;
      } else if (m_case == 3) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
      } else if (m_case == 4) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.vla_mode = CDD_VLA_MODE_HYBRID;
      } else {
        cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
        cfg.vla_mode = CDD_VLA_MODE_MALLOC;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(m_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "1000000") != NULL);
      if (m_case == 0) {
        ASSERT(strstr(out, "_alloca(") != NULL);
        ASSERT(strstr(out, "awm_cmakef(") != NULL);
        ASSERT(strstr(out, "awm_cdiv(") != NULL);
        ASSERT(strstr(out, "atomic_fetch_add(&(b)") == NULL);
        ASSERT(strstr(out, "atomic_store(&(b)") != NULL);
      } else if (m_case == 1) {
        ASSERT(strstr(out, "free(m);") != NULL);
        ASSERT(strstr(out, "free(vla);") != NULL);
      } else if (m_case == 3) {
        ASSERT(strstr(out, "alloca(") != NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. Legacy C89/MSVC lowering: braceless & braced colliding for-init
        hoisting, mid-block pointer/typedef/static/extern/__int128 decls,
        typedef struct & union & sparse array designators, file/func compound
        literals, comments with star-slash, I64 suffixes, Alignas/Alignof, and
        printf formats */
  {
    const char *l_s1 = "// comment with */ inside\r\n"
                       "typedef int MyInt;\n"
                       "typedef struct PtTag { int x; int y; } Pt;\n"
                       "union U { int a; double b; };\n"
                       "_Static_assert(1, \"ok\");\n"
                       "static_assert(1, \"ok2\");\n"
                       "_Noreturn void leg_halt(void);\n"
                       "int *gp = (int[]){ 1, 2, 3 };\n"
                       "static int g_2d[2][2] = { [1] = { 3, 4 } };\n"
                       "static int g_ix[8] = { [sizeof(int[1])] = 9 };\n";
    const char *l_s2 =
        "int leg_cov(int x, int y) {\n"
        "  int sum = 0;\n"
        "  void *c_inits[3] = { NULL, (void *)sizeof(int), (void "
        "*)sizeof(MyInt) };\n"
        "  Pt p = { .y = 2, .x = 1 };\n"
        "  union U u = { .b = 1.5 };\n"
        "  int arr[8] = { [1] = x, [5] = y };\n"
        "  int arr2[4] = { [1] = arr[0], [2] = (x + y) };\n"
        "  Pt p_dyn = { .y = arr[1], .x = (x + 1) };\n"
        "  Pt p2 = (Pt){ 10, 20 };\n";
    const char *l_s3 =
        "  int *ap = (int[ ]){ (1 + 2), 3 };\n"
        "  sum += (1 + 2) + ((Pt){ 5, 6 }).x + ap[0] + (c_inits[0] != NULL);\n"
        "  for (int i = (0); i < 2; i++) sum += i;\n"
        "  for (int i = 0; i < 3; i++) sum += i * 2;\n"
        "  for (int i = 0; i < 3; i++) { int *pi = &i; if (i > 0) { sum += "
        "*pi; } }\n"
        "  for (struct PtTag *ps = &p, *ps2 = 0; ps != 0; ps = ps2) { sum += "
        "ps->x; }\n"
        "  { { sum += 1; } }\n";
    const char *l_s4 = "  if (sum > 0) { if (sum > 1) { sum += 2; } }\n"
                       "  int *p_m = 0, **pp_m = &p_m;\n"
                       "  typedef int LocalT;\n"
                       "  static int s_loc = 7;\n"
                       "  extern int g_ext_v;\n"
                       "  __int128 big_i = 1;\n"
                       "  MyInt ty_v = 4;\n"
                       "  __declspec(align(8)) int ds_v = 2;\n"
                       "  _Alignas((8)) int al_v = (int)_Alignof(int);  \n"
                       "  unsigned long long u1 = 10ull + 10uLL + 10Ull;\n"
                       "  long long s1 = 10ll + 10LL;\n";
    const char *l_s5a =
        "  lbl_done: sum += *pp_m ? **pp_m : 0;\n"
        "  printf(\"%% %zu %zd %zx %zX %lld %lli %llu %llx %llX %jd %ju %td "
        "%tu %-8.2zu\\n\",\n"
        "         (size_t)1, (size_t)2, (size_t)3, (size_t)4, 5LL, 6LL, 7ULL,\n"
        "         8ULL, 9ULL, 10LL, 11ULL, (ptrdiff_t)12, (size_t)13, "
        "(size_t)14);\n";
    const char *l_s5b =
        "  printf(\"%+lld % lli %#llx %llo %*zu %zo %jx %jX\\n\",\n"
        "         1LL, 2LL, 3ULL, 4ULL, 4, (size_t)5, (size_t)6, 7ULL, 8ULL);\n"
        "  return sum + p.x + (int)u.b + arr[1] + arr2[1] + p_dyn.y + p2.x +\n"
        "         s_loc + (LocalT)big_i + ty_v + ds_v + al_v + (int)u1 + "
        "(int)s1 + gp[0] + g_2d[1][0] + g_ix[4];\n"
        "}\n";
    char l_src[3072];
    int l_case;
    CDD_SNPRINTF(l_src, sizeof(l_src), "%s%s%s%s%s%s", l_s1, l_s2, l_s3, l_s4,
                 l_s5a, l_s5b);

    for (l_case = 0; l_case < 3; l_case++) {
      memset(&cfg, 0, sizeof(cfg));
      if (l_case == 0) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        cfg.msvc_ver = 1300;
      } else if (l_case == 1) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      } else {
        cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
        cfg.target_c89 = 1;
        cfg.msvc_ver = 1300;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(l_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "static int __cdd_cl_") != NULL);
      if (l_case == 0) {
        ASSERT(strstr(out, "10UI64") != NULL);
        ASSERT(strstr(out, "10I64") != NULL);
        ASSERT(strstr(out, "%-8.2Iu") != NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 3. Full OOM fault-injection sweeps across MSVC_LEGACY (msvc_ver=1300) and
        MSVC_MODERN for alloc, strdup, cst_realloc, alloc_token, alloc_node */
#ifdef CDD_BUILD_TESTS
  {
    const char *oom_leg =
        "// cmt */ end\n"
        "typedef struct { int x; int y; } Pt;\n"
        "_Static_assert(1, \"ok\");\n"
        "int *gp = (int[]){ 1, 2 };\n"
        "int fl(int x) {\n"
        "  int s = 1;\n"
        "  Pt p = { .y = 2, .x = 1 };\n"
        "  int a[4] = { [1] = x };\n"
        "  Pt p2 = (Pt){ 3, 4 };\n"
        "  for (int i = 0; i < 2; i++) s += i;\n"
        "  for (int i = 0; i < 2; i++) s += i;\n"
        "  int *mp = 0;\n"
        "  _Alignas(8) unsigned long long u = 10ull + (unsigned long "
        "long)_Alignof(int);\n"
        "  printf(\"%zu %lld\\n\", (size_t)s, 10ll);\n"
        "  return s + p.x + a[1] + p2.y + (mp != 0) + (int)u + gp[0];\n"
        "}\n";
    const char *oom_mod =
        "#include <complex.h>\n"
        "#include <stdckdint.h>\n"
        "constexpr int k = 1'000'000;\n"
        "thread_local int gt = 0;\n"
        "[[nodiscard]] int fm(int r, int a[static 4][8], int b[restrict]) {\n"
        "  void *np = nullptr;\n"
        "  int m[r][4];\n"
        "  size_t sz = sizeof m;\n"
        "  float _Complex z = 2.0fi;\n"
        "  float _Complex w = (z + 2.0fi) / z;\n"
        "  _Atomic int ac = 1, bc = 2;\n"
        "  ++ac; ac += 1; bc = 3;\n"
        "  int ov = 0;\n"
        "  int ok = ckd_add(&ov, r, k);\n"
        "  if (np == nullptr) return (int)sz + a[0][0] + b[0] + ac + bc + ok + "
        "(int)crealf(w);\n"
        "  return gt;\n"
        "}\n";
    int fi;
    int prof;
    int fkind;

    for (prof = 0; prof < 2; prof++) {
      const char *src_p = (prof == 0) ? oom_leg : oom_mod;
      memset(&cfg, 0, sizeof(cfg));
      if (prof == 0) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        cfg.msvc_ver = 1300;
      } else {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.vla_mode = CDD_VLA_MODE_HYBRID;
      }
      for (fkind = 0; fkind < 5; fkind++) {
        volatile int *fctr =
            (fkind == 0)
                ? &g_cdd_alloc_fail
                : ((fkind == 1)
                       ? &g_cdd_strdup_fail
                       : ((fkind == 2)
                              ? &g_cdd_cst_realloc_fail
                              : ((fkind == 3) ? &g_cdd_cst_alloc_token_fail
                                              : &g_cdd_cst_alloc_node_fail)));
        for (fi = 1; fi <= 35; fi++) {
          cdd_c_error_t rc;
          int rem;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(src_p), &tree));
          *fctr = fi;
          rc = cdd_transform_c_lowering(tree, &cfg);
          rem = *fctr;
          *fctr = 0;
          g_cdd_last_alloc_err = rc;
          ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
    }
  }
#endif

  /* Focused micro-cases & OOM sweeps for remaining c_lowering lines */
  {
    static const char *const k_low_micro[] = {
        "int f_triv(int a[ /* c */  static 4]);\n"
        "_Thread_local int tl_iso = 0; restrict int *rp_iso = 0;\n"
        "int f_eof(int a[static 4])",
        "int f_vla_ret1(int n) { int a[n]; return a[0]; }\n",
        "int f_vla_brk(int n, int *arr) {\n"
        "  while (n > 0) { int a[n]; if (n == 2) break; if (n == 3) continue; "
        "return sizeof a; }\n"
        "  int x = 0; x = x + arr[n]; int y = sizeof[0]; return x + y;\n"
        "}\n",
        "#include <complex.h>\n"
        "float complex g_fcz;\n",
        "#include <complex.h>\n"
        "void f_cplx(double _Complex z1, double _Complex z2) { "
        "int hx = 0x1i; double _Complex w = 1.0i + _Complex_I; "
        "w = [[nodiscard]] z1 + z1 * z2; }\n",
        "[[nodiscard]] + 1;\n",
        "void f_atom(int *arr) { _Atomic(int (*)(int)) fp; _Atomic int x = 1; "
        "arr[x] = 0; x++; if ((x += 1)) {} if ((x)) {} }\n",
        "typedef int my_td_c;\n"
        "struct In { int v; }; struct Out { struct In in; int y; };\n"
        "int g_big_arr[4] = { [200] = 1 };\n"
        "int g_ok_arr[4] = { [2] = [[maybe_unused]] sizeof(my_td_c) };\n"
        "void f_cl_des(int idx, int d[2]) {\n"
        "  int *p = (int[4]){ 1, 2, 3, 4 };\n"
        "  struct Out o = (struct Out){ .in = { 1 }, .y = 2 };\n"
        "  int a[4] = { [d[0]] = idx };\n"
        "  struct Out o2 = { .y = (idx + 1) };\n"
        "}\n",
        "int g_non_agg = { .a = 1 }; struct { int a; } = { .a = 1 };\n",
        "typedef int my_td_t;\n"
        "inline _Noreturn void f_leg(void) {\n"
        "  for (int i = 0) {}\n"
        "  for (int; ; ) { break; }\n"
        "  for (int i = 0; i < 2; i++) { int k = i; }\n"
        "  for (int i = 0; i < 2; i++) { int k = i; }\n"
        "  { [[fallthrough]] }\n"
        "  my_td_t = 1;\n"
        "  static int st_h = 3;\n"
        "  int __declspec(align((8))) al_h = 4;\n"
        "  int sz_a = (int)_Alignof((int));\n"
        "  const char *fn = __func__;\n"
        "  const char *fmt = \"%zu %lld\";\n"
        "  unsigned long long ull_v = 10ULL;\n"
        "}\n",
        "inline _Noreturn void f_leg2(void) { const char *fn = __func__; "
        "unsigned long long u = 10ULL; const char *s = \"%zu\"; }\n",
        "int g_c89_cmt = 1; // trailing line cmt\n",
        "#include <stdckdint.h>\n"
        "enum E1 { EC1 = 4 }; typedef struct S1 { int a; int b; } s1_t;\n"
        "static int gs_arr[3] = { 1, [2] = EC1 };\n"
        "static s1_t gs_st = { 1, .b = 2 };\n"
        "void f_all1(int n) {\n"
        "  int m2[n][2]; m2[0][1] = 1;\n"
        "  _Atomic int ax = 0; ++ax; ax += 2; ax = 3;\n"
        "  int loc_a[2] = { n, [1] = n };\n"
        "  s1_t loc_s = { n, .b = n };\n"
        "}\n",
        "typedef struct S1 { int a; int b; } s1_t;\n"
        "void f_all2(int n) {\n"
        "  int cl_sc = (int){ n };\n"
        "  for (s1_t s = { 0 }; s.a < 1; s.a++) {}\n"
        "  if (n > 0) { struct TLoc { int z; }; }\n"
        "  s1_t mid_s = { 1, 2 }; int mid_a[2] = { 1, 2 }; int mid_v = n;\n"
        "  _Alignas(8) int alv = (int)_Alignof(int);\n"
        "  _Static_assert(1, \"ok\");\n"
        "}\n",
        "_Alignas(8) int g_iso_al = 0;\n",
        "void f_mod_alloca(int n) { int a[n]; a[0] = 1; }\n",
        "typedef struct JTag { int k; union { int v; } u; } J;\n"
        "struct BP { const char *n; int c; };\n"
        "int gop(int a); void gcall(const char *s, int v);\n"
        "void f_jv(int x) {\n"
        "  struct BP defs[] = { {\"a\", gop(1)}, {\"b\", gop((2))} };\n"
        "  J j = {\n"
        "#ifdef USE_X\n"
        "    1\n"
        "#else\n"
        "    2,\n"
        "#endif\n"
        "    , { .v = x }\n"
        "  };\n"
        "  double z = 1.0 / 0.0;\n"
        "  gcall(defs[0].n, j.k + (int)z);\n"
        "}\n",
        "enum MixedE { kArrBnd = 4 };\n"
        "const int k_fc = 7;\n"
        "static const int *g_fcp = &k_fc;\n"
        "static int g_fcv = +k_fc;\n"
        "int ext_p_inl(int x);\n"
        "int same_ln(int x) { return x; }\n"
        "int diff_len_fn(int x);\n"
        "inline int ext_p_inl(int x) { return x + 1; }\n"
        "inline int (par_inl)(int x) { return x; }\n"
        "void fn_fp_arr(const int (*cb)(int), int a[kArrBnd]);\n",
        "void f_mid_c89(int n) {\n"
        "  n++;\n"
        "  char s1[] = \"a\", s2[] = \"b\";\n"
        "  int a_nb[] = { 1, 2 };\n"
        "  const char * pa[2] = { \"x\", \"y\" };\n"
        "  int m1 = n, m2 = n;\n"
        "  (void)s1; (void)s2; (void)a_nb; (void)pa; (void)m1; (void)m2;\n"
        "}\n",
        "struct DotS { int i; };\n"
        "void f_split_a(int (*cb)(int), int n) {\n"
        "  n++;\n"
        "#pragma pack()\n"
        "#ifdef NB_PP\n"
        "  int nb1 = 1;\n"
        "#else\n"
        "  int nb2 = 2;\n"
        "#endif\n"
        "#ifndef IN_B\n"
        "  int in_pp = 1;\n"
        "#endif\n"
        "#endif\n"
        "  (void)cb;\n"
        "}\n",
        "struct DotS2 { int i; };\n"
        "void f_split_a2(int (*cb)(int), int n) {\n"
        "#ifdef P_ELIF\n"
        "  {\n"
        "#elif P_ELIF2\n"
        "  {\n"
        "#else\n"
        "  {\n"
        "#endif\n"
        "  }\n"
        "  struct DotS2 st, *sp = &st;\n"
        "  st.i = cb ? cb(n) : 0; sp->i = 0;\n"
        "  if (0) for;\n"
        "  int i = 1;\n"
        "  for (int j = (0); j < 1; j++) { st.i += j; }\n"
        "  for (int k = 0; k < 1; k++) st.i += k;\n"
        "  for (int i = 0; i < 1; i++) st.i += i;\n"
        "}\n",
        "void f_split_b(int n) {\n"
        "#ifdef SP_H\n"
        "  if (n > 0) {\n"
        "#else\n"
        "  {\n"
        "#endif\n"
        "    int vs[n];\n"
        "    for (int z = 0; z < 1; z++) vs[0] = z;\n"
        "    int tail_m = vs[0];\n"
        "    (void)tail_m;\n"
        "  }\n"
        "}\n"};
    size_t mi;
    int fi;
    char sbuf[16];

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, c_low_prepend_root(NULL, "x"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_low_slice_text(NULL, 0, 0, NULL, 0));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_slice_text(NULL, 2, 1, sbuf, sizeof(sbuf)));
    {
      cdd_token_t stoks[4];
      char pp_b1[64];
      char pp_b2[9];
      memset(stoks, 0, sizeof(stoks));
      stoks[0].kind = CDD_TOKEN_OTHER;
      stoks[0].start = (const uint8_t *)"@";
      stoks[0].length = 1;
      stoks[1].kind = CDD_TOKEN_OTHER;
      stoks[1].start = (const uint8_t *)"#undef X";
      stoks[1].length = 8;
      stoks[1].offset = 2;
      stoks[2].kind = CDD_TOKEN_IDENTIFIER;
      stoks[2].start = (const uint8_t *)"a";
      stoks[2].length = 1;
      stoks[2].offset = 11;
      stoks[3].kind = CDD_TOKEN_PREPROC_ENDIF;
      stoks[3].start = (const uint8_t *)"#endif";
      stoks[3].length = 6;
      stoks[3].offset = 13;
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_slice_text(stoks, 0, 4, pp_b1, sizeof(pp_b1)));
      ASSERT_EQ(CDD_C_SUCCESS, c_low_slice_text(stoks, 3, 4, pp_b2, 8));
    }

    for (mi = 0; mi < sizeof(k_low_micro) / sizeof(k_low_micro[0]); mi++) {
      memset(&cfg, 0, sizeof(cfg));
      if (mi == 16)
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      if (mi == 0 || mi == 11 || mi == 14) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.target_c89 = 1;
      } else if (mi == 15) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.msvc_ver = 1930;
      } else {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        cfg.msvc_ver = 1300;
      }
      cfg.vla_mode = (mi == 1 || mi == 2) ? CDD_VLA_MODE_MALLOC
                                          : (mi == 15 ? CDD_VLA_MODE_ALLOCA
                                                      : CDD_VLA_MODE_HYBRID);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_low_micro[mi]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

#ifdef CDD_BUILD_TESTS
      {
        volatile int *k_mctrs[7];
        int ci_m;
        k_mctrs[0] = &g_gnu_malloc_fail;
        k_mctrs[1] = &g_gnu_replace_fail;
        k_mctrs[2] = &g_gnu_bld_fail;
        k_mctrs[3] = &g_cdd_alloc_fail;
        k_mctrs[4] = &g_cdd_cst_alloc_token_fail;
        k_mctrs[5] = &g_cdd_cst_realloc_fail;
        k_mctrs[6] = &g_cdd_cst_alloc_node_fail;
        for (ci_m = 0; ci_m < 7; ci_m++) {
          for (fi = 1; fi <= 28; fi++) {
            int rem;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_low_micro[mi]), &tree));
            *k_mctrs[ci_m] = fi;
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            rem = *k_mctrs[ci_m];
            *k_mctrs[ci_m] = 0;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
            if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
              break;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                test_c_low_sweep_phases(k_low_micro[mi], &cfg, 0));
#endif
    }

    /* Empty base_tokens tree & NULL root tree */
    {
      cdd_cst_tree_t empty_tr;
      cdd_cst_node_t dummy_root;
      memset(&empty_tr, 0, sizeof(empty_tr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_transform_c_lowering(&empty_tr, &cfg));
      memset(&dummy_root, 0, sizeof(dummy_root));
      empty_tr.root = &dummy_root;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(&empty_tr, &cfg));
    }
  }

  PASS();
}

/**
 * @brief Unit test test_c_lowering_modern_branch_completion.
 * @return Greatest test result.
 */
TEST test_c_lowering_modern_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  int fi;

  /* 1. Helper edge calls: c_low_prepend_root(empty_root_null, NULL),
        c_low_slice_text(cap==0), detached wiped & unwiped tokens in span */
  {
    cdd_cst_tree_t t_no_root;
    char sb[8];
    memset(&t_no_root, 0, sizeof(t_no_root));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_low_prepend_root(&t_no_root, "int x;"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, c_low_prepend_root(tree, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_low_slice_text(tree->base_tokens->tokens, 0, 1, sb, 0));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_slice_text(tree->base_tokens->tokens, 2, 1,
                                              sb, sizeof(sb)));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Detached wiped (length == 0) token inside span */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("[[ a b c ]] int x;"), &tree));
    /* Detach `a` (wiping length=0) from CST node */
    {
      size_t cidx = 0;
      cdd_cst_node_t *pn = NULL;
      if (cdd_cst_find_node_for_token(tree->root, &tree->base_tokens->tokens[2],
                                      &cidx, &pn) == CDD_C_SUCCESS &&
          pn) {
        tree->base_tokens->tokens[2].length = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_remove_child(pn, cidx));
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. C23 attributes, digit separators, thread_local, array params, VLAs */
  {
    const char *m1 =
        "#include <stdckdint.h>\n"
        "enum E { EV_C = 4 };\n"
        "thread_local int id_twelve_ch = 0;\n"
        "[[_abcd]] [[__ab_]] [[__abc__]] [[gnu:one]] [[gnu::123]] [[123]] "
        "int g_at;\n"
        "int f_ap1(int a[static 4], int b[__restrict 4], int c[restrict 4],\n"
        "          int d[const 4], int e[volatile 4], int m[2][3]);\n"
        "int f_ap2(int n, int a[n][n], int b[sizeof(int)], int "
        "c[sizeof((int))],\n"
        "          int d[sizeof n], int e[EV_C], int (fp)[4], [4],\n"
        "          int p5[id5ch], int p6[id_6ch], int p8[id_8char], int "
        "p10[id_10chars]);\n";
    const char *m2 = "void f_void_helper(void) {}\n"
                     "void f_vla_void(int n) {\n"
                     "  int a[n];\n"
                     "  if (n == 1) return f_void_helper();\n"
                     "  return;\n"
                     "}\n"
                     "int f_vla_edges(int n, int **pp, int x) {\n"
                     "  typedef int t6name;\n"
                     "  t6name b_vla[n];\n"
                     "  int a[n];\n"
                     "  int *p_vla[n];\n"
                     "  int fixed_arr[4];\n"
                     "  { int br_vla[n]; } x = *pp[n];\n"
                     "  if (*pp[n]) {}\n"
                     "  x = x + *pp[n] - *pp[n];\n";
    const char *m3 =
        "  int s0 = (int)sizeof fixed_arr[0] + (int)sizeof(x);\n"
        "  int s1 = (int)sizeof(fixed_arr);\n"
        "  int s2 = (int)sizeof(int);\n"
        "  int s3 = (int)sizeof + 1;\n"
        "  for (x = 0; x < 2; x++) ) ;\n"
        "  if (x == 9) break;\n"
        "  switch (x) { default: { int sv[n]; continue; } }\n"
        "  while (x > 0) { int wv[n]; if (x == 1) break + 1; break; }\n"
        "  return s0 + s1 + s2 + s3 + a[0] + b_vla[0] + (p_vla[0] != 0);\n"
        "}\n";
    char m_buf[3072];
    CDD_SNPRINTF(m_buf, sizeof(m_buf), "%s%s%s", m1, m2, m3);

    /* Test across Modern MSVC (HYBRID), ISO C89, and C99/default profiles */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_HYBRID;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(m_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(m_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "[[noreturn]] [[fallthrough]] [[__abc_d]] void "
                                "f_nr(int a[restrict 4]);\n"
                                "restrict int *gp;\n"
                                "_Thread_local int gtl;\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Void VLA return OOM sweep (hits L804-811!) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    {
      int saw_rep_err = 0;
      int saw_mal_err = 0;
      for (fi = 1; fi <= 8; fi++) {
        cdd_c_error_t rc_v;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "void f_vr(int n) { int a[n]; return; }"),
                                &tree));
        g_gnu_replace_fail = fi;
        rc_v = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_v == CDD_C_ERROR_MEMORY)
          saw_rep_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_v);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "void f_vr(int n) { int a[n]; return; }"),
                                &tree));
        g_gnu_malloc_fail = fi;
        rc_v = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_malloc_fail = 0;
        if (rc_v == CDD_C_ERROR_MEMORY)
          saw_mal_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_v);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_rep_err);
      ASSERT_EQ(1, saw_mal_err);
    }
  }

  /* 3. Complex & Atomic exhaustive operator / boundary / OOM cases */
  {
    const char *ca1a =
        "#include <complex.h>\n"
        "void f_ca(float _Complex f1, float _Complex f2, float _Complex f3,\n"
        "          double _Complex z1, double _Complex z2, double _Complex "
        "z3,\n"
        "          long double _Complex lz, long int_not_long_dbl _Complex "
        "oz,\n"
        "          int cond) {\n"
        "  float _Complex fw = 1.0Fi + 2.0fJ + 3.0I + 4.0j;\n";
    const char *ca1b =
        "  double r = creal(z1) + cimag(z1) + crealf(f1) + cimagf(f1);\n"
        "  fw = conjf(f1); z1 = conj(z2);\n"
        "  fw = 1.0f + 1.0f / f3; z1 = 1.0 + 1.0 / z3;\n"
        "  z1 = 1.0 + 1.0 * z3; cond = (1.0 == 1.0 + z3) + (1.0 == 1.0 - z3);\n"
        "  fw = (f1 + f2) + (f2 - f3);\n"
        "  z1 = z1 + (z2 / z3) - (z1 * z2);\n";
    const char *ca2a =
        "  int ia = 1, ib = 2;\n"
        "  int awm_cmake = 0, awm_cadd = 0, awm_csub = 0, awm_cmul = 0, "
        "awm_cdiv = 0;\n"
        "  z1 = cond ? z1 + z2 : z2 + z3;\n"
        "  cond = (z1 + z2 ? 1 : 0);\n"
        "  { int b0 = 0; } z1 + z2;\n"
        "  z1 = z1 + z2, z2 + z3;\n"
        "  cond = (ia == ib + z2); cond = (ia != ib + z2);\n"
        "  cond = (z1 + ia == ib); cond = (z1 + ia != ib);\n";
    const char *ca2b =
        "  int awm_cmakeX = 0, awm_caddX = 0;\n"
        "  cond = (0 | z1 + z2 | 0) + (1 & z1 + z2 & 1) + (1 % z1 + z2 % 1);\n"
        "  z1 = @ 1 + z1; z1 = z1 + z2 @;\n"
        "  z1 = ia - ib * z2; z1 = z1 + ia - ib;\n"
        "  { z1 + z2 } z1 + ;\n"
        "  z1 = awm_cmake + z1; z1 = z1 + awm_cmake; z1 = awm_cadd + z1;\n"
        "  z1 = awm_cmakeX + z1; z1 = z1 + awm_cmakeX;\n"
        "  z1 = awm_caddX + z1; z1 = z1 + awm_caddX;\n"
        "  fw = f1 + (f2 + f3); fw = f1 + 1.0fJ;\n"
        "  z1 = z1 + awm_csub; z1 = z1 + awm_cmul; z1 = z1 + awm_cdiv;\n"
        "  z1 = 0X1i + 01i + 1i; z1 = z1 + 1.0; z1 = f1 + z2;\n";
    const char *ca3a = "  _Atomic int ax = 1, ay = 2;\n"
                       "  _Atomic(int) *ap = 0;\n"
                       "  struct { int ax; } sa;\n"
                       "  int arr[4]; int nx = 0;\n"
                       "  { *ax; }\n"
                       "  sa.ax = 1; ++nx; -nx; + + ax; ax + +; ax + = 1;\n"
                       "  --ax; ax--;\n"
                       "  ax -= 1; ax |= 2; ax &= 3; ax ^= 4; ax *= 2;\n";
    const char *ca3b =
        "  ax += arr[0]; ax = arr[0];\n"
        "  (ax += 1, ax = 2, nx = 0);\n"
        "  arr[(ax = 1)] = arr[(ax += 1)];\n"
        "  { ax = 1 } { ax += 1 }\n"
        "  if (cond) return (z1 == z2);\n"
        "  return 0;\n"
        "}\n"
        "_Complex double f_creal_ret(double _Complex z1) { return z1 + z1; }\n"
        "void f_atom_param(_Atomic int ap_v) { int y = ap_v; }\n";
    char ca_buf[3584];
    CDD_SNPRINTF(ca_buf, sizeof(ca_buf), "%s%s%s%s%s%s", ca1a, ca1b, ca2a, ca2b,
                 ca3a, ca3b);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ca_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* config == NULL on <complex.h> without complex vars (hits L1071 & L1213!)
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#include <complex.h>\nint x;"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* With --with-auto-win-msvc on <complex.h> */
    cfg.with_auto_win_msvc = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#include <complex.h>\nint x;"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    cfg.with_auto_win_msvc = 0;

    /* Wiped leading token `[[maybe_unused]] + z1;` and `[[maybe_unused]] z1 +
       z2;` at token 0 (hits L1248, L1251-1252, L1303-1304!) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "[[maybe_unused]] + 1; double _Complex z1, z2; void f(void){ "
                "[[maybe_unused]] z1 + z2; }"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "[[maybe_unused]] + z1; double _Complex z1;"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on creal(z1) and atomic rvalue load cdd_pool_string_safe (L1717) */
    {
      int saw_rep_err = 0;
      int saw_alloc_err = 0;
      for (fi = 1; fi <= 32; fi++) {
        cdd_c_error_t rc_c;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "double _Complex z1; double f(void){ return creal(z1); }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_c == CDD_C_ERROR_MEMORY)
          saw_rep_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "_Atomic int ax; int f(void){ return ax; }"),
                          &tree));
        g_cdd_alloc_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        if (rc_c == CDD_C_ERROR_MEMORY)
          saw_alloc_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "_Atomic int ax; int f(void){ return ax; }"),
                          &tree));
        g_gnu_replace_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_c != CDD_C_ERROR_MEMORY)
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_rep_err);
      ASSERT_EQ(1, saw_alloc_err);
    }

    /* () {} at token 0 hits back == 0 in c_lower_vlas */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("() { int x; }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Large overflow/cap & EOF boundary snippets (>128 digit sep, >32 VLAs,
        >32 loops, >64 complex/atomic vars, >=95-char names, EOF fragments) */
  {
    char big_m[12288];
    size_t p = 0;
    int k;
    char id125[130];
    char sep140[160];
    memset(id125, 'V', 125);
    id125[125] = '\0';
    sep140[0] = '1';
    sep140[1] = '\'';
    memset(sep140 + 2, '9', 140);
    sep140[142] = '\0';

    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                              "z1 + z2;\n"
                              "short _Complex z1, z2;\n"
                              "_Atomic int %s;\n"
                              "() { int v_anon[n]; return 1; }\n"
                              "int ) { int v_bad[n]; }\n"
                              "int g_sep = %s;\n"
                              "int f_lng_b(int %s, int a[%s]);\n"
                              "void %s(int n) { int a[n]; }\n"
                              "void f_many(int n) {\n"
                              "  for (({ int q = 1; }); 0; ) {}\n"
                              "  int %s[n];\n"
                              "  int init_vla[n] = { 0 };\n",
                              id125, sep140, id125, id125, id125, id125);
    /* >256-byte spaced multi-dim VLA expression */
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  int vbig[");
    for (k = 0; k < 45; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "n + ");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "1][");
    for (k = 0; k < 45; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "n + ");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "1];\n");
    for (k = 0; k < 34; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  int v%d[n];\n",
                                k);
    }
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  ");
    for (k = 0; k < 34; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "for(;0;){");
    for (k = 0; k < 34; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "}");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "\n");
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                                "  double _Complex cz%d;\n", k);
    }
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                              "  double _Complex %s, cz_fn(int);\n", id125);
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                                "  _Atomic int av%d, avb%d;\n", k, k);
    }
    p += (size_t)CDD_SNPRINTF(
        big_m + p, sizeof(big_m) - p,
        "  _Atomic int , %s, ;\n"
        "  _Atomic int { int b; };\n"
        "  int sz_other = (int)sizeof(n) + (int)sizeof(n + 1);\n"
        "  cz0 = cz1 + cz2 + cz3 + cz4 + cz5 + cz6 + cz7 + cz8 + cz9 + cz10 + "
        "cz11 + cz12 + cz13 + cz14 + cz15 + cz16 + cz17 + cz18;\n"
        "}\n",
        id125);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_m), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Valid-parse + base_tokens->size truncation by 1 token to exercise EVERY
       unclosed / EOF loop exit cleanly! */
    {
      static const char *const trunc_frags[] = {
          "[ [x]]",
          "[[nodiscard]]",
          "[[gnu::a]]",
          "int f(int a[static 4]);",
          "int f(int a[]);",
          "int f(int a[static 4][3]);",
          "int f(int a[static 4] + 1);",
          "void f(int n){ int a[n]; sizeof a; }",
          "void f(int n){ int a[n]; sizeof(a); }",
          "void f(int n){ int a[n]; return 1; }",
          "void f(int n){ while(1){ int a[n]; break; } }",
          "void f(int n){ int a[n][]; }",
          "void f(int n){ int a[n]; }",
          "{ [0]; }",
          "double _Complex g_top;",
          "signed _Complex g_sc;",
          "char double _Complex g_cdc;",
          "+ _Complex g_pc;",
          "_Complex g_bare_c;",
          "int g_cr0 = creal(1); double _Complex gz; int g_cr1 = creal;",
          "double _Complex gz; int g_cr2 = creal(gz);",
          "_Atomic(int) gx;",
          "_Atomic int gx;",
          "_Atomic int ax; void f(void){ ++ax; }",
          "_Atomic int ax; void f(void){ ax++; }",
          "_Atomic int ax; void f(void){ ax += 1; }",
          "_Atomic int ax; void f(void){ ax = 1; }",
          "_Atomic int ax; void f(struct S *sp){ sp->ax; &ax; int *ax; }",
          "double _Complex z1, z2; int g = z1 + z2;"};
      size_t qi;
      size_t cut;
      for (qi = 0; qi < sizeof(trunc_frags) / sizeof(trunc_frags[0]); qi++) {
        for (cut = 0; cut <= 4; cut++) {
          size_t orig_sz;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trunc_frags[qi]), &tree));
          orig_sz = tree->base_tokens->size;
          if (cut > 0 && tree->base_tokens->size > cut) {
            tree->base_tokens->size -= cut;
          }
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          tree->base_tokens->size = orig_sz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }

    /* Mutate ']' inside param lists & ')' inside _Atomic(int) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "int f1(int a[4]); int f2(int b[static 4][3]); "
                                "int f3(int c[, int d); _Atomic(int) gx;"),
                            &tree));
    {
      size_t ti;
      int rb_seen = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACKET) {
          rb_seen++;
          if (rb_seen == 1 || rb_seen == 3) {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
          }
        } else if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN &&
                   ti > 0 &&
                   tree->base_tokens->tokens[ti - 1].kind ==
                       CDD_TOKEN_KEYWORD_INT) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Stray '}' at cur_depth == 0 / brace_d == 0 and '{' at token 0 +
     * fsym->type_str == NULL */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "_Atomic int ax; + void f_nt(int n){ int "
                                "a[n]; }"),
                            &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_PLUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* int a[n]; at token 0..4 with '{' mutated to ';' after cur_depth = 1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("{ int a[n]; }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Exhaustively exercises remaining branches and OOM error paths in
 * `c_lowering_legacy.c`.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_legacy_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  size_t si;
  int fi;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.msvc_ver = 1310;

  /* 1. tree->base_tokens == NULL and size == 0 guards */
  {
    cdd_token_list_t *saved_bt = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
    saved_bt = tree->base_tokens;
    tree->base_tokens = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens = saved_bt;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(""), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. msvc_ver matrix (0, 1310, 1600, 1920) + Watcom + ISO C89 */
  {
    const int vers[] = {0, 1310, 1600, 1920};
    for (si = 0; si < sizeof(vers) / sizeof(vers[0]); si++) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = vers[si];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "inline void fv(void) { const char *s = \"%zu %lld\"; "
                        "unsigned long long u = 1ULL + 2LL + 100; }"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    cfg.msvc_ver = 1310;
  }

  /* 3. Deep 66-brace nesting + stray '}' + top-level '{' / '()' */
  {
    char deep[512];
    size_t p = 0;
    int k;
    p += (size_t)CDD_SNPRINTF(deep, sizeof(deep), "void fd(void) ");
    for (k = 0; k < 66; k++)
      deep[p++] = '{';
    p += (size_t)CDD_SNPRINTF(deep + p, sizeof(deep) - p,
                              " for (int i = 0; i < 1; i++) {} ");
    for (k = 0; k < 66; k++)
      deep[p++] = '}';
    deep[p] = '\0';
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(deep), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Stray '}' at brace_d == 0 via token mutation + () { __func__ } + ) { */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "+ (void) { const char *f = __func__; } int (*fp(void))(int) { "
                "return 0; }"),
            &tree));
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_RBRACE;
    tree->base_tokens->tokens[2].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("+ { int x; }"), &tree));
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_RPAREN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `int a ) { int x; }` so i >= 2 and back reaches 0 without '(' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int a(void) { int x; }"),
                            &tree));
    tree->base_tokens->tokens[2].kind = CDD_TOKEN_IDENTIFIER;
    tree->base_tokens->tokens[3].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `+ () {}` with rp == i + 1 in c_lower_compound_literals */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(int x) {}"), &tree));
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_PLUS;
    tree->base_tokens->tokens[3].kind = CDD_TOKEN_RPAREN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Compound literals & const_init_expr exhaustive edges */
  {
    char id125[130];
    char cl_buf[2048];
    const char *cl_snips[] = {
        "(int){1};",
        "int g0; int *gp = &(int){1}; void f0(void){} int g1 = (int){2};",
        "void f_sz(void) { int s = sizeof(int){1}; sizeox(1); } int fr(void) "
        "{ return(1); }",
        "void f00(void){}",
        "{ int x = 1; }",
        "int x; { int y = 1; }",
        "void f_cl(void) { (int){1}; int s0 = 0; (int){2}; { int s1 = 0; } "
        "(int){3}; if ((1)) (int){4}; }",
        "void f_arr_cl(void) { int *p = (int[]){{1}, (2)}; int *q = "
        "(int[ ]){}; int *r = (int[2]){ , 1 }; int *z = (int[2]){}; }"};
    memset(id125, 'Z', 125);
    id125[125] = '\0';
    for (si = 0; si < sizeof(cl_snips) / sizeof(cl_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(cl_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Post-parse token mutations for unclosed '(' / '()' / '(int){1' / 'x {' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int)x;"), &tree));
    tree->base_tokens->tokens[2].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int){1};"), &tree));
    tree->base_tokens->tokens[5].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int){}"), &tree));
    tree->base_tokens->size = 4;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens->size = 5;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(void){int a;}"), &tree));
    /* x { int a; }: make tokens[0]=IDENT "x", tokens[1]=LBRACE '{' */
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_IDENTIFIER;
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_LBRACE;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    CDD_SNPRINTF(cl_buf, sizeof(cl_buf),
                 "typedef int my_td_t;\n"
                 "enum MyE { E_C = 3 };\n"
                 "int g_ord_var = 7;\n"
                 "int %s = 1;\n"
                 "void f_ce(int sizeox) {\n"
                 "  int a1[2] = { sizeof((int)), sizeof 1 };\n"
                 "  int a2[2] = { E_C, (my_td_t)2 };\n"
                 "  int a3[2] = { g_ord_var, sizeox };\n"
                 "  int a4[2] = { sizeox, 1 };\n"
                 "  int a5[2] = { %s, 1 };\n"
                 "}\n",
                 id125, id125);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cl_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5. Designated initializers (file/static/local array, struct, union, 65
        fields, long path, bitfields, malformed syntax, and OOM) */
  {
    char big_st[4096];
    char id98[104];
    char fpath_chain[256];
    size_t p = 0;
    int k;
    const char *di_snips[] = {
        "struct Pt { int x; int y; }; const struct Pt cp = { .y = 2 }; "
        "static struct Pt sp = { .x = 1 };",
        "struct UnknownT ut = { .x = 1 }; struct EmptyS {}; struct EmptyS es "
        "= { .x = 1 }; void fu(void) { struct UnknownL ul = { .x = 1 }; }",
        "int dot_num = { .123 };",
        "int multi_d = { .x = 1 }, other_v;",
        "struct Pt { int x; int y; }; void f(int v) { struct Pt p = { 1, 2 }; "
        "struct Pt (p2) = { .x = v }; {} int a[2] = { [0] = 1 }; }",
        "void f(void) { [[maybe_unused]] int a[2] = { [0] = 1 }; }",
        "void f(int v) { static int sa[4] = { [2] = 5, [1] = 3, 4 }; int "
        "la[2] = { v, 1 }; }",
        "int ga[4] = { , [0] = 1 }; int gb[4] = { [0] }; int gc[4] = { [0 1] "
        "= 2 }; int gd[4] = { [0] + 2 };",
        "int ge[200] = { [127] = 1, 2 }; int gf[200] = { [130] = 1 }; int "
        "gg[200] = { [0] = 1, [130] = 2 }; int gh[4] = { [ ] = 1 };",
        "void f(int v) { int b1[3] = { , [0] = {1}, [1] = b1[0] }; int b3[2] "
        "= { [0] + 1 }; int b4[2] = { [[maybe_unused]] , [0] = 1 }; int b5[2] "
        "= { [0] }; }",
        "struct Pt { int x; int y; }; union U { int a; float b; }; union U gu "
        "= { .a = 1 }; void f(void) { static struct Pt s = { .y = 1 }; struct "
        "Pt c = { .y = 2 }; union U lu = { .a = 3 }; }",
        "int g_not_td = 0; struct Bf { int : 4; int x; }; void f(int v) { "
        "struct Bf b = { v, 2, 3 }; struct Bf b2 = { [[maybe_unused]] , .x = v "
        "}; struct Bf b3 = { .bad + v }; g_not_td nv = { .x = v }; }",
        "struct S1 { int a; }; struct S2 { int a[2]; int b; }; int g_arr[2]; "
        "struct S1 gs1 = { .zzz = 1 }; struct S2 gs2 = { , .a = {1}, .b = "
        "g_arr[0], 99 }; struct S2 gs3 = { ., . + 1 = 2, .a + 1 };",
        "struct S2g { int a[2]; int b; }; void f(int v, int *arr) { struct "
        "S2g s = { , .a = {1}, .b = arr[0] + (v), .bad }; }"};

    for (si = 0; si < sizeof(di_snips) / sizeof(di_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(di_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Post-parse mutations for unclosed init / dot_eof / !found_id / unclosed [
     */
    {
      size_t ti;
      for (ti = 4; ti <= 9; ti++) {
        size_t orig_n;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str("int u = { .x = 1 };"),
                                &tree));
        orig_n = tree->base_tokens->size;
        tree->base_tokens->size = ti;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        tree->base_tokens->size = orig_n;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("int u = { .x = 1 };"), &tree));
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_KEYWORD_INT;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(int v) { int b2[2] = { [0] = v }; }"),
                            &tree));
    /* Mutate `]` inside `[0] = v` so `rbk` hits `ee` */
    {
      size_t ti;
      int rbc = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACKET) {
          rbc++;
          if (rbc == 2)
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_NUMBER;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(id98, 'm', 98);
    id98[98] = '\0';
    fpath_chain[0] = '\0';
    {
      size_t fp_pos = 0;
      for (k = 0; k < 12; k++) {
        fp_pos += (size_t)CDD_SNPRINTF(
            fpath_chain + fp_pos, sizeof(fpath_chain) - fp_pos, ".abcdefghij");
      }
      fp_pos += (size_t)CDD_SNPRINTF(
          fpath_chain + fp_pos, sizeof(fpath_chain) - fp_pos, ".a.b.c.d.e");
    }

    /* >64 struct fields + >=95-char var name + >128-char multi-segment .path */
    p += (size_t)CDD_SNPRINTF(big_st, sizeof(big_st), "struct Big66 {");
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_st + p, sizeof(big_st) - p, " int f%d;", k);
    }
    p += (size_t)CDD_SNPRINTF(
        big_st + p, sizeof(big_st) - p,
        " }; struct Big66 gb66 = { .f0 = 1 };\n"
        "void f_long(int v) { int %s[2] = { [0] = 1 }; struct Big66 lv = { "
        "%s = v }; }\n",
        id98, fpath_chain);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_st), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on file-scope array designator (L628), positional struct (L881),
       and local non-const struct designator (L807) */
    {
      int saw1 = 0, saw2 = 0, saw3 = 0;
      for (fi = 1; fi <= 16; fi++) {
        cdd_c_error_t rc_o;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                   "int ga[3] = { [1] = 2 };"),
                                               &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw1 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "struct Pt { int x; int y; }; struct Pt gp = { .y = "
                          "2 };"),
                      &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw2 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "struct Pt { int x; }; void f(int v) { struct Pt p = { .x "
                    "= v }; }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw3 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw1);
      ASSERT_EQ(1, saw2);
      ASSERT_EQ(1, saw3);
    }
  }

  /* 6. Mixed declarations & for-init hoister exhaustive edges + OOM */
  {
    char loops35[4096];
    char id60[65];
    size_t p = 0;
    int k;
    const char *md_snips[] = {
        "void f(void) { for; int x = 1; int y = 2; }",
        "void f(void) { for (int = 0; ; ) {} for (int , j = 0; ; ) {} }",
        "void f(void) { for (int i, a[2] = {0}, ****************p = 0, (q) = "
        "0, * = 0, k = ; ; ) {} }",
        "void f(void) { for (int * = 0; ; ) {} }",
        "struct S { int i; }; void f(struct S s, struct S *sp) { int j = 0; "
        "for (int i = 0; i < 1; i++) {} for (int i = 0; i < 1; i++) { s.i = "
        "sp->i + i + j; } }",
        "int ga[][2] = { {1, 2}, {3, 4} }; union { int a; } gu; union U { int "
        "a; }; enum E { E0 }; MAC55 fn1 { int a; } MAC4 fn2 { int b; }",
        "void f(void) { int a = { 1 }; if (1) { int c = 0; } __declspec(align("
        "(16))) int dx = 2; }",
        "typedef int mt; void f(void) { int x = 0; mt = 1; mt(1); mt; mt + 1; "
        "mt - 1; mt.f; mt->f; mt: ; }",
        "typedef int mytype10_t; enum E { E0 }; struct St { int x; }; void "
        "f(void) { int a = 1; a++; enum E e = E0; struct St; int [2]; "
        "unsigned int; unsigned int = 1; unsigned int , z = 2; unsigned int "
        "[2]; const int (y) = 3; const mytype10_t (x) = 2; int (*fp)(int) = 0; "
        "int * = 1; int k = ; int w = 1, [[maybe_unused]]; int m = "
        "[[maybe_unused]] 3; }",
        "struct P { int x; }; void f(void) { int a = 1; a++; struct P p1 = "
        "{0}, p2 = {0}; }"};

    for (si = 0; si < sizeof(md_snips) / sizeof(md_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(md_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Fresh CST parse per truncation point for colliding `for` & `__declspec`
     */
    {
      const char *trunc_src[] = {
          "void f(void) { for (int i = 0; i < 1; i++) {} for (int i = 0; i < "
          "1; i++) { i++; } }",
          "void f(void) { for (int i = 0; i < 1; i++) {} for (int i = 0; i < "
          "1; i++) i++; }",
          "void f(void) { int a = 1; a++; __declspec(align((16))) int dx = 2; "
          "}"};
      for (si = 0; si < 3; si++) {
        size_t ti, max_n = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(trunc_src[si]), &tree));
        max_n = tree->base_tokens->size;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        for (ti = 5; ti < max_n; ti++) {
          size_t orig_n;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trunc_src[si]), &tree));
          orig_n = tree->base_tokens->size;
          tree->base_tokens->size = ti;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          tree->base_tokens->size = orig_n;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Unclosed __declspec((16) before `;` in mid-block decl */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void f(void) { int a = 1; a++; __declspec(align(16)) int dx "
                  "= 2; }"),
              &tree));
      {
        size_t ti;
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN && ti > 5)
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(void) { for (int i = 0; ; ) {} }"),
                            &tree));
    /* Mutate `;` inside `for` to identifier so `semi >= rp_for` */
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON)
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str("void f(void) { for ( ; ; ) {} }"), &tree));
    tree->base_tokens->tokens[5].kind = CDD_TOKEN_SEMICOLON;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Raw _Alignas token without '(' leaves ft == "_Alignas" in mixed_decls */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(void) { int a = 1; _Alignas x; }"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* >34 distinct for-loop vars in one block + >=56-char loop var */
    memset(id60, 'v', 60);
    id60[60] = '\0';
    p += (size_t)CDD_SNPRINTF(loops35, sizeof(loops35),
                              "void fl(void) { for (int %s = 0; ; ) break; ",
                              id60);
    for (k = 0; k < 35; k++) {
      p += (size_t)CDD_SNPRINTF(loops35 + p, sizeof(loops35) - p,
                                "for (int v%d = 0; v%d < 1; v%d++) {} ", k, k,
                                k);
    }
    p += (size_t)CDD_SNPRINTF(loops35 + p, sizeof(loops35) - p, "}");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(loops35), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on hoisted mid-block static declaration (L1301-1302) */
    {
      int saw_st = 0;
      for (fi = 1; fi <= 10; fi++) {
        cdd_c_error_t rc_s;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "void f(void) { int a = 1; a++; static int sx = 2; }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_s = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_s == CDD_C_ERROR_MEMORY)
          saw_st = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_s);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_st);
    }
  }

  /* 7. Line comments, printf format strings, and legacy dialect EOF edges */
  {
    const char *ld_snips[] = {
        "//",
        "//only_cr\r",
        "//cr\r\nint x;",
        "// a*b */ *\nint x;",
        "void f(void) { const char *a = \"\"; const char *b = \"abcd\"; "
        "const char *c = \"%-+ #0*.9zu %! %: %zx %zX %zo %zi %tz %llx %llX "
        "%llo %lli %llz %ly %jd %ji %ju %jx %jX %jz %%\"; }",
        "_Alignas x; int p1; _Alignof x; int p2; _Static_assert x; int p3;",
        "_Static_assert(1);"};
    for (si = 0; si < sizeof(ld_snips) / sizeof(ld_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(ld_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Truncated string literals ending at '\\', '%', and '%-' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "const char *s1 = \"a%\\\\\"; const char *s2 = \"ab%z\"; "
                      "const char *s3 = \"ab%-z\";"),
                  &tree));
    {
      size_t ti;
      int sc = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_STRING) {
          sc++;
          if (sc == 1)
            tree->base_tokens->tokens[ti].length = 4; /* `"ab\` */
          else if (sc == 2)
            tree->base_tokens->tokens[ti].length = 4; /* `"ab%` */
          else if (sc == 3)
            tree->base_tokens->tokens[ti].length = 5; /* `"ab%-` */
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      const char *kw_trunc[] = {"_Alignas((16)) int x;",
                                "int a = (int)_Alignof((int));",
                                "_Static_assert((1), \"m\");"};
      for (si = 0; si < 3; si++) {
        size_t ti, orig_n;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(kw_trunc[si]), &tree));
        orig_n = tree->base_tokens->size;
        for (ti = 1; ti < orig_n; ti++) {
          tree->base_tokens->size = ti;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        }
        tree->base_tokens->size = orig_n;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Covers cross-pass CST synchronization, `cdd_cst_reparse_in_place`,
 * `__int128` scalar literal initializers, mid-block tag/aggregate hoisting,
 * and OOM/branch paths across `gnu_standardizer` and `c_lowering`.
 *
 * @return Greatest test result.
 */
TEST test_cross_pass_pipeline_and_int128_coverage(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  int fi;

  /* 1. Direct cdd_cst_reparse_in_place NULL + OOM + success */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cst_reparse_in_place(NULL));
  for (fi = 1; fi <= 25; fi++) {
    cdd_c_error_t rc_rp;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = 1;\n"), &tree));
    g_cdd_alloc_fail = fi;
    rc_rp = cdd_cst_reparse_in_place(tree);
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    if (rc_rp == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc_rp);
  }

  /* 2. Multi-pass pipeline synchronization + OOM across passes */
  {
    char pipe_src[1536];
    const char *p1 = "int g_vla_bound = 4;\n"
                     "int gv1 = 1, gv2 = 2;\n"
                     "static void cl_fn(int *p) { if (p) *p = 0; }\n"
                     "int pipe_fn(int n) {\n"
                     "  int outer_t = n + 1;\n"
                     "  int se = ({ outer_t * 3; });\n"
                     "  int sep = 1'000 + 0x1'00uLL;\n"
                     "  unsigned __int128 u_pos = 10, u_neg = -5, u_expr = se "
                     "+ 1;\n"
                     "  __int128 s_neg = -7, s_pos = 8;\n";
    const char *p2 =
        "  unsigned __int128 u_big = 0x1'0000'0000'0000'0000ULL;\n"
        "  unsigned __int128 u_sum = u_pos + -u_big;\n"
        "  int tc = __builtin_types_compatible_p(gv1, gv2);\n"
        "  int vla[g_vla_bound];\n"
        "  vla[0] = se + sep + tc + (int)u_sum.low + (int)s_neg.low + "
        "(int)s_pos.low + (int)u_neg.low + (int)u_expr.low;\n"
        "  struct MidS { int x; int y; };\n"
        "  union MidU { int a; };\n"
        "  enum MidE { ME_1 = 1 };\n";
    const char *p3 = "  typedef int mid_td_t;\n"
                     "  static int mid_stat = 3;\n"
                     "  struct MidS ms = { .y = 20, .x = 10 };\n"
                     "  struct MidS ms2 = (struct MidS){ 5, 6 };\n"
                     "  union MidU mu = (union MidU){ 9 };\n"
                     "  int arr[3] = { 1, 2, 3 };\n"
                     "  mid_td_t sc_cl = (int){ n + 2 };\n"
                     "  int emp_cl = (int){};\n"
                     "  double _Complex z = 1.0 + 2.0i;\n"
                     "  int __attribute__((cleanup(cl_fn))) g = 5;\n"
                     "  if (n > 99) {}\n"
                     "  return vla[0] + ms.x + ms2.y + mu.a + arr[0] + sc_cl + "
                     "emp_cl + mid_stat + ME_1 + (int)awm_creal(z) + g;\n"
                     "}\n";
    CDD_SNPRINTF(pipe_src, sizeof(pipe_src), "%s%s%s", p1, p2, p3);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.with_auto_win_msvc = 1;

    for (fi = 1; fi <= 160; fi++) {
      cdd_c_error_t rc_p;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(pipe_src), &tree));
      g_cdd_alloc_fail = fi;
      rc_p = cdd_transform_pipeline(
          tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (rc_p == CDD_C_SUCCESS)
        break;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(pipe_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_transform_pipeline(
                  tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT,
                  &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Edge branches in __int128 initializers, cleanup returns, and stmt_0 CL
   */
  {
    const char *edges[] = {
        "int x = 1;\n",
        "typedef unk_nm alias_t;\n"
        "int unk_nm = 1;\n"
        "int c_tc = __builtin_types_compatible_p(alias_t, alias_t);\n",
        "__int128 fn128(__int128 p);\n"
        "__int128 g_br = { 1, 0 };\n"
        "__int128 g_fl = 1.5;\n"
        "float g_10f = 10f;\n"
        "__int128 g_pexpr = 1 + 2;\n"
        "__int128 g_nsemi = -7;\n"
        "__int128 g_huge = 9999999999999999999999999999999999999;\n"
        "__int128 g_nhuge = -999999999999999999999999999;\n"
        "__int128 g_nexpr = -1 + 2;\n"
        "int hex_bad = 0x;\n"
        "unsigned __int128 f_chain(unsigned __int128 a, unsigned __int128 b, "
        "unsigned __int128 c) { return a + b - c; }\n",
        "int shadow_t = 0;\n"
        "int f_sh(void) { typedef int shadow_t; return "
        "__builtin_types_compatible_p(shadow_t, shadow_t); }\n",
        "__int128 g_eof = 10",
        "__int128 g_neof = -5",
        "__int128 g_meof = -",
        "__int128 g_aeof =",
        "void cl(int *p) {}\n"
        "void f_BraceRet(int n) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  int v[n];\n"
        "  { return; }\n"
        "  { int __attribute__((cleanup(cl))) y = 2; return; }\n"
        "  if (n) {} return;\n"
        "}\n",
        "void cl(int *p) {}\n"
        "void f_InnerOnly(int n) {\n"
        "  { int __attribute__((cleanup(cl))) y = 2; int v2[n]; return; }\n"
        "}\n"
        "void f_OuterVlaInnerRet(int n) {\n"
        "  int v1[n];\n"
        "  { return; }\n"
        "}\n"
        "void f_CondEndRet(int n) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  if (n) return;\n"
        "}\n"
        "void f_AfterRet(void) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  return; x = 2;\n"
        "}\n",
        "int f_stmt0_cl(int n) {\n"
        "  n++;\n"
        "  lbl7chr: { n++; }\n"
        "  struct S { int v; };\n"
        "  union U { int v; };\n"
        "  typedef struct { int q; } td_agg_t;\n"
        "  struct { int anon_q; };\n"
        "  struct S s_init = { 1 };\n"
        "  int m1 = 1, arr2[2] = { 3, 4 };\n"
        "  return s_init.v + m1 + arr2[0];\n"
        "}\n"
        "void f_tag_var(void) { int a = 1; a++; struct S { int v; } sv; sv.v = "
        "a; }\n"};
    const char *cl_direct =
        "int f_cld(int n) {\n"
        "  struct S { int v; };\n"
        "  union U { int v; };\n"
        "  n++;\n"
        "  lbl7chr: { n++; }\n"
        "  typedef struct { int q; } td_agg_t;\n"
        "  struct { int anon_q; };\n"
        "  struct MidT { int z; };\n"
        "  int m1 = 1, arr2[2] = { 3, 4 };\n"
        "  return m1 + arr2[0] + (int){} + (struct S){ n }.v + "
        "(union U){ n }.v;\n"
        "}\n";
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.fallback_vla_to_malloc = 1;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    for (ei = 0; ei < sizeof(edges) / sizeof(edges[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING,
                                       &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (fi = 1; fi <= 300; fi++) {
        cdd_c_error_t rc_e;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(edges[ei]), &tree));
        g_cdd_alloc_fail = fi;
        rc_e = cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING,
                                      &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (rc_e == CDD_C_SUCCESS)
          break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cl_direct), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    for (fi = 1; fi <= 200; fi++) {
      cdd_c_error_t rc_d;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(cl_direct), &tree));
      g_cdd_alloc_fail = fi;
      rc_d = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (rc_d == CDD_C_SUCCESS)
        break;
    }

    /* Truncated return without trailing `}` in gnu_standardizer_unroll */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void cl(int *p) {} void f_RetNoBrace(void) { int "
                          "__attribute__((cleanup(cl))) x = 1; return; }"),
                      &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Direct C_LOWERING global-var VLA bound + NULL-config GNU unroll + "u" */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "int g_vb = 4; void fv(void) { int a[g_vb]; a[0] = 1; }\n"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void cl(int *p){} void fn(void){ int "
                          "__attribute__((cleanup(cl))) x = 1; return; }\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Synthetic suffix-only CDD_TOKEN_NUMBER "u" for cdd_cst_type_eval.c */
    {
      cdd_token_t su_tok;
      char tbuf[32];
      memset(&su_tok, 0, sizeof(su_tok));
      su_tok.kind = CDD_TOKEN_NUMBER;
      su_tok.start = (const uint8_t *)"u";
      su_tok.length = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_eval_tokens_type(NULL, NULL, &su_tok, 1,
                                         CDD_CST_TYPE_MODE_RVALUE, tbuf,
                                         sizeof(tbuf), NULL));
    }
  }

  PASS();
}

/**
 * @brief Regression and OOM test for multi-pass `_Atomic(T)` + `default: }` +
 * multi-dimensional VLA indexing + designated compound literals + non-returning
 * VLA scope exit.
 * @return Greatest test result.
 */
TEST test_c_lowering_multidim_vla_cl_desig_and_gnu_pipeline(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Multi-pass GNU + C89 pipeline: `_Atomic(int)`, `default: }`, `else {`,
        nested-bracket 2D VLA `m[a[0]][1]`, 1D slice `m[0]`, and designated
        compound literal with nested `{ ... }` and `( ... )` */
  {
    const char *s1 = "#include <stdio.h>\n"
                     "#include <stdckdint.h>\n"
                     "struct Inner { int k; };\n"
                     "struct Outer { struct Inner in; int v; int w; };\n"
                     "_Atomic(int) g_at = 0;\n";
    const char *s2 =
        "int pipeline_fn(int n, int *a) {\n"
        "  struct abcd { int z; };\n"
        "  int v1[n];\n"
        "  int m[n][2];\n"
        "  int *slice;\n"
        "  struct Outer o = (struct Outer){ 0, (1 + 2), .in = { 1 }, .v = (2 + "
        "3), .in.k };\n"
        "  v1[0] = o.v;\n"
        "  a[0] = v1[0];\n"
        "  m[a[0]][1] = v1[0];\n"
        "  slice = m[0];\n"
        "  switch (n) { case 1: g_at += 1; break; default: }\n"
        "  if (n > 2) { return m[0][1] + (slice != 0); } else { return g_at; "
        "}\n"
        "}\n";
    char full_s[1536];
    CDD_SNPRINTF(full_s, sizeof(full_s), "%s%s", s1, s2);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(full_s), &tree));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    ASSERT(strstr(out, "#include <stdio.h>") != NULL);
    ASSERT(strstr(out, "volatile int g_at = 0;") != NULL);
    ASSERT(strstr(out, "default: ;") != NULL);
    ASSERT(strstr(out, "m[(((a[0])) * (2) + (1))]") != NULL);
    ASSERT(strstr(out, "__cdd_ci_1.in.k = 1;") != NULL);
    ASSERT(strstr(out, "__cdd_ci_1.v = (2 + 3);") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Truncated multi-dim VLA subscript token-boundary guards */
  {
    size_t saved_sz;
    size_t trim;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (trim = 5; trim <= 12; trim++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void tf1(int n){int m[n][2];m[0+1][1]=1;}"),
                              &tree));
      saved_sz = tree->base_tokens->size;
      tree->base_tokens->size = saved_sz - trim;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tree->base_tokens->size = saved_sz;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 3. OOM sweeps for `default: }`, 2D VLA subscript rewrite, and non-returning
        VLA scope-exit `free(...)` */
  {
    int fail_at;
    int fk;
    const char *gnu_lbl_src = "void f(int x) { switch (x) { default: } }\n";
    const char *vla_oom_src =
        "void vf(int n) { int v[n]; int m[n][2]; m[0][1] = 5; v[0] = m[0][1]; "
        "}\n";
    const char *vla_min_src = "void vf_min(int n) { int v[n]; }\n";
    for (fk = 0; fk < 2; fk++) {
      for (fail_at = 1; fail_at <= 20; fail_at++) {
        cdd_c_error_t rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gnu_lbl_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_gnu(tree, NULL);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    for (fk = 0; fk < 2; fk++) {
      for (fail_at = 1; fail_at <= 60; fail_at++) {
        cdd_c_error_t rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(vla_oom_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(vla_min_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Covers >=31-char designated array index, >=127-char VLA function name,
 * and >=63-char C23 attribute identifier truncation bounds.
 * @return Greatest test result.
 */
TEST test_c_lowering_long_tokens_and_attr_caps(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char id132[136];
  char attr70[72];
  char src[1024];

  memset(id132, 'f', 132);
  id132[132] = '\0';
  memset(attr70, 'a', 70);
  attr70[70] = '\0';

  CDD_SNPRINTF(
      src, sizeof(src),
      "[[%s]] [[gnu::%s]] void %s(int n) {\n"
      "  int v[n];\n"
      "  static int arr[4] = { [00000000000000000000000000000000001] = 7 };\n"
      "  v[0] = arr[1];\n"
      "}\n",
      attr70, attr70, id132);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
  cfg.target_c89 = 1;
  cfg.vla_mode = CDD_VLA_MODE_MALLOC;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Covers nested parens/braces in file-scope compound-literal cast
 * stripping and block-scope `const` struct compound-literal hoisting.
 * @return Greatest test result.
 */
TEST test_c_lowering_const_block_cl_and_nested_file_cl(void) {
  static const char k_src[] =
      "struct Inner { int x; };\n"
      "struct Outer { struct Inner in; };\n"
      "static struct Outer g_o = (struct Outer /* ( */){ { 7 } };\n"
      "static struct Outer g_p = (typeof(g_o)){ { 9 } };\n"
      "int use_cl(int y) {\n"
      "  const struct Inner *p = &(const struct Inner){ y };\n"
      "  return p->x + g_o.in.x + g_p.in.x;\n"
      "}\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  ASSERT(strstr(out, "struct Inner __cdd_cl_") != NULL);
  free(out);
  PASS();
}

/**
 * @brief Covers remaining C99/C11 lowering branches across 2D/5D VLAs,
 * preprocessor-branched duplicate typedefs, `const` integer folding caps,
 * `/ 0.0` edge cases, mixed positional + designated struct initializers on
 * modern MSVC, and local struct/array designated-initializer edge cases.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_zero_patch_branch_completion(void) {
  /* 1. Modern MSVC mixed positional + designated struct initializer (Redis
        `dictType commandTableDictType`) + `_Atomic` under modern+target_c89/c99
   */
  {
    static const char *const k_rd_lines[] = {
        "typedef struct dictType {\n"
        "  void *hashFunction;\n"
        "  void *keyDup;\n"
        "  void *valDup;\n"
        "  int force_full_rehash;\n"
        "} dictType;\n",
        "static dictType purePos = { 0, 0, 0, 0 };\n"
        "static dictType pureDesig = { .hashFunction = 0, .force_full_rehash = "
        "1 };\n"
        "dictType commandTableDictType = {\n"
        "  (void *)0,\n"
        "  .force_full_rehash = 1\n"
        "};\n",
        "struct NestWrap { struct { int a; } s; int b; };\n"
        "struct NestWrap nw = { { 1 }, .b = 2 };\n"
        "_Atomic int g_at = 0;\n"
        "int read_at(void) { return atomic_load(&g_at) + "
        "purePos.force_full_rehash + pureDesig.force_full_rehash + nw.b; }\n"};
    char k_redis_dict[1024];
    size_t rli, rpos = 0;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;
    cdd_transform_config_t cfg;
    int m;

    for (rli = 0; rli < sizeof(k_rd_lines) / sizeof(k_rd_lines[0]); rli++) {
      size_t rll = strlen(k_rd_lines[rli]);
      memcpy(k_redis_dict + rpos, k_rd_lines[rli], rll);
      rpos += rll;
    }
    k_redis_dict[rpos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    ASSERT(strstr(out, "commandTableDictType = { (void *)0, 0, 0, 1 }") !=
           NULL);
    ASSERT(strstr(out, "pureDesig = { .hashFunction = 0") != NULL);
    free(out);

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 5000; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree);
        if (tree) {
          g_cdd_step_fail = fk;
          frc = cdd_transform_c_lowering(tree, &cfg);
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (frc == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif

    for (m = 0; m < 2; m++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      if (m == 0)
        cfg.target_c89 = 1;
      else
        cfg.target_c99 = 1;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

  /* 2. 2D/5D VLA modes (NULL config, both dims dynamic, legacy malloc, modern
        alloca), duplicate typedef branches, >128 typedefs, >64 const ints,
        34-deep `#ifdef`, `/ 0.0` edges */
  {
    char big_mod[16384];
    size_t p = 0;
    int idx;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;

    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "#endif\n"
        "struct BeforeTd { int a; } typedef int td_after_brace;\n"
        "#ifdef BR_A\n"
        "typedef int br_diff_t;\n"
        "#elif BR_B\n"
        "typedef long br_diff_t;\n"
        "#else\n"
        "typedef short br_diff_t;\n"
        "#endif\n"
        "typedef struct DupPtrS { int a; } *DupPtrT;\n"
        "typedef struct DupPtrS { int a; } *DupPtrT;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "typedef int ;\n"
        "typedef int *;\n"
        "typedef ) int ( bad_td_t;\n"
        "typedef int "
        "very_long_typedef_identifier_exceeding_ninety_five_characters_limit_"
        "012345678901234567890123456789;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "typedef int top_then_br_t;\n"
        "#ifdef BR_TOP\n"
        "typedef int top_then_br_t;\n"
        "#endif\n"
        "#ifdef BR_SAME\n"
        "typedef int same_br_t;\n"
        "typedef int same_br_t;\n"
        "#endif\n"
        "extern inline void ext_before_inl(void) {}\n"
        "struct BeforeTd * inline ptr_ret_inl(void) { return 0; }\n"
        "inline struct { int a; } g_inl_struct;\n"
        "inline int (*g_inl_fp)(void) = 0;\n"
        "void f_unterm_td(void) { typedef int }\n"
        "inline ) void bad_inl_p(void) {}\n"
        "inline int bad_inl_brace {}\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "static const imp_c = 1;\n"
        "static const int kCastSz = (int)(uint64_t)sizeof(int);\n"
        "static const int kSixNonKw = foobar;\n"
        "static const int kSixFnCall = size_t(1);\n"
        "static const int 123 = 4;\n"
        "static const int kEmptyRhs = ;\n"
        "static const int * = 0;\n"
        "static const int "
        "very_long_const_identifier_exceeding_ninety_five_characters_limit_"
        "012345678901234567890123456789 = 1;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "static const int kLongRhs = "
        "very_long_rhs_identifier_exceeding_ninety_six_characters_limit_"
        "01234567890123456789012345678901234;\n"
        "static int g_arr_cl[2] = (int[2]){ 1, 2 };\n"
        "struct ClS { int a; };\n"
        "static struct ClS g_cl_comma = (struct ClS){ 1 }, g_cl_two = { 2 "
        "};\n");
    for (idx = 0; idx < 35; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "#ifdef PP_D_%d\n", idx);
    }
    for (idx = 0; idx < 35; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p, "#endif\n");
    }
    for (idx = 0; idx < 132; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "typedef int td_cap_%d;\n", idx);
    }
    for (idx = 0; idx < 68; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "static const int k_cap_%d = %d;\n", idx, idx);
    }
    p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                              "void vla_and_fdiv(int n, int m) {\n"
                              "  int v5[n][2][2][2][2];\n"
                              "  char v2_const[n][16];\n"
                              "  char v2_cfirst[4][n];\n"
                              "  char v2_dyn[n][m];\n"
                              "  double d1 = 1 / 2;\n"
                              "  double d2 = 1.0 / 2.0;\n"
                              "  double d_neg_assign = -1.0 / 0.0;\n"
                              "  double d3 = 1.0 + -1.0 / 0.0;\n"
                              "  double d3b = 2.0 - 1.0 / 0.0;\n"
                              "  double d3c = n / 0.0 + 1.0 / m;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "  double d4 = "
        "123456789012345678901234567890123456789012345678901234567890123456.0 "
        "/ 0.0;\n"
        "  double d5 = 1.0 / 0.000000000000000000000000000000000;\n"
        "  { -1.0 / 0.0; }\n"
        "  v5[0][0][0][0][0] = (int)(v2_const[0][0] + v2_dyn[0][0] + d1 + d2 + "
        "d3 + d4 + kCastSz + g_arr_cl[0] + g_cl_comma.a + g_cl_two.a);\n"
        "}\n");

    /* NULL config (including `_Atomic` runtime shim without config) */
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "_Atomic int g_null_at = 1;\n"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Legacy + malloc + AWM */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Modern + alloca + AWM */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Truncated EOF snippets for modern & legacy scanners */
    {
      static const char *const k_trunc[] = {
          "/ 0.0",
          "1.0 /",
          "typedef int unterm_td",
          "const int unterm_ci = 1",
          "const int kB = 4; int arr[kB",
          "const int kB = 4; int arr[kB]",
          "int g_cl_u = (int * const",
          "struct S { int a; } g = (struct S",
          "struct S { int a; } g = (struct S){ 1",
          "inline int unclosed_inl_eof",
          "void f_abs_arr(int *[4]); int inline extern post_ext_inl(void);\n"
          "inline int proto_msvc_leg(void);\n"
          "union UConst { int a; };\n"
          "const float kCf = 1.0f;\n"
          "const double kCd = 2.0;\n"
          "const union UConst kCu = { 0 };\n"};
      size_t ti;
      cdd_transform_config_t leg_cfg, iso_cfg;
      memset(&leg_cfg, 0, sizeof(leg_cfg));
      leg_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      leg_cfg.target_c89 = 1;
      memset(&iso_cfg, 0, sizeof(iso_cfg));
      iso_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      iso_cfg.target_c89 = 1;
      for (ti = 0; ti < sizeof(k_trunc) / sizeof(k_trunc[0]); ti++) {
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &leg_cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &iso_cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
      }
      {
        size_t saved_cl, trim_cl;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "struct S { int a; }; struct S g = (struct S){ 1 };"),
                      &tree));
        saved_cl = tree->base_tokens->size;
        for (trim_cl = 1; trim_cl <= 6 && trim_cl < saved_cl; trim_cl++) {
          tree->base_tokens->size = saved_cl - trim_cl;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        }
        tree->base_tokens->size = saved_cl;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
    }
  }

  /* 3. Legacy C89 local array & struct designated-initializer edge cases */
  {
    static const char *const k_ld_lines[] = {
        "inline int proto_wat(void);\n"
        "struct SubU { union { int ua; struct { int x; } ub; } u; int tail; "
        "};\n"
        "struct TwoF { int a; int b; };\n"
        "void leg_edges(int dyn, int *idx_arr) {\n"
        "  int a_nested[6] = { [idx_arr[0]] = dyn, [4] = 1, [1] = 2, };\n"
        "  int a_mal[4] = { [0 + 1, [1] + 2, dyn };\n",
        "  struct TwoF tf_fixed[4] = { [2] = { 1, 2 }, { (dyn + 1), }, "
        "{ 1, 2, 3 }, };\n"
        "  struct TwoF *tf_non_arr = 0;\n"
        "  struct SubU su = {\n"
        "#ifndef USE_ALT_SU\n",
        "    { .ua = (dyn + 1), .ub = { 2 }, ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 2, .",
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p = 3, .bad_no_eq, 99, },\n"
        "#elif OTHER_SU\n"
        "    { .ua = 0 },\n"
        "#endif\n",
        "    .tail = dyn,\n"
        "    .orphan_dot,\n"
        "    ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 1,\n",
        "    { ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 2 },\n",
        "    { ."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p = 3 },\n"
        "  };\n"
        "  if (a_nested[0] || a_mal[0] || tf_fixed[0].a || tf_non_arr || "
        "su.tail) {}\n"
        "}\n"};
    char k_leg_desig[2048];
    size_t lli, lpos = 0;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;
    for (lli = 0; lli < sizeof(k_ld_lines) / sizeof(k_ld_lines[0]); lli++) {
      size_t lll = strlen(k_ld_lines[lli]);
      memcpy(k_leg_desig + lpos, k_ld_lines[lli], lll);
      lpos += lll;
    }
    k_leg_desig[lpos] = '\0';
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_leg_desig), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Additional legacy initializer & `#pragma` inside `{ ... }` branches */
    {
      static const char *const k_more_leg[] = {
          "struct InA { int v[2]; };\n"
          "struct OutA { struct InA in; int y; };\n"
          "struct TwoF make_tf(int x);\n"
          "struct SubU {\n"
          "  union { int ua; struct { int x; } ub; } u;\n"
          "  int tail;\n"
          "};\n"
          "struct TwoF { int a; int b; };\n",
          "void leg_more_fn(int dyn, int *arr0) {\n"
          "  struct TwoF p0 = { 1, 2 };\n"
          "  struct TwoF tf_var[] = { p0, make_tf(dyn), { 1 } + dyn, { , dyn } "
          "};\n"
          "  struct OutA oa[] = { { { { dyn, 1 } }, arr0[0] } };\n"
          "  int a_hi[] = { [3] = dyn, 7 };\n"
          "  int a_empty[] = { [0] = };\n"
          "  int a_mal_un[] = { [0 + 1 };\n"
          "  int (*p_arr)[2] = { [0] = dyn };\n"
          "  struct TwoF non_br = { [0] = dyn };\n",
          "  struct TwoF tf_expr = { dyn + 1, 2 };\n"
          "  struct SubU su_pos = { { dyn, 1 }, 2 };\n"
          "  struct SubU su_plus = { { .ua = dyn } + 0, 2 };\n"
          "  struct SubU su_gap = { { .ua = dyn, , .ub = { 1 } }, 2 };\n"
          "  struct TwoF tf_prag = {\n"
          "#pragma pack()\n"
          "    .a = dyn,\n"
          "#pragma pack()\n"
          "    .b = 1\n"
          "  };\n"
          "  (void)tf_var; (void)oa; (void)a_hi; (void)a_empty;\n"
          "  (void)p_arr; (void)non_br; (void)tf_expr; (void)su_pos;\n"
          "  (void)su_plus; (void)su_gap; (void)tf_prag;\n"
          "}\n"};
      char mleg[1536];
      size_t mi_l, mp = 0;
      for (mi_l = 0; mi_l < sizeof(k_more_leg) / sizeof(k_more_leg[0]);
           mi_l++) {
        size_t ml = strlen(k_more_leg[mi_l]);
        memcpy(mleg + mp, k_more_leg[mi_l], ml);
        mp += ml;
      }
      mleg[mp] = '\0';
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(mleg), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

      {
        static const char k_pp_edges[] = "extern \"C\" { int g_cpp_ext; }\n"
                                         "#else\n"
                                         "#endif\n"
                                         "#ifdef TOP_SPLIT\n"
                                         "void f_top_sp(int n) {\n"
                                         "#else\n"
                                         "void f_top_sp(int n) {\n"
                                         "#endif\n"
                                         "  int v[n];\n"
                                         "  v[0] = 1;\n"
                                         "}\n";
        static const char *const k_tok0_for[2] = {
            "{ for (int i = 0; i < 1; i++) {} }\n",
            ") { for (int i = 0; i < 1; i++) {} }\n"};
        size_t t0i;
        FILE *fh = fopen("c_low_ext_inl.h", "wb");
        const char *inc_d[1];
        cdd_transform_config_t icfg;
        ASSERT(fh != NULL);
        fputs("#ifndef C_LOW_EXT_INL_H\n#define C_LOW_EXT_INL_H\nint "
              "hdr_inl_fn(int a);\n#endif\n",
              fh);
        fclose(fh);
        inc_d[0] = ".";
        memset(&icfg, 0, sizeof(icfg));
        icfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        icfg.msvc_ver = 1310;
        icfg.include_dirs = inc_d;
        icfg.num_include_dirs = 1;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "#include \"c_low_ext_inl.h\"\n"
                              "inline int hdr_inl_fn(int a) { return a; }\n"),
                          &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &icfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        remove("c_low_ext_inl.h");

        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_pp_edges), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        for (t0i = 0; t0i < 2; t0i++) {
          tree = NULL;
          if (cdd_cst_parse(az_span_create_from_str(k_tok0_for[t0i]), &tree) ==
                  CDD_C_SUCCESS &&
              tree) {
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          }
        }
      }
    }
  }
  PASS();
}

/**
 * @brief Verifies minimal reproducers 1 (C11 anonymous struct/union members),
 * 2 (C11 `_Atomic` profile preservation, struct members, pointer-to-atomic,
 * lexical scoping, and `atomic_*_explicit` / CAS lowering), and 3 (C23
 * `nullptr` & `constexpr` identifier safety).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_1_2_3_anon_atomic_c23_safety(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Anonymous struct/union members: untouched on iso-c99, modern, legacy,
        watcom; rewritten to `__anon_N` on strict iso-c89 */
  {
    static const char k_anon_src[] =
        "struct Node {\n"
        "  int kind;\n"
        "  union {\n"
        "    double score;\n"
        "    struct { char *p; } str;\n"
        "    struct { int nested_v; };\n"
        "  };\n"
        "};\n"
        "typedef struct { union { int uid; double ud; }; } TdAnon;\n"
        "struct Other { double score; };\n"
        "double use_anon(struct Node *n, struct Node *arr, int j, struct Other "
        "*o) {\n"
        "  struct Node s = { 0 };\n"
        "  TdAnon ta = { 0 };\n"
        "  n->score = 1.0;\n"
        "  n->str.p = 0;\n"
        "  n->nested_v = 4;\n"
        "  arr[j].score = 2.0;\n"
        "  s.score = 3.0;\n"
        "  ta.uid = 7;\n"
        "  return n->score + arr[j].score + s.score + o->score + ta.uid;\n"
        "}\n";
    cdd_target_msvc_profile_t keep_profs[4];
    cdd_target_msvc_profile_t flat_profs[2];
    int pi;
    keep_profs[0] = CDD_TARGET_PROFILE_ISO_C99;
    keep_profs[1] = CDD_TARGET_PROFILE_ISO_C11;
    keep_profs[2] = CDD_TARGET_PROFILE_MSVC_MODERN;
    keep_profs[3] = CDD_TARGET_PROFILE_WATCOM;

    for (pi = 0; pi < 4; pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = keep_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_anon_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "_cdd_anon_") == NULL);
      ASSERT(strstr(out, "__cdd_anon_") == NULL);
      ASSERT(strstr(out, "n->score = 1.0;") != NULL);
      ASSERT(strstr(out, "n->str.p = 0;") != NULL);
      ASSERT(strstr(out, "arr[j].score = 2.0;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    flat_profs[0] = CDD_TARGET_PROFILE_ISO_C89;
    flat_profs[1] = CDD_TARGET_PROFILE_MSVC_LEGACY;
    for (pi = 0; pi < 2; pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = flat_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_anon_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#pragma warning") == NULL);
      ASSERT(strstr(out, "__cdd_anon_0;") != NULL ||
             strstr(out, "} __cdd_anon_") != NULL);
      ASSERT(strstr(out, ".score") != NULL);
      ASSERT(strstr(out, "arr[j].__cdd_anon_") != NULL);
      ASSERT(strstr(out, "n->__cdd_anon_") != NULL);
      ASSERT(strstr(out, "s.__cdd_anon_") != NULL);
      ASSERT(strstr(out, "ta.__cdd_anon_") != NULL);
      ASSERT(strstr(out, "o->score") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. C11 `_Atomic`: preserved on `iso-c99`; lowered cleanly on MSVC/Watcom */
  {
    static const char *const k_at_lines[] = {
        "#include <stdatomic.h>\n"
        "struct Q {\n"
        "  _Atomic(size_t) head;\n"
        "  _Atomic int is_fetching_slots;\n"
        "  _Atomic int PLACEHOLDER_COUNT;\n"
        "};\n"
        "static _Atomic(size_t) *used_memory_per_thr = 0;\n"
        "_Atomic int g_aval = 1;\n",
        "enum { PLACEHOLDER_COUNT = 5 };\n"
        "int test_atomics(struct Q *q, int idx) {\n"
        "  int is_fetching_slots = 0;\n"
        "  int exp = 1;\n"
        "  is_fetching_slots += 1;\n"
        "  used_memory_per_thr[idx] += 8;\n",
        "  atomic_store_explicit(&g_aval, 2, memory_order_release);\n"
        "  exp = (int)atomic_load_explicit(&g_aval, memory_order_acquire);\n"
        "  exp += (int)atomic_exchange_explicit(&g_aval, 3, "
        "memory_order_acq_rel);\n"
        "  exp += (int)atomic_fetch_add_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_sub_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n",
        "  exp += (int)atomic_fetch_or_explicit(&g_aval, 2, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_and_explicit(&g_aval, 3, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_xor_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n"
        "  if (atomic_compare_exchange_weak(&g_aval, &exp, 4)) exp++;\n"
        "  if (atomic_compare_exchange_strong(&g_aval, &exp, 5)) exp++;\n",
        "  if (atomic_compare_exchange_weak_explicit(&g_aval, &exp, 6, "
        "memory_order_seq_cst, memory_order_relaxed)) exp++;\n"
        "  if (atomic_compare_exchange_strong_explicit(&g_aval, &exp, 7, "
        "memory_order_seq_cst, memory_order_relaxed)) exp++;\n"
        "  return is_fetching_slots + PLACEHOLDER_COUNT + exp + "
        "(int)q->head;\n"
        "}\n"};
    char at_src[2048];
    size_t li, pos = 0;
    for (li = 0; li < sizeof(k_at_lines) / sizeof(k_at_lines[0]); li++) {
      size_t ll = strlen(k_at_lines[li]);
      memcpy(at_src + pos, k_at_lines[li], ll);
      pos += ll;
    }
    at_src[pos] = '\0';

    /* `iso-c99`: `_Atomic` and `<stdatomic.h>` untouched */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(at_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#include <stdatomic.h>") != NULL);
    ASSERT(strstr(out, "_Atomic(size_t) head;") != NULL);
    ASSERT(strstr(out, "atomic_fetch_add_explicit(&g_aval") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `watcom` & `modern`: lowered to `volatile` with proper scoping & CAS */
    for (li = 0; li < 2; li++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (li == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                     : CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(at_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#include <stdatomic.h>") == NULL);
      ASSERT(strstr(out, "volatile size_t head;") != NULL);
      ASSERT(strstr(out, "atomic_load(&(head))") == NULL);
      ASSERT(strstr(out, "static volatile size_t *used_memory_per_thr") !=
             NULL);
      ASSERT(strstr(out, "used_memory_per_thr[idx] += 8;") != NULL);
      ASSERT(strstr(out, "is_fetching_slots += 1;") != NULL);
      ASSERT(strstr(out, "enum { PLACEHOLDER_COUNT = 5 };") != NULL);
      ASSERT(strstr(out, "atomic_load(&(PLACEHOLDER_COUNT))") == NULL);
      ASSERT(strstr(out, "atomic_compare_exchange_") == NULL);
      ASSERT(strstr(out, "__awm_atom_cas_ret(") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 3. C23 `nullptr` & `constexpr` identifier safety */
  {
    static const char k_c23_id_src[] = "static char *const nullptr = 0;\n"
                                       "static int constexpr;\n"
                                       "void g_np(char *const *p);\n"
                                       "int f_c23_ids(void) {\n"
                                       "  constexpr = 0;\n"
                                       "  g_np(&nullptr);\n"
                                       "  return constexpr + (nullptr != 0);\n"
                                       "}\n";
    static const char k_c23_member_src[] =
        "struct HasC23Names { int nullptr; int constexpr; };\n"
        "int use_c23_members(struct HasC23Names *p) {\n"
        "  struct HasC23Names s = { 0, 0 };\n"
        "  p->nullptr = 1;\n"
        "  s.constexpr = 2;\n"
        "  return p->nullptr + s.constexpr;\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c23_id_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "static char *const nullptr = 0;") != NULL);
    ASSERT(strstr(out, "g_np(&nullptr);") != NULL);
    ASSERT(strstr(out, "static int constexpr;") != NULL);
    ASSERT(strstr(out, "constexpr = 0;") != NULL);
    ASSERT(strstr(out, "((void *)0)") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c23_member_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "int nullptr;") != NULL);
    ASSERT(strstr(out, "int constexpr;") != NULL);
    ASSERT(strstr(out, "p->nullptr = 1;") != NULL);
    ASSERT(strstr(out, "s.constexpr = 2;") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 4a (`STATIC inline` / `inline STATIC`
 * macro storage-class preservation), 4b (`unsigned char [__min_size(32)]`
 * unnamed multi-token array parameter decay), 5a (OpenWatcom `__has_include`),
 * 5b (MSVC invalid-UTF8 comment hygiene), and 5c (`#if`-in-macro-arg hoisting).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_4_5_inline_param_watcom_hygiene(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 4a & 4b: `STATIC inline`, `inline STATIC`, and `unsigned char [...]` */
  {
    static const char k_inl_arr_src[] =
        "#define STATIC static\n"
        "#define PRIVATE static\n"
        "#define LOCAL static\n"
        "#define __min_size(x) static (x)\n"
        "STATIC inline int patmatch(char *p) { return *p; }\n"
        "inline STATIC char *getpwd(void) { return 0; }\n"
        "PRIVATE inline int priv_fn(void) { return 1; }\n"
        "LOCAL inline int loc_fn(void) { return 2; }\n"
        "void SHA256_Final(unsigned char [__min_size(32)], void *);\n"
        "void SHA512_Final(const unsigned long int [static 8]);\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_inl_arr_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "static STATIC") == NULL);
    ASSERT(strstr(out, "STATIC static __inline") == NULL);
    ASSERT(strstr(out, "__inline STATIC static") == NULL);
    ASSERT(strstr(out, "static PRIVATE") == NULL);
    ASSERT(strstr(out, "static LOCAL") == NULL);
    ASSERT(strstr(out, "STATIC __inline int patmatch") != NULL);
    ASSERT(strstr(out, "__inline STATIC char *getpwd") != NULL);
    ASSERT(strstr(out, "unsigned *") == NULL);
    ASSERT(strstr(out, "unsigned char *") != NULL);
    ASSERT(strstr(out, "const unsigned long int *") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5a, 5b & 5c: Watcom `__has_include`, invalid UTF-8 comments, `#if` in
        macro call argument lists */
  {
    static const char *const k_hyg_lines[] = {
        "/* ISO-8859-1 Bj\xf6rn and valid UTF-8 \xc3\xb6 \xe2\x82\xac "
        "\xf0\x9f\x98\x80 and bad \x80 \xc0x \xe0\x80x \xf0\x80\x80x \xf8 */\n"
        "// line comment with \xf6 byte\n"
        "#define CALL_M(a, b) ((a) + (b)) /* macro comment \xf6 */\n"
        "#ifdef __has_include\n"
        "#if __has_include(<stdio.h>) && "
        "__has_include(\"cdd_build_c3_watcom_test_hdr.h\")\n"
        "int g_hi_ok = 1;\n"
        "#elif __has_include(<nonexistent_watcom_xyz_hdr.h>)\n"
        "int g_hi_ok = 2;\n"
        "#endif\n"
        "#endif\n",
        "#ifndef __has_include\n"
        "int g_no_hi = 1;\n"
        "#endif\n"
        "#if defined(__has_include) && !__has_include(\"missing_wat_hdr.h\")\n"
        "int g_def_hi = 1;\n"
        "#endif\n"
        "int mac_pp_fn(int a, int b, int c) {\n"
        "  int r1 = CALL_M(a,\n"
        "#if 0\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n",
        "  int r2 = CALL_M(a,\n"
        "#if 1\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n"
        "  int r3 = CALL_M(a,\n"
        "#ifdef USE_B_ARG\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n"
        "  return r1 + r2 + r3;\n"
        "}\n"};
    const char *inc_dirs[1];
    FILE *fh = fopen("cdd_build_c3_watcom_test_hdr.h", "wb");
    char hyg_src[1536];
    size_t hli, hpos = 0;
    ASSERT(fh != NULL);
    fputs("int wat_hdr_ok;\n", fh);
    fclose(fh);
    inc_dirs[0] = ".";
    for (hli = 0; hli < sizeof(k_hyg_lines) / sizeof(k_hyg_lines[0]); hli++) {
      size_t hll = strlen(k_hyg_lines[hli]);
      memcpy(hyg_src + hpos, k_hyg_lines[hli], hll);
      hpos += hll;
    }
    hyg_src[hpos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(hyg_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    remove("cdd_build_c3_watcom_test_hdr.h");

    ASSERT(strstr(out, "__has_include") == NULL);
    ASSERT(strstr(out, "#if 1 && 1") != NULL);
    ASSERT(strstr(out, "#elif 0") != NULL);
    ASSERT(strstr(out, "\\xf6") != NULL);
    ASSERT(memchr(out, 0xf6, strlen(out)) == NULL);
    /* Valid UTF-8 sequences preserved */
    ASSERT(strstr(out, "\xc3\xb6") != NULL);
    /* `#ifdef USE_B_ARG` hoisted outside `CALL_M(...)` */
    ASSERT(strstr(out, "#ifdef USE_B_ARG\nCALL_M(") != NULL ||
           strstr(out, "CALL_M(a, b)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 6a–6e (C++ keyword C identifiers,
 * `*const` pointer hoisting, mid-block `#define` dependency, multi-declarator &
 * mid-block unsized arrays, full-extent `for (int ci = ...)` renaming) and
 * 7a–7d (`sizeof`-macro non-VLA, `<alloca.h>` guard, `#if USE_VLA` conditional
 * VLA scoping, `case K:` & `"ab" || 0` constant folding).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_6_7_hoisting_for_vla_const_fold(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 6a, 6b, 6c, 6d, 6e */
  {
    static const char *const k_h_lines[] = {
        "void *xmalloc(int n);\n"
        "void g_use(int v);\n"
        "void h_use(int v);\n"
        "int hoist_repros(int n, int *p, char *str, char *bp, int cond, int c, "
        "int c2) {\n"
        "  int x = 1;\n"
        "  (void)x;\n"
        "  char *template = (char *)xmalloc(n);\n"
        "  char **new = (char **)xmalloc(n);\n"
        "  int class = 4;\n"
        "  int delete = 5;\n",
        "  int *const q = p;\n"
        "  const int *r = p;\n"
        "  if (!bp) return -1;\n"
        "#define ARBITRARY_LIMIT 101\n"
        "#define ADD_LIM(v) ((v) + ARBITRARY_LIMIT)\n"
        "  char buf[ARBITRARY_LIMIT];\n"
        "  char buf2[ADD_LIM(2)];\n"
        "#undef ARBITRARY_LIMIT\n",
        "  char *s = str, *formats[] = { \"a\", \"b\" };\n"
        "  unsigned long a[] = { 1, 2, 3 };\n"
        "  char *labels[] = { \"x\", \"y\", \"z\" };\n"
        "  for (int ci = c; ci <= c2; ci++) if (cond) g_use(ci); else "
        "h_use(ci);\n"
        "  for (int ci = 0; ci < c2; ci++) if (cond) { int k = c; h_use(k + "
        "ci); } else { g_use(ci); }\n"
        "  return (template != 0) + (new != 0) + class + delete + *q + *r + "
        "buf[0] + buf2[0] + (s != 0) + (formats[0] != 0) + (int)a[0] + "
        "(labels[2] != 0);\n"
        "}\n"};
    char h_src[2048];
    size_t li, pos = 0;
    const char *def_pos, *use_pos;
    for (li = 0; li < sizeof(k_h_lines) / sizeof(k_h_lines[0]); li++) {
      size_t ll = strlen(k_h_lines[li]);
      memcpy(h_src + pos, k_h_lines[li], ll);
      pos += ll;
    }
    h_src[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(h_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 6a: `template =` and `new =` preserved */
    ASSERT(strstr(out, "char *template;") != NULL ||
           strstr(out, "char * template;") != NULL);
    ASSERT(strstr(out, "template = (char *)xmalloc(n);") != NULL);
    ASSERT(strstr(out, "new = (char **)xmalloc(n);") != NULL);
    ASSERT(strstr(out, "class = 4;") != NULL);
    ASSERT(strstr(out, "delete = 5;") != NULL);
    /* 6b: `*const q` hoisted as `int *q;` + `q = p;`, `const int *r` kept */
    ASSERT(strstr(out, "int * const q;") == NULL);
    ASSERT(strstr(out, "int *const q;") == NULL);
    ASSERT(strstr(out, "int *q;") != NULL || strstr(out, "int * q;") != NULL);
    ASSERT(strstr(out, "q = p;") != NULL);
    ASSERT(strstr(out, "const int *r;") != NULL ||
           strstr(out, "const int * r;") != NULL);
    /* 6c: `ARBITRARY_LIMIT` NEVER appears before `#define ARBITRARY_LIMIT` */
    def_pos = strstr(out, "#define ARBITRARY_LIMIT");
    use_pos = strstr(out, "ARBITRARY_LIMIT");
    ASSERT(def_pos != NULL && use_pos > def_pos);
    ASSERT(strstr(out, "char buf[101];") != NULL);
    ASSERT(strstr(out, "char buf2[((2) + 101)];") != NULL);
    /* 6d: `formats[2]`, `a[3]`, `labels[3]` + clean element assignments */
    ASSERT(strstr(out, "*formats[2];") != NULL);
    ASSERT(strstr(out, "unsigned long a[3];") != NULL);
    ASSERT(strstr(out, "*labels[3];") != NULL);
    ASSERT(strstr(out, "formats[0] = \"a\";") != NULL);
    ASSERT(strstr(out, "a[2] = 3;") != NULL);
    ASSERT(strstr(out, "labels[2] = \"z\";") != NULL);
    /* 6e: colliding second `for (int ci = ...)` renamed in both `if` & `else`
     */
    ASSERT(strstr(out, "h_use(k + __cdd_for_ci_1)") != NULL);
    ASSERT(strstr(out, "g_use(__cdd_for_ci_1)") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 7a, 7b, 7c, 7d: VLA macro bounds, `<alloca.h>` guard, `#if USE_VLA`,
        `case K:` & `"ab" || 0` folding */
  {
    static const char *const k_vcf_lines[] = {
        "#define cast_int(i) ((int)(i))\n"
        "#define numints cast_int(sizeof(double)/sizeof(int))\n"
        "#define BOUND(s) ((s) * 2)\n"
        "const int K = 3;\n"
        "static const int NEED_OPTIONS = \"ab\" || 0;\n"
        "static const int NO_OPTS = \"\" && 0;\n"
        "int test_vla_cf(int n, int x) {\n"
        "  unsigned int a[numints];\n"
        "  static char sbuf[sizeof(\"Sig\") + BOUND(4)];\n",
        "#if USE_VLA\n"
        "  char msg_ctxt_id[n];\n"
        "  msg_ctxt_id[0] = 1;\n"
        "#else\n"
        "  char fbuf[16];\n"
        "  char *msg_ctxt_id = fbuf;\n"
        "  msg_ctxt_id[0] = 2;\n"
        "#endif\n"
        "  a[0] = (unsigned int)sbuf[0] + (unsigned int)msg_ctxt_id[0];\n"
        "  switch (x) {\n"
        "  case K: return (int)a[0] + NEED_OPTIONS + NO_OPTS;\n"
        "  default: return 0;\n"
        "  }\n"
        "}\n"};
    char k_vla_cf_src[1536];
    size_t vli, vpos = 0;
    const char *if_vla_pos, *decl_msg_pos;
    for (vli = 0; vli < sizeof(k_vcf_lines) / sizeof(k_vcf_lines[0]); vli++) {
      size_t vll = strlen(k_vcf_lines[vli]);
      memcpy(k_vla_cf_src + vpos, k_vcf_lines[vli], vll);
      vpos += vll;
    }
    k_vla_cf_src[vpos] = '\0';

    /* Test on `iso-c89` with `CDD_VLA_MODE_ALLOCA` (verifies `<alloca.h>`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_vla_cf_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 7a: `a[numints]` and `static char sbuf[...]` untouched */
    ASSERT(strstr(out, "unsigned int a[numints];") != NULL);
    ASSERT(strstr(out, "static char sbuf[sizeof(\"Sig\") + BOUND(4)];") !=
           NULL);
    /* 7b: `<alloca.h>` guard injected */
    ASSERT(strstr(out, "#include <alloca.h>") != NULL);
    ASSERT(strstr(out, "defined(__APPLE__)") != NULL);
    /* 7c: `char *msg_ctxt_id` stays INSIDE `#if USE_VLA` */
    if_vla_pos = strstr(out, "#if USE_VLA");
    decl_msg_pos = strstr(out, "msg_ctxt_id");
    ASSERT(if_vla_pos != NULL && decl_msg_pos != NULL &&
           decl_msg_pos > if_vla_pos);
    /* 7d: `case 3:` and `NEED_OPTIONS = 1;` */
    ASSERT(strstr(out, "case 3:") != NULL);
    ASSERT(strstr(out, "static const int NEED_OPTIONS = 1;") != NULL);
    ASSERT(strstr(out, "static const int NO_OPTS = 0;") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 8a–8d (>324-entry dynamic heap arrays &
 * nested `.member` non-designator safety, `(struct S){}` empty compound
 * literals, `BZ_API(fn)(void)` macro-wrapped functions, `modern` & `iso-c99`
 * designated-initializer conservatism, `#if` preservation in array
 * initializers, `const` struct field casts, `BC_LEX_KW_ENTRY` & `.u.range.min`
 * lowering, and `LITERAL(Subexp){ ... }` unbraced `if`/`else` & `#ifdef`
 * compound literals).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_8_desig_struct_arrays_and_cl(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 8a: >324-entry `configs[]` with `server.always_show_logo` + >324-entry
         `[329] = 42` designated array (dynamic heap buffers!) */
  {
    struct c_low_strbuf_t big_sb;
    int k;
    memset(&big_sb, 0, sizeof(big_sb));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_sb_append(&big_sb,
                              "struct Srv { int always_show_logo; };\n"
                              "extern struct Srv server;\n"
                              "int createBoolConfig(const char *s, int v);\n"
                              "static int g_sparse[335] = { [0] = 1, [330] = "
                              "77 };\n"
                              "void init_cfgs(void) {\n"
                              "  int configs[] = {\n"));
    for (k = 0; k < 330; k++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_sb_append(&big_sb, "    createBoolConfig(\"x\", "
                                         "server.always_show_logo),\n"));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_sb_append(&big_sb, "  };\n  (void)configs;\n}\n"));

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_sb.data), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "configs[0] =") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_sb.data), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, ", 77 }") != NULL);
    ASSERT(strstr(out, "configs[329] =") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&big_sb));
  }

  /* 8b: `(struct S){}` -> `{ 0 }`, `BZ_API(BZ2_bzlibVersion)(void)` untouched,
         `modern` & `iso-c99` preserve `{ { .s = "x", .sub = (E[]){{ .s = "y" }}
         } }` while `modern` normalizes `{ MAKE_ARG(1, 2), .subargs = 0 }` */
  {
    static const char k_8b_src[] =
        "#define BZ_API(func) func\n"
        "#define MAKE_ARG(a, b) (a), (b)\n"
        "struct S { int x; };\n"
        "typedef struct E { const char *s; struct E *sub; } E;\n"
        "struct Arg { int a; int b; void *subargs; };\n"
        "const char *BZ_API(BZ2_bzlibVersion)(void) { return \"1.0.8\"; }\n"
        "void test_8b(struct S *r) {\n"
        "  *r = (struct S){};\n"
        "  E arr[] = { { .s = \"x\", .sub = (E[]){ { .s = \"y\" } } } };\n"
        "  struct Arg ag = { MAKE_ARG(1, 2), .subargs = 0 };\n"
        "  (void)arr; (void)ag;\n"
        "}\n";
    int p_idx;
    for (p_idx = 0; p_idx < 2; p_idx++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (p_idx == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                        : CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_8b_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "_pad") == NULL);
      ASSERT(strstr(out, "(struct S){ 0 }") != NULL);
      ASSERT(strstr(out, "const char *BZ_API(BZ2_bzlibVersion)(void)") != NULL);
      ASSERT(strstr(out, ".s = \"x\"") != NULL);
      ASSERT(strstr(out, "arr[0] =") == NULL);
      if (p_idx == 0) {
        ASSERT(strstr(out, "{ (1), (2), 0 }") != NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 8c & 8d: Watcom / C89 designated struct arrays, `#ifdef` inside arrays,
     `const void *const dfa`, `BC_LEX_KW_ENTRY`, `.u.range.min`, plain C89
     positional preservation, `o = { 1, 0, { 0 }, 0, 0 }`, and
     `LITERAL(Subexp){ ... }` in unbraced `if`/`else` & `#ifdef` */
  {
    static const char *const k_8cd_lines[] = {
        "#define BC_LEX_KW_ENTRY(a, b, c) { .data = (b) | (c), .name = a }\n"
        "#define LITERAL(T) (T)\n"
        "struct entry { const char *k; int v; };\n"
        "static const struct entry tab[] = { { \"a\", 1 }, { \"b\", 2 } };\n"
        "struct Kw { const char *name; int data; };\n"
        "static const struct Kw g_kw[] = {\n"
        "#ifdef HAVE_IF_KW\n"
        "  BC_LEX_KW_ENTRY(\"if\", 1, 2),\n"
        "#endif\n"
        "  BC_LEX_KW_ENTRY(\"for\", 4, 8)\n"
        "};\n",
        "struct Range { int min; int max; };\n"
        "struct Spec { int kind; union { struct Range range; int single; } u; "
        "};\n"
        "static const struct Spec g_sp = { .kind = 1, .u.range.min = 2, "
        ".u.range.max = 9 };\n"
        "struct opts { int a; int b; int arr[2]; int c; int d; };\n"
        "typedef struct { int a; const void *const dfa; } ctx_t;\n"
        "struct Filter { int id; int init; };\n"
        "typedef struct { int nodes; int maxstk; int hasmin; } Subexp;\n",
        "Subexp build_sub(int cond, Subexp lh, Subexp rh, const void *dfa, int "
        "dyn) {\n"
        "  struct opts o_const = { 1, 0, { 0 }, 0, 0 };\n"
        "  struct opts o_dyn = { dyn, 0, { 0 }, 0, 0 };\n"
        "  ctx_t mctx = { .dfa = dfa };\n"
        "  struct Filter filters[2] = { { .id = 1, .init = 0 }, { .id = 2, "
        ".init = dyn } };\n"
        "  struct Spec lsp = { .kind = dyn, .u.range.min = 3, .u.range.max = 7 "
        "};\n",
        "#ifdef USE_FAST_SUB\n"
        "  Subexp s_br = LITERAL(Subexp){ lh.nodes, rh.maxstk, rh.hasmin || "
        "lh.hasmin };\n"
        "#else\n"
        "  Subexp s_br = (Subexp){ 0, 0, 0 };\n"
        "#endif\n"
        "  (void)o_const; (void)o_dyn; (void)mctx; (void)filters; (void)lsp; "
        "(void)s_br; (void)tab; (void)g_kw; (void)g_sp;\n"
        "  if (cond)\n"
        "    return LITERAL(Subexp){ lh.nodes, rh.maxstk, rh.hasmin || "
        "lh.hasmin };\n"
        "  else\n"
        "    return (Subexp){ rh.nodes, lh.maxstk, 0 };\n"
        "}\n"};
    char s_8cd[2560];
    size_t li, pos = 0;
    for (li = 0; li < sizeof(k_8cd_lines) / sizeof(k_8cd_lines[0]); li++) {
      size_t ll = strlen(k_8cd_lines[li]);
      memcpy(s_8cd + pos, k_8cd_lines[li], ll);
      pos += ll;
    }
    s_8cd[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(s_8cd), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Plain valid C89 positional tables & constant local structs untouched */
    ASSERT(strstr(out,
                  "static const struct entry tab[] = { { \"a\", 1 }, { \"b\", "
                  "2 } };") != NULL);
    ASSERT(strstr(out, "struct opts o_const = { 1, 0, { 0 }, 0, 0 };") != NULL);
    /* Dynamic struct with `{ 0 }` sub-array NEVER emits `.arr = { 0 };` */
    ASSERT(strstr(out, ".arr = { 0 }") == NULL);
    /* `#ifdef HAVE_IF_KW` preserved on its own line + `BC_LEX_KW_ENTRY` lowered
     */
    ASSERT(strstr(out, "#ifdef HAVE_IF_KW\n") != NULL);
    ASSERT(strstr(out, "{ \"if\", (1) | (2) }") != NULL);
    /* Nested `.u.range.min` lowered both globally and locally */
    ASSERT(strstr(out, "{ 1, { { 2, 9 } } }") != NULL);
    ASSERT(strstr(out, "lsp.u.range.min = 3;") != NULL);
    ASSERT(strstr(out, "lsp.u.range.max = 7;") != NULL);
    /* Top-level `const` field cast */
    ASSERT(strstr(out, "*(void **)&mctx.dfa = (void *)dfa;") != NULL);
    /* Local designated struct array lowered to leaf assignments */
    ASSERT(strstr(out, "filters[0].id = 1;") != NULL);
    ASSERT(strstr(out, "filters[1].init = dyn;") != NULL);
    ASSERT(strstr(out, "filters[0] = {") == NULL);
    /* `LITERAL(Subexp){ ... }` lowered field-by-field, `||` intact, unbraced
       `if`/`else` wrapped in `{ ... }` */
    ASSERT(strstr(out, "| |") == NULL);
    ASSERT(strstr(out, "rh.hasmin || lh.hasmin") != NULL);
    ASSERT(strstr(out, ".nodes = lh.nodes;") != NULL);
    ASSERT(strstr(out, "if (cond) {") != NULL);
    ASSERT(strstr(out, "else {") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    /* Step-fail and alloc-fail fault-injection sweep on 8c/8d constructs
       split into compact TUs to avoid O(N^4) AST token-lookup blowup */
    {
      static const char *const k_8cd_parts[] = {
          "#define BC_LEX_KW_ENTRY(a, b, c) { .data = (b) | (c), .name = a }\n"
          "struct Kw { const char *name; int data; };\n"
          "static const struct Kw g_kw[] = {\n#ifdef HAVE_IF_KW\n"
          "  BC_LEX_KW_ENTRY(\"if\", 1, 2),\n#endif\n"
          "  BC_LEX_KW_ENTRY(\"for\", 4, 8)\n};\n",
          "struct Range { int min; int max; };\n"
          "struct Spec { int kind; union { struct Range range; int s; } u; };\n"
          "static const struct Spec g_sp = { .kind = 1, .u.range.min = 2, "
          ".u.range.max = 9 };\n"
          "void f_sp(int dyn) { struct Spec l = { .kind = dyn, "
          ".u.range.min = 3, .u.range.max = 7 }; (void)l; (void)g_sp; }\n",
          "struct opts { int a; int arr[2]; int c; };\n"
          "typedef struct { int a; const void *const dfa; } ctx_t;\n"
          "struct Filter { int id; int init; };\n"
          "void f_om(const void *dfa, int dyn) {\n"
          "  struct opts od = { dyn, { 0 }, 0 };\n"
          "  ctx_t mc = { .dfa = dfa };\n"
          "  struct Filter fl[2] = { { .id = 1, .init = 0 }, "
          "{ .id = 2, .init = dyn } };\n"
          "  (void)od; (void)mc; (void)fl;\n}\n",
          "#define LITERAL(T) (T)\n"
          "typedef struct { int nodes; int maxstk; int hasmin; } Subexp;\n"
          "Subexp f_sub(int c, Subexp a, Subexp b) {\n"
          "#ifdef F\n  Subexp s = LITERAL(Subexp){ a.nodes, b.maxstk, "
          "b.hasmin || a.hasmin };\n#else\n  Subexp s = (Subexp){ 0, 0, 0 };\n"
          "#endif\n  (void)s;\n  if (c) return LITERAL(Subexp){ a.nodes, "
          "b.maxstk, 1 };\n  else return (Subexp){ b.nodes, a.maxstk, 0 };\n"
          "}\n"};
      size_t pi;
      for (pi = 0; pi < sizeof(k_8cd_parts) / sizeof(k_8cd_parts[0]); pi++) {
        int fk;
        ASSERT_EQ(CDD_C_SUCCESS,
                  test_c_low_sweep_phases(k_8cd_parts[pi], &cfg, 0));
        for (fk = 1; fk <= 180; fk++) {
          cdd_c_error_t frc;
          int rem;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_8cd_parts[pi]), &tree));
          g_cdd_alloc_fail = fk;
          frc = cdd_transform_c_lowering(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT(frc == CDD_C_SUCCESS || frc == CDD_C_ERROR_MEMORY);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rem > 0)
            break;
        }
      }
    }
#endif
  }

  PASS();
}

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

/**
 * @brief Covers Wave 02 trailing-attribute typedefs, function-pointer
 * `FAST_FUNC` typedefs, multi-`#if` macro-call hoisting deduplication and
 * depth cap, `<stdckdint.h>` runtime shim emission, and nested anonymous
 * positional struct initializers.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_wave02_typedef_attrs_ckd_and_hoist(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_td_ckd_a1[] =
      "// line comment followed by blank line\n\n"
      "#include <stdckdint.h>\n"
      "typedef double dbl_kw_t;\n"
      "typedef union UTag ut_a_t FIX_ALIASING;\n"
      "typedef enum ETag et_a_t FIX_ALIASING;\n"
      "struct ModAnon { struct { int ma; }; int mb; };\n"
      "typedef int aliased_i_t FIX_ALIASING;\n"
      "typedef int aliased_i_t FIX_ALIASING;\n";
  static const char k_td_ckd_a2[] =
      "typedef int aliased_u_t FIX_ALIASING;\n"
      "typedef char FAR charf;\n"
      "typedef int FAR intf;\n"
      "typedef int WORD _123;\n"
      "typedef void (*fp_a_t)(void *) FAST_FUNC;\n"
      "typedef void (*fp_a_t)(void *) FAST_FUNC;\n"
      "typedef void (*fp_b_t)(int, int) FAST_FUNC;\n"
      "typedef int __declspec(align(8)) al_i_t;\n";
  static const char k_td_ckd_b[] =
      "#define M_OPTS_OR (opts || 1)\n"
      "int g_fold_inc =\n"
      "#include \"dummy_opts.inc\"\n"
      "0;\n"
      "int call_multi(int a, int b, int c, int d, int e, int f);\n"
      "int test_hoist(void) {\n"
      "  int r = 0;\n"
      "  (void)ckd_add(&r, r, 3);\n"
      "  (void)ckd_mul(&r, r, 10);\n"
      "  return call_multi(\n"
      "#ifdef C1\n    1,\n#else\n    0,\n#endif\n"
      "#ifdef C1\n    2,\n#else\n    0,\n#endif\n"
      "#ifdef C2\n    3,\n#else\n    0,\n#endif\n"
      "#ifdef C3\n    4,\n#else\n    0,\n#endif\n"
      "#ifdef C4\n    5,\n#else\n    0,\n#endif\n"
      "#ifdef C5\n    6\n#else\n    0\n#endif\n"
      "  );\n"
      "}\n";
  char k_td_ckd[1200];
  static const char k_leg_anon_a[] =
      "typedef int MyPtrTd;\n"
      "struct AnonPos { struct { struct { int a; }; }; int b; };\n"
      "struct AnonEmp { struct { }; int c; };\n"
      "struct AnonBf { int : 4; int d; };\n"
      "struct ClHolder { int *p; };\n"
      "static struct ClHolder g_cl_arr[1] = { { (int [2]){ 1, 2 } } };\n";
  static const char k_leg_anon_b[] =
      "int f_leg(int n) {\n"
      "  struct AnonPos s = { .b = 2, 1 };\n"
      "  struct AnonPos s2 = { n, 2 };\n"
      "  struct AnonEmp se = { n };\n"
      "  struct AnonBf sb = { n };\n"
      "  MAC_BRC(1, { 2 });\n"
      "  for (MyPtrTd *fp = 0; fp != 0; fp++) {}\n"
      "  s.b += s2.a + se.c + sb.d + (g_cl_arr[0].p != 0);\n"
      "  MyPtrTd *mp = 0;\n"
      "  return s.b + (mp != 0);\n"
      "}\n";
  char k_leg_anon[768];
  CDD_SNPRINTF(k_leg_anon, sizeof(k_leg_anon), "%s%s", k_leg_anon_a,
               k_leg_anon_b);

  CDD_SNPRINTF(k_td_ckd, sizeof(k_td_ckd), "%s%s%s", k_td_ckd_a1, k_td_ckd_a2,
               k_td_ckd_b);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_td_ckd), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "aliased_u_t") != NULL);
  ASSERT(strstr(out, "typedef int FAR intf;") != NULL);
  ASSERT(strstr(out, "fp_b_t") != NULL);
  ASSERT(strstr(out, "#define ckd_add(r, a, b) __cdd_ckd_add(r, a, b)") !=
         NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    for (fk = 1; fk <= 220; fk++) {
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_td_ckd), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS)
        break;
    }
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    for (fk = 1; fk <= 250; fk++) {
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 500; fk++) {
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 6000; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  /* Watcom static-initializer string+offset hoist & remaining modern/legacy
     edge branches */
  {
    static const char k_wat_str_a[] =
        "restrict int *g_r0;\n"
        "#define B_REG \"2\"\n"
        "[[nodiscard\n// line comment before newline\n]] int f_nd_cmt(void);\n"
        "typedef unsigned long MY_UL;\n"
        "typedef struct STag MY_ST;\n"
        "typedef union UTag MY_UT;\n"
        "typedef enum ETag MY_ET;\n"
        "typedef int (not_fp_t) FAST_FUNC;\n"
        "typedef void ((not_star_fp))(int) FAST_FUNC;\n"
        "struct WCmd { const char *name; int id; };\n"
        "static const char *g_wnn = \"str\" + sizeof(int);\n"
        "static const struct WCmd g_wtab[] = {\n"
        "  { B_REG \".\" + 1, 1 },\n"
        "  { \"a\" \"b\" + 1, 4 },\n"
        "#if 1\n  { \"plain\" + 2, 2 }\n#endif\n"
        "};\n";
    static const char k_wat_str_b[] =
        "#define M_NO_OPTS 1\n"
        "int g_f_no = \n#include \"d_no.inc\"\n0;\n"
        "typedef int np_td_t;\n"
        "struct PairI { int a; };\n"
        "int f_wat_str(struct PairI *p, struct PairI q, int (restrict)) {\n"
        "  np_td_t nullptr = 1;\n"
        "  struct PairI s1 = { q.a };\n"
        "  struct PairI s2 = { p->a };\n"
        "  struct PairI sarr[1] = { [0] = { 1 } };\n";
    static const char k_wat_str_c[] =
        "  static int no_init;\n"
        "  static const struct WCmd loc_b = { B_REG \"\" + 1, 3 };\n"
        "  const char *auto_s = \"abc\" + 1;\n"
        "  for (const ExtUnkTd *ep = 0; ep != 0; ep++) {}\n"
        "  no_init += nullptr + s1.a + s2.a + sarr[0].a + loc_b.id + "
        "(auto_s != 0) + M_RESTRICT(restrict);\n"
        "  const ExtUnkTd *ep2 = 0;\n"
        "  return no_init + (ep2 != 0) + (g_wnn != 0);\n"
        "}\n";
    static const char k_hoist_elif[] =
        "int call2(int a, int b);\n"
        "int f_helif(void) {\n"
        "  return call2(\n"
        "#if defined(C1)\n    1,\n#elif defined(C2)\n    2,\n#endif\n"
        "#if defined(C3)\n#else\n    3\n#endif\n"
        "  );\n"
        "}\n";
    char wat_all[1600];
    CDD_SNPRINTF(wat_all, sizeof(wat_all), "%s%s%s", k_wat_str_a, k_wat_str_b,
                 k_wat_str_c);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__cdd_wstr_0") != NULL);
    ASSERT(strstr(out, "__cdd_wstr_3") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Zeroed `;` after inner anonymous struct + file-scope stray `}` token */
    {
      size_t ti;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int z0; struct Az { struct { int a; }; int b; };\n"),
                    &tree));
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
      for (ti = 2; ti + 1 < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE &&
            tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_SEMICOLON) {
          tree->base_tokens->tokens[ti + 1].length = 0;
          break;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_hoist_elif), &tree));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Cover remaining modern & legacy micro-branches */
    {
      static const char k_rem_c89[] = "struct PairArr { int a; };\n"
                                      "struct PairArr g_pair;\n"
                                      "struct PairUndef;\n"
                                      "int f_c89_dot(void) {\n"
                                      "  void *vp_dot[1] = { &g_pair.a };\n"
                                      "  (void)vp_dot;\n"
                                      "  return 0;\n"
                                      "}\n"
                                      "int f_c89_arr(struct PairArr *p) {\n"
                                      "  void *vp_arr[1] = { &p->a };\n"
                                      "  struct PairUndef su2 = { (*p).a };\n"
                                      "  struct PairUndef su = { p->a };\n"
                                      "  int ab = 1, cd = 2;\n"
                                      "  int x = 1;\n"
                                      "  x++;\n"
                                      "  int y = (ab+cd)+1;\n"
                                      "  int arr[1+2 + (1<<2)] = { 0 };\n"
                                      "  (void)su; (void)su2; (void)vp_arr;\n"
                                      "  return x + y + arr[0];\n"
                                      "}\n";
      static const char k_rem_td_a[] =
          "[[/* blk */\nnodiscard]] int f_blk_nd(void);\n"
          "typedef int my_base_td;\n"
          "typedef unsigned long int *my_ul_ptr_td;\n"
          "typedef const my_base_td MY_CT_MAC;\n"
          "typedef int (*my_fp_cb_t)(int (*cb)(void)) FAST_FUNC;\n"
          "typedef int (*my_fp_cb_t)(int (*cb)(void)) FAST_FUNC;\n"
          "typedef unsigned long fn_plain_t(int) FAST_FUNC;\n";
      static const char k_rem_td_b[] =
          "typedef int ((*(fp_nest_t)))(int) FAST_FUNC;\n"
          "typedef int bad_unbal_t(int) FAST_FUNC;\n"
          "static const char *g_se_w = ({ int _w = 0; \"abc\" + 1; });\n"
          "void f_rem_kw(void) {\n"
          "  NoSuchTd nullptr = 0;\n"
          "  int *p = (restrict p);\n"
          "  int *(restrict);\n"
          "  (void)nullptr; (void)p; (void)g_se_w;\n"
          "}\n";
      char k_rem_td[768];
      char big_hoist[2400];
      size_t hp = 0;
      int bi;
      char long_id[72];
      char long_def[320];

      CDD_SNPRINTF(k_rem_td, sizeof(k_rem_td), "%s%s", k_rem_td_a, k_rem_td_b);

      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rem_c89), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg.target_c89 = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rem_td), &tree));
      {
        size_t ubi;
        for (ubi = 0; ubi + 1 < tree->base_tokens->size; ubi++) {
          if (tree->base_tokens->tokens[ubi].length == 11 &&
              memcmp(tree->base_tokens->tokens[ubi].start, "bad_unbal_t", 11) ==
                  0) {
            tree->base_tokens->tokens[ubi + 1].kind = CDD_TOKEN_RPAREN;
            break;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int *restrict"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int g_i0 =\n#include \"d0.inc\"\n0;\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void f_rb(void) {}\n"
                                  "int g_irb =\n#include \"d1.inc\"\n0;\n"
                                  "int g_iid =\n#include \"d2.inc\"\ng_irb;\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      memset(long_id, 'a', 66);
      long_id[66] = '\0';
      memset(long_def, 'x', 265);
      long_def[265] = '\0';
      hp += (size_t)CDD_SNPRINTF(
          big_hoist + hp, sizeof(big_hoist) - hp,
          "#define LDEF %s\n"
          "int g_ild =\n#include \"d3.inc\"\n0;\n"
          "%s inline int f_lin(void) { return 0; }\n"
          "int call_v(int a, ...);\n"
          "void f_bh(void) {\n"
          "  call_v(\n#if defined(C1)\n#if 0\n99,\n#endif\n#endif\n1);\n"
          "  call_v(\n#if defined(C1)\n1,\n#endif\n"
          "#if defined(C2)\n2,\n#elif defined(C3)\n3\n#endif\n);\n"
          "  call_v(\n#if defined(C1)\n1,\n#elif defined(C2)\n2,\n#endif\n"
          "#if defined(C1)\n3\n#else\n4\n#endif\n);\n"
          "  call_v(\n#ifdef O1\n#ifdef I1\n1\n#elif defined(I2)\n2\n"
          "#else\n3\n#endif\n#endif\n);\n"
          "  call_v(\n#if 1\n1);\n#endif\n"
          "  call_v(\n",
          long_def, long_id);
      for (bi = 0; bi < 9; bi++) {
        hp += (size_t)CDD_SNPRINTF(
            big_hoist + hp, sizeof(big_hoist) - hp,
            "#ifdef B%d\n1,\n#elif defined(X%d)\n2,\n#else\n3,\n#endif\n", bi,
            bi);
      }
      hp += (size_t)CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                                 "0);\n  call_v(\n#if defined(E0)\n0\n");
      for (bi = 1; bi <= 16; bi++) {
        hp += (size_t)CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                                   "#elif defined(E%d)\n%d\n", bi, bi);
      }
      CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                   "#else\n99\n#endif\n);\n}\n");
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_hoist), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "struct UnkFldS { int a; };\n"
                        "void f_unk_fld(void) { struct UnkFldS s = { .b = 1 }; "
                        "(void)s; }\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "void f_ext_unk(int v) { struct ExtUnkS s = { .b = v "
                        "}; (void)s; }\n"),
                    &tree));
      tree->parent_preproc_ctx = "struct ExtUnkS { int a; };\n";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      for (fk = 1; fk <= 320; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 180; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        size_t ti;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "struct Az { struct { int a; }; int b; };\n"),
                          &tree));
        for (ti = 0; ti + 1 < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE &&
              tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_SEMICOLON) {
            tree->base_tokens->tokens[ti + 1].length = 0;
            break;
          }
        }
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }
  PASS();
}

/**
 * @brief Verifies compound-literal `{ ... }` vs. block disambiguation
 * (`diff_main.c:582`), external/local syntactic `typedef` compound literals,
 * inter-pass CST reparsing + `const` stripping between aggregate decomposition
 * and C89 mixed-declaration hoisting, hoisted `const` arrays, sized
 * string-literal array initializers, and `iso-c11`/`iso-c99` keyword passes.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_cl_disambig_reparse_and_array_hoist(void) {
  static const char *const k_r1 =
      "typedef int wchar_t;\n"
      "struct diff_result { int left; int right; };\n"
      "struct diff_state { int a; int b; };\n"
      "struct diff_state *find_state(const struct diff_state *k);\n"
      "int run_diff(struct diff_result *result, int a, int b) {\n"
      "  const struct diff_state key_ref = { a, b };\n"
      "  struct diff_state *found = find_state(&key_ref);\n"
      "  const int local_masks[] = { a, b };\n";
  static const char *const k_r2 =
      "  *result = (struct diff_result){ 0 };\n"
      "  struct diff_state state = { a + 1, b + 1 };\n"
      "  const int hoisted_const_arr[] = { 10, 20, 30 };\n"
      "  __const int h_carr2[2] = { a, b };\n"
      "  __const__ int h_carr3[2] = { a, b };\n"
      "  const char *hoisted_ptrs[] = { \"x\", \"y\" };\n"
      "  char empty_buf[16] = \"\";\n"
      "  const char tag_buf[4] = \"abc\";\n"
      "  wchar_t wide_buf[6] = L\"hi\";\n"
      "  ZSTD_outBuffer zout = (const ZSTD_outBuffer){ a, b, 0 };\n";
  static const char *const k_r3 =
      "  typedef struct diff_result LocalRes_t;\n"
      "  enum { E_CL_V = 1 };\n"
      "  *result = (LocalRes_t){ 1, 2 };\n"
      "  if ((void)0, ((struct diff_result){ 0 }).left || h_carr2[0] ||\n"
      "      h_carr3[0] || found || local_masks[0] || hoisted_const_arr[0] ||\n"
      "      hoisted_ptrs[0] || empty_buf[0] || tag_buf[0] ||\n"
      "      wide_buf[0] || zout.a || E_CL_V) {\n"
      "    return state.a;\n"
      "  }\n"
      "  return state.b;\n"
      "}\n";
  static const char *const k_c99_alignas =
      "#define CL_SZ 64\n"
      "struct Q { _Alignas((CL_SZ)) int head; };\n"
      "int _Alignas = 1 + 2;\n";
  static const char *const k_c11_tls =
      "__thread int g_t1;\n_Thread_local int g_t2;\n";
  char k_c89_repro[2048];
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* Exercise malformed/nested compound-literal parser disambiguation paths */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "void fp(void) { g((S){ 0 }); x = (S){ 1; }; "
                              "y = (S){ { 1; } }; }"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                              "void fp2(void) { z = (S){ 0"),
                                          &tree));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("_Alignas(64 int x;"), &tree));
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  CDD_SNPRINTF(k_c89_repro, sizeof(k_c89_repro), "%s%s%s", k_r1, k_r2, k_r3);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "state; 0 }") == NULL);
  ASSERT(strstr(out, "(struct diff_result)") == NULL);
  ASSERT(strstr(out, "empty_buf = \"\"") == NULL);
  ASSERT(strstr(out, "__cdd_str_") != NULL);
  ASSERT(strstr(out, "const int hoisted_const_arr[") == NULL);
  ASSERT(strstr(out, "const struct diff_state key_ref") == NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("_Alignas(16) int g_a_c11;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  cfg.target_c99 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "__attribute__((__aligned__((CL_SZ))))") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c11_tls), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    for (fk = 1; fk <= 1200; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 1500; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 80; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 80; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c11_tls), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 1 (`3.5`) dynamic heap scaling of `atomic_vars`
 * beyond 64 `_Atomic` variables (including >=95-char identifier guard and
 * `g_gnu_malloc_fail` OOM percolation).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_dynamic_atomic_vars_scaling_and_oom(void) {
  char src_buf[4096];
  size_t pos = 0;
  int idx;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  pos +=
      (size_t)CDD_SNPRINTF(src_buf + pos, sizeof(src_buf) - pos,
                           "_Atomic int "
                           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;\n"
                           "_Atomic int ");
  for (idx = 0; idx < 70; idx++) {
    pos += (size_t)CDD_SNPRINTF(src_buf + pos, sizeof(src_buf) - pos, "%sav_%d",
                                (idx == 0) ? "" : ", ", idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      src_buf + pos, sizeof(src_buf) - pos,
      ";\nint bump_av69(void) { av_69 += 1; return av_69; }\n");

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "atomic_fetch_add(&(av_69), (1))") != NULL);
  ASSERT(strstr(out, "atomic_load(&(av_69))") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    static const char k_ten_at[] =
        "_Atomic int a0, a1, a2, a3, a4, a5, a6, a7, a8;\n"
        "_Atomic int b0;\n";
    int fk;
    for (fk = 1; fk <= 20; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ten_at), &tree));
      g_gnu_malloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Completes 100% line and branch coverage across `c_lowering_modern.c`
 * (`_Thread_local` / `_Alignas` profile edges) and `c_lowering_legacy.c`
 * (MSVC_MODERN positional anonymous aggregate init, syntactic compound-literal
 * typedef disambiguation, `__const`/`__const__` aggregate stripping, wide
 * string & multi-declarator char-array hoisting, 2D array hoisting, and
 * multi-token semicolon hoisting).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_modern_and_legacy_100pct_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  /* 1. `c_lowering_modern.c:3067-3096`: `__thread`/`_Thread_local` under NULL
        config, ISO_C99, and ISO_C11; `_Alignas` under ISO_C99 including
        non-paren, short EOF, unclosed paren, and `g_cdd_step_fail`. */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "__thread int g_t1;\n_Thread_local int g_t2;\n"
                              "_Alignas(16) int g_a1;\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                             "__thread int g_tl_c11;\n"
                                             "_Alignas(16) int g_a_c11;\n"),
                                         &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
#ifdef CDD_BUILD_TESTS
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("__thread int g_tl_c11;\n"),
                          &tree));
  g_gnu_replace_fail = 1;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  g_gnu_replace_fail = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
#endif

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("__thread int g_t1;\n"
                                                  "_Alignas int g_nop;\n"
                                                  "_Alignas(16\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("_Alignas(1)"), &tree));
  tree->base_tokens->size = 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  tree->base_tokens->size = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "_Alignas((16)) int g_al;\n"),
                                             &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  /* 2. `c_lowering_legacy.c:2841, 2863-2877`: WATCOM (`is_legacy_c89 == 1`,
        `native_anon == 1`) non-constant positional initializer on struct with
        nested anonymous union/struct (both unnamed leaf and named leaf)! */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  {
    static const char k_mod_anon[] =
        "struct HasAnon {\n"
        "  struct { struct { int named_leaf; }; int mid; };\n"
        "  int tail;\n"
        "};\n"
        "int f_mod_anon(int v) {\n"
        "  struct HasAnon h = { v, 2 };\n"
        "  return h.tail;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 450; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

  /* Direct `c_lower_legacy_passes` on `__const` / `__const__` local structs so
     `c_lower_modern_passes` does not pre-rewrite `__const` -> `const` */
  {
    struct c_lowering_ctx_t lctx;
    static const char k_raw_const[] =
        "struct SevenCh { int x; };\n"
        "struct NineChars { int x; };\n"
        "int f_rc(int v) {\n"
        "  const int carr[2] = { v, 1 };\n"
        "  __const struct SevenCh s1 = { v }, s1b = { v };\n"
        "  __const__ struct NineChars s2 = { v };\n"
        "  return carr[0] + s1.x + s1b.x + s2.x;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_raw_const), &tree));
    memset(&lctx, 0, sizeof(lctx));
    lctx.tree = tree;
    lctx.config = &cfg;
    lctx.is_legacy_c89 = 1;
    lctx.is_iso_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(tree, &lctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&lctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 20; fk++) {
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_raw_const), &tree));
        memset(&lctx, 0, sizeof(lctx));
        lctx.tree = tree;
        lctx.config = &cfg;
        lctx.is_legacy_c89 = 1;
        lctx.is_iso_c89 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info(tree, &lctx.sem_env));
        g_gnu_replace_fail = fk;
        frc = c_lower_legacy_passes(&lctx);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 3. `c_low_is_syntactic_cl_typedef`, `__const`/`__const__` local struct,
        compound-literal continuations, wide/multi char arrays, 2D array
        hoisting, and `st_e->length > 1` semicolon hoisting under C89 */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  {
    static const char *const k_leg_parts[] = {
        "enum { MY_EC_CL = 1 };\n"
        "struct SConst { int x; };\n"
        "int fn_sym_cl(int a) { return a; }\n"
        "void sink_cl(int a, ...);\n"
        "int test_leg_cov(int v) {\n"
        "  typedef struct SConst LocalTd;\n"
        "  __const struct SConst sc1 = { v };\n"
        "  __const__ struct SConst sc2 = { v };\n"
        "  struct SConst * const scp = 0;\n"
        "  int var_sym_cl = 0;\n"
        "  int arr[4];\n",
        "  LocalTd lt = (const LocalTd){ 1 };\n"
        "  v++;\n"
        "  sink_cl(1, (ExtClTd){ 0 }, (ExtClTd){ 0 });\n"
        "  arr[0] = (ExtClTd){ 0 }.f;\n"
        "  arr[1] = (ExtClTd *){ 0 }->f;\n"
        "  arr[2] = arr[(ExtClTd){ 0 }];\n"
        "  { ExtClTd e_in = { (ExtClTd){ 0 } }; v += (e_in.f); }\n"
        "  v += ((ExtClTd){ 0 } ? 1 : 0);\n"
        "  v += (v ? (ExtClTd){ 0 } : 0);\n"
        "  v += (ExtClArr[2]){ 1, 2 }[0];\n",
        "  v += (const ExtClPtr * const){ 0 } != 0;\n"
        "  wchar_t ws[8] = L\"hi\";\n"
        "  char s1[4] = \"a\", s2[4] = \"b\";\n"
        "  char *parr[2] = 0;\n"
        "  int na1[2] = v;\n"
        "  int na2[2] = (v);\n"
        "  int na3[2] = fn_sym_cl(v);\n"
        "  int mat[2][2] = { { 1, 2 }, { 3, 4 } };\n"
        "  return sc1.x + sc2.x + (scp != 0) + var_sym_cl + lt.x + ws[0] + "
        "s1[0] + s2[0] + (parr[0] != 0) + na1[0] + na2[0] + na3[0] + "
        "mat[0][0] + v;\n"
        "}\n"};
    char k_leg_cov[1536];
    static const char k_cl_edges[] =
        "enum { EC_E = 1 };\n"
        "int fn_e(void) { return 0; }\n"
        "void f_cl_edges(int var_e) {\n"
        "  (void){ 0 };\n"
        "  (void *){ 0 };\n"
        "  (void + 1){ 0 };\n"
        "  (123){ 0 };\n"
        "  (ExtBad + 1){ 0 }, (ExtBad + 1){ 0 }.f;\n"
        "  (ExtBad + 1){ 0 }->f;\n"
        "  (ExtBadBr[2){ 0 };\n"
        "  WRAP_MAC(ExtPref){ 0 };\n"
        "  (var_e){ 0 };\n"
        "  (EC_E){ 0 };\n"
        "  (fn_e){ 0 };\n"
        "  var_e++;\n"
        "  (ExtPlus){ 0 } + 1;\n"
        "  (ExtOther){ 0 } ^ 1;\n"
        "  int post_bad_cl = var_e;\n"
        "  if (post_bad_cl) { int inner_d = 1; var_e += inner_d; }\n"
        "}\n";
    CDD_SNPRINTF(k_leg_cov, sizeof(k_leg_cov), "%s%s%s", k_leg_parts[0],
                 k_leg_parts[1], k_leg_parts[2]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_leg_cov), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_cl_edges), &tree));
    /* Also test wiped token inside `(const ExtTd)` */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unclosed `{` and EOF after `}` on syntactic compound literal + `st_e`
       with `length > 1` semicolon */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(ExtEof){ 0 }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(ExtUnc){ 0 }"), &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_w1(void) { (ExtWipe pad_w *){ 0 }; }"),
                            &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 5 &&
            memcmp(tree->base_tokens->tokens[ti].start, "pad_w", 5) == 0) {
          tree->base_tokens->tokens[ti].length = 0;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_semi2(int x) { x++; int y = x, z = x; }"),
                      &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON &&
            ti > 10) {
          tree->base_tokens->tokens[ti].start = (const uint8_t *)"; ";
          tree->base_tokens->tokens[ti].length = 2;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      static const char k_str_hoist_oom[] =
          "void f_sh(int v) {\n"
          "  v++;\n"
          "  char a[4] = \"x\", b[4] = \"y\";\n"
          "  (const ExtTdArr[2]){ 1, 2 };\n"
          "}\n";
      static const char k_semi_oom[] =
          "void f_so(int x) { x++; int y = x, z = x; }\n";
      int fk;
      for (fk = 1; fk <= 550; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_str_hoist_oom), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 750; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_str_hoist_oom), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 450; fk++) {
        int rem = 0;
        size_t ti;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_semi_oom), &tree));
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON &&
              ti > 10) {
            tree->base_tokens->tokens[ti].start = (const uint8_t *)"; ";
            tree->base_tokens->tokens[ti].length = 2;
          }
        }
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 650; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cl_edges), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }
  PASS();
}

/**
 * @brief Verifies Workstream 3 (`5.3`, `5.7`) `[[noreturn]]` / `_Noreturn`
 * postfix normalization and non-`void` MSVC `C4646` omission, `restrict` /
 * `__restrict` / `__restrict__` lowering, and duplicate `STATIC` / `inline` /
 * `__forceinline` prevention across split-brace conditionals and `-I` headers.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws3_noreturn_restrict_and_inline_hygiene(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_d[3];
  char *out = NULL;
  FILE *fh = NULL;
  static const char k_hdr[] =
      "#ifndef C_LOW_WS3_ST_H\n"
      "#define C_LOW_WS3_ST_H\n"
      "\n"
      "#\n"
      "int hdr_non_pp_decl;\n"
      " \t#define\n"
      "#define_bad 1\n"
      "#define WS3_HDR_STATIC \\\r\n  abcdef abcdefgh static\r\n"
      "#define WS3_HDR_EXT \\\n  abcdefghij abcdefghijklm extern\n"
      "#define WS3_HDR_INL1 inline\n"
      "#define WS3_HDR_INL2 __inline\n"
      "#define WS3_HDR_INL3 __inline__\n"
      "#define WS3_HDR_FINL __forceinline\n"
      "#define WS3_HDR_AI always_inline";
  static const char k_hdr_cr[] = "#define WS3_CR_EOF 1 \\\r";
  static const char k_hdr_bs[] = "#define WS3_BS_EOF 1 \\";
  static const char k_s1[] = "#include <stdio.h>\n"
                             "#include \"missing_ws3_hdr.h\"\n"
                             "#include \"c_low_ws3_cr.h\"\n"
                             "#include \"c_low_ws3_bs.h\"\n"
                             "#include \"c_low_ws3_st.h\"\n"
                             "#define KEEP_RESTR(x) int x;\n"
                             "#define TU_ST_MAC static\n"
                             "#define TU_INL_MAC __inline__\n"
                             "KEEP_RESTR(restrict)\n"
                             "#ifdef SPLIT_COND\n"
                             "int pre_split(int a) {\n"
                             "#else\n"
                             "int pre_split(int a) {\n"
                             "#endif\n"
                             "  return a > 0 ? 1 : 0;\n"
                             "}\n";
  static const char k_s2[] =
      "void exraise_post(int code) _Noreturn;\n"
      "void exraise_attr(int code) [[noreturn]];\n"
      "[[maybe_unused]] void mu_nr_fn(int c) _Noreturn;\n"
      "__declspec(noinline) void ten_fn_nam(int c) _Noreturn;\n"
      "__attribute__((noinline)) void thirteen_name(int c) _Noreturn;\n"
      "char ch_nr_fn(int c) _Noreturn;\n"
      "_Noreturn static int sh_open_fail(const char *s);\n"
      "[[noreturn]] void *die_ptr(int n);\n";
  static const char k_s2b[] =
      "void (*fp_nr_v)(void) _Noreturn;\n"
      "_Noreturn int non_fn_nr_v;\n"
      "_Noreturn struct S_nr_tag { int a; };\n"
      "WS3_HDR_STATIC inline int hdr_stat_fn(int v) { return v + 1; }\n"
      "WS3_HDR_EXT inline int hdr_ext_fn(int v) { return v; }\n"
      "WS3_HDR_STATIC WS3_HDR_FINL inline int hdr_finl_fn(int v) { return v; "
      "}\n"
      "static WS3_HDR_INL1 WS3_HDR_INL2 WS3_HDR_INL3 WS3_HDR_AI inline int "
      "hdr_all_inl(int v) { return v; }\n";
  static const char k_s3[] =
      "TU_ST_MAC inline int tu_st_fn(int x) { return x; }\n"
      "static TU_INL_MAC inline int tu_inl_fn(int x) { return x; }\n"
      "STATIC\n"
      "#ifdef OPT_G\n"
      "#endif\n"
      "__inline__ int pp_mid_inl(int x) { return x; }\n"
      "static __inline __forceinline int dup_proto(int x);\n"
      "static __inline __forceinline int dup_def(int x) { return x; }\n"
      "static inline __forceinline int dup_inl_proto(int x);\n";
  static const char k_s4a[] =
      "__inline__ __forceinline int us2_finl_proto(int x);\n"
      "__forceinline inline int finl_first_proto(int x);\n"
      "inline __inline int inl_us1_proto(int x);\n"
      "inline __inline__ int inl_us2_proto(int x);\n"
      "inline __forceinline int unqual_finl_proto(int x);\n"
      "inline __forceinline int unqual_finl_def(int x) { return x; }\n";
  static const char k_s4b[] = "inline int plain_inl_proto(int x);\n"
                              "__inline int raw_us_proto(int x);\n"
                              "__inline int raw_us_def(int x) { return x; }\n"
                              "#undef SOME_UND\n"
                              "void after_und_nr(void) _Noreturn;\n"
                              "#undef SOME_UND2\n"
                              "inline int after_undef_fn(int x) { return x; }\n"
                              "void r_fn(char *restrict a, char *__restrict b, "
                              "char *__restrict__ c);\n";
  char full_src[4096];
  static const cdd_target_msvc_profile_t k_profs[] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_ISO_C99, CDD_TARGET_PROFILE_ISO_C89,
      CDD_TARGET_PROFILE_WATCOM};
  size_t pi;

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_st.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_st.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr, 1, strlen(k_hdr), fh);
  fclose(fh);

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_cr.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_cr.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr_cr, 1, strlen(k_hdr_cr), fh);
  fclose(fh);

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_bs.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_bs.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr_bs, 1, strlen(k_hdr_bs), fh);
  fclose(fh);

  CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s%s%s%s%s", k_s1, k_s2, k_s2b,
               k_s3, k_s4a, k_s4b);
  inc_d[0] = "";
  inc_d[1] = "no_such_ws3_inc_dir";
  inc_d[2] = ".";

  for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 3;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(full_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Zero postfix `_Noreturn` or `[[noreturn]]` on any profile */
    ASSERT(strstr(out, ") _Noreturn") == NULL);
    ASSERT(strstr(out, "[[noreturn]]") == NULL);
    /* Zero duplicate `static` after `WS3_HDR_STATIC` or `STATIC` */
    ASSERT(strstr(out, "WS3_HDR_STATIC static") == NULL);
    ASSERT(strstr(out, "STATIC\n#ifdef OPT_G\n#endif\nstatic") == NULL);
    /* Zero duplicate `__inline __forceinline` on lowered profiles */
    if (k_profs[pi] != CDD_TARGET_PROFILE_ISO_C99) {
      ASSERT(strstr(out, "__inline __forceinline") == NULL);
    }

    if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_MODERN ||
        k_profs[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
      ASSERT(strstr(out, "__declspec(noreturn) void exraise_post") != NULL);
      ASSERT(strstr(out, "__declspec(noreturn) void exraise_attr") != NULL);
      /* Non-void functions omit `__declspec(noreturn)` (`C4646`) */
      ASSERT(strstr(out, "__declspec(noreturn) static int sh_open_fail") ==
             NULL);
      ASSERT(strstr(out, "__declspec(noreturn) void *die_ptr") == NULL);
      ASSERT(strstr(out, "char *__restrict a") != NULL);
      ASSERT(strstr(out, "char *__restrict b") != NULL);
      ASSERT(strstr(out, "char *__restrict c") != NULL);
    } else if (k_profs[pi] == CDD_TARGET_PROFILE_ISO_C99) {
      ASSERT(strstr(out, "_Noreturn void exraise_post") != NULL);
      ASSERT(strstr(out, "_Noreturn void exraise_attr") != NULL);
      ASSERT(strstr(out, "char *restrict c") != NULL);
    } else {
      ASSERT(strstr(out, "__restrict") == NULL);
    }

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Edge cases: token-0 postfix noreturn, `{` boundary, `#define` boundary,
   * EOF without `;`, `(_Noreturn);`, non-fn `inline int v;`, NULL include_dirs,
   * unterminated `#include "`, and ISO C89 legacy `_Noreturn`. */
  {
    static const char *const k_edges[] = {
        "void f0_nr(void) _Noreturn;\n",
        "[[maybe_unused]] void mu0_nr(void) _Noreturn;\n",
        "void wrap_b(void) { void f_lb(void) _Noreturn; }\n",
        "#define E_M1 1\nvoid f_pp_nr(void) _Noreturn;\n",
        "_Noreturn int eof_var_no_semi",
        "(_Noreturn);\n",
        "inline int non_fn_inl_var;\n",
        "#include <stdio.h>\ninline int af_inc(int x) { return x; }\n"
        "#define AF_DEF 1\ninline int af_def(int x) { return x; }\n",
        "typedef int ty_len10_t;\ntypedef int ty_len13_type;\n"
        "double inline f_d6(void) { return 0.0; }\n"
        "unsigned inline f_u8(void) { return 0u; }\n"
        "ty_len10_t inline f_t10(void) { return 0; }\n"
        "ty_len13_type inline f_t13(void) { return 0; }\n",
        "#include \"unterm_inc\n#include \"c_low_ws3_st.h\"\n"
        "UNKNOWN_Q_WS3 inline int f_unq(int x) { return x; }\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edges) / sizeof(k_edges[0]); ei++) {
      cfg.include_dirs =
          (ei + 1 == sizeof(k_edges) / sizeof(k_edges[0])) ? inc_d : NULL;
      cfg.num_include_dirs = cfg.include_dirs ? 3u : 0u;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    {
      struct c_lowering_ctx_t lctx;
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = &cfg;
      lctx.is_msvc = 0;
      lctx.is_legacy_c89 = 1;
      lctx.is_iso_c89 = 1;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str("_Noreturn void f_l89(void);\n"), &tree));
      lctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&lctx));
      C_CDD_FREE(lctx.atomic_vars);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char k_flt_nr[] = "void fp1(void) [[noreturn]];\n"
                                   "void fp2(void) _Noreturn;\n"
                                   "__restrict__ char *rp_v;\n";
    static const char k_flt_hdr[] =
        "#include \"c_low_ws3_st.h\"\n"
        "WS3_HDR_STATIC inline int f_flt(int x) { return x; }\n";
    int fk;
    size_t m_i;
    for (m_i = 0; m_i < 2; m_i++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (m_i == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                      : CDD_TARGET_PROFILE_ISO_C99;
      for (fk = 1; fk <= 160; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_flt_nr), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_flt_nr), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 3;
    for (fk = 1; fk <= 260; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_flt_hdr), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 140; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_flt_hdr), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }

    for (fk = 1; fk <= 40; fk++) {
      struct c_lowering_ctx_t lctx;
      cdd_c_error_t frc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = &cfg;
      lctx.is_msvc = 1;
      lctx.is_legacy_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "_Noreturn __inline__ void leg_nr_fn(void) "
                                  "{}\n"),
                              &tree));
      lctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env));
      g_cdd_step_fail = fk;
      frc = c_lower_legacy_passes(&lctx);
      g_cdd_step_fail = 0;
      C_CDD_FREE(lctx.atomic_vars);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  remove("c_low_ws3_st.h");
  remove("c_low_ws3_cr.h");
  remove("c_low_ws3_bs.h");
  PASS();
}

/**
 * @brief Verifies Workstream 4 sections 6.1 through 6.4: inter-pass reparsing
 * after nested non-constant aggregate decomposition and multi-declarator comma
 * splitting, `-I` header `#define` macro types, syntactic `IDENT1 IDENT2` /
 * `IDENT1 * IDENT2` hoisting, label/`case`/`default` hoisting, `#if`/`#elif`/
 * `#else` guard coalescing, split-brace `#ifdef` functions, `const` array &
 * top-level pointer `const` stripping, and 1D/2D narrow/wide string-initialized
 * array hoisting + OOM/step fault injection.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_61_64_hoisting_const_and_str_arrays(void) {
  static const char k_hdr_b[] =
      "#include \"c_low_ws4_hdr_a.h\"\n"
      "#define _OBSTACK_CHUNK_SIZE_T size_t\n"
      "#define RE_TRANSLATE_TYPE unsigned char *\n"
      "#define STRUCT_INNER_PTR const struct Ws4In *\n"
      "#define NON_TYPE_STMT_MAC ws4_nop()\n"
      "#define HDR_DESIG_ENT(v) { .x = (v), .y = 1 }\n"
      "#define BAD_STAR_MAC *int\n"
      "#define DANGLING_TAG_MAC struct\n"
      "#define PUNCT_MAC int + 1\n";
  static const char k_hdr_a[] = "#include \"c_low_ws4_hdr_b.h\"\n"
                                "#include <c_low_ws4_hdr_b.h>\n"
                                "#define ALIAS_CHUNK_T _OBSTACK_CHUNK_SIZE_T\n";
  static const char *const k_ws4_chunks[] = {
      "#include \"c_low_ws4_hdr_a.h\"\n"
      "#include <nonexistent_ws4_hdr.h>\n"
      "struct Ws4In { int x; int y; };\n"
      "struct Ws4Out { struct Ws4In in; int z; };\n"
      "struct timespec_m { long sec; long nsec; };\n"
      "struct timeval_m { long sec; long usec; };\n"
      "typedef const char *cstr_td_t;\n"
      "enum Ws4E { WS4_EVAL = 2 };\n"
      "void ws4_nop(void);\n"
      "const struct Ws4In *ws4_find(const struct Ws4In *k);\n",
      "int ws4_fn1(int a, int b, const char *p0, const char *p1) {\n"
      "  char top_par[] = (\"top\");\n"
      "  char top_non_str[] = (1 ? \"x\" : \"y\");\n"
      "  const struct Ws4In k_cst = { 1, 2 }, k_mut = { a, b };\n"
      "  const struct Ws4Out o1 = { { a, b }, a + b };\n"
      "  const struct Ws4In k_ref = { a, b }, *found = ws4_find(&k_ref);\n"
      "  const char *const ptrs[2] = { p0, p1 };\n",
      "  struct Ws4Out o2 = { .in = (struct Ws4In){ a, b }, .z = 3 };\n"
      "  struct BlkIn { int u; };\n"
      "  typedef struct { struct BlkIn bi; int w; } BlkOutTd;\n"
      "  BlkOutTd const bo = { { a }, b };\n"
      "  return (int)top_par[0] + (int)top_non_str[0] + o1.z + bo.w +\n"
      "         (found != 0) + k_cst.x + k_mut.y + (ptrs[0] != 0) + o2.in.x;\n"
      "}\n",
      "int ws4_fn2(int a, int b, must *mp) {\n"
      "  ws4_nop();\n"
      "  RE_TRANSLATE_TYPE xlat = 0;\n"
      "  ALIAS_CHUNK_T csz = 16;\n"
      "  STRUCT_INNER_PTR sip = 0;\n"
      "  awk_value_t result;\n"
      "  awk_value_t const res_init = 1;\n"
      "  awk_value_t res_arr[2];\n"
      "  must *lmp = mp;\n"
      "  must *const cmp = mp;\n"
      "  a * b;\n"
      "  WS4_EVAL * a;\n"
      "  ws4_nop * 0;\n"
      "  NON_TYPE_STMT_MAC;\n",
      "  for (idx_t idx = 0; idx < 2; idx++) { a += (int)idx; }\n"
      "  for (must *it = mp; it != 0; it++) { b++; }\n"
      "  { ws4_nop(); }\n"
      "  xo_ssize_t rc_xo = 1;\n"
      "  if (a > 0)\n"
      "    ws4_nop();\n"
      "  uintmax_t um = 2;\n"
      "lbl_one:\n"
      "  int after_lbl_init = 1;\n"
      "lbl_two:\n"
      "  int after_lbl_uninit;\n"
      "  after_lbl_uninit = 2;\n"
      "lbl_three:\n"
      "  typedef int lbl_td_t;\n"
      "  lbl_td_t after_td = 3;\n",
      "  switch (a) {\n"
      "  case (1 ? 1 : 0):\n"
      "    int sw_a = 3;\n"
      "    b += sw_a;\n"
      "    break;\n"
      "  default:\n"
      "    int sw_b;\n"
      "    sw_b = 4;\n"
      "    b += sw_b;\n"
      "    break;\n"
      "  }\n"
      "  _Static_assert(sizeof(int) >= 2, \"int_ok\");\n"
      "  static_assert(sizeof(char) == 1);\n"
      "  (void)xlat; (void)csz; (void)sip; (void)result; (void)res_init;\n"
      "  (void)res_arr; (void)lmp; (void)cmp; (void)rc_xo; (void)um;\n"
      "  return a + b + after_lbl_init + after_lbl_uninit + after_td;\n"
      "}\n",
      "int ws4_fn3(int a, int b) {\n"
      "  int outer_i = 0;\n"
      "  ws4_nop();\n"
      "#ifdef HAVE_CLOCK_GETTIME\n"
      "  struct timespec_m the_time;\n"
      "  the_time.sec = a;\n"
      "  int g_coal = 1;\n"
      "  for (int mux_i = 0; mux_i < 1; mux_i++) { a += mux_i; }\n"
      "  for (int outer_i = 0; outer_i < 1; outer_i++) {\n"
      "    for (idx_t outer_i = 0; outer_i < 1; outer_i++) { b++; }\n"
      "  }\n"
      "#elif defined(HAVE_GETTIMEOFDAY)\n"
      "  struct timeval_m the_time;\n"
      "  the_time.usec = b;\n",
      "#else\n"
      "  long the_time = 0;\n"
      "  for (long mux_i = 0; mux_i < 1; mux_i++) { b += (int)mux_i; }\n"
      "#endif\n"
      "#ifdef EMPTY_IF_BR\n"
      "  ws4_nop();\n"
      "#elif defined(MID_EMPTY_ELIF)\n"
      "  ws4_nop();\n"
      "#else\n"
      "  int else_only_decl = 9;\n"
      "  a += else_only_decl;\n"
      "#endif\n",
      "#ifdef FOO_SP\n"
      "  if (a > 0) {\n"
      "#elif defined(BAR_SP)\n"
      "  if (b > 0) {\n"
      "#else\n"
      "  if (a == 0) {\n"
      "#endif\n"
      "    ws4_nop();\n"
      "    int in_sp = 5;\n"
      "    a += in_sp;\n"
      "  }\n"
      "  int after_sp = 6;\n"
      "  (void)outer_i; (void)g_coal; (void)the_time;\n"
      "  return a + b + after_sp;\n"
      "}\n",
      "int ws4_fn4(int n) {\n"
      "  while (n > 0) {\n"
      "    n--;\n"
      "    const unsigned long backlight_ioctls[3] = { 1UL, 2UL, 3UL };\n"
      "    unsigned char const dummy[4] = { 1, 2, 3, 4 };\n"
      "    __const int gc1[2] = { 1, 2 };\n"
      "    __const__ int gc2[2] = { 3, 4 };\n"
      "    const unsigned int table[2][4] = {\n"
      "      { 1, 2, 3, 4 }, { 5, 6, 7, 8 }\n"
      "    };\n"
      "    const char *argv_p[3] = { \"a\", \"b\", 0 };\n",
      "    const char *const names_cp[2] = { \"u\", \"v\" };\n"
      "    const char *const p_scalar = \"hi\";\n"
      "    char buf16[16] = \"\";\n"
      "    char buf4[4] = \"abcd\";\n"
      "    char tag[] = \"BSD\";\n"
      "    const char msg[] = \"hello\" \" \" \"world\\n\";\n"
      "    signed char esc[] = "
      "(\"a\\101\\x42\\u0043\\U00000044\\\n\\\r\nz\");\n"
      "    unsigned char br_s[] = { \"hi\", };\n"
      "    char empty_br[2] = { };\n",
      "    wchar_t ws[] = L\"hi\";\n"
      "    char16_t u16s[] = u\"ab\" u\"c\";\n"
      "    char32_t u32s[] = U\"xy\";\n"
      "    char u8s[] = u8\"ok\";\n"
      "    char names2d[2][8] = { \"foo\", \"bar\" };\n"
      "    cstr_td_t ptr_arr[] = { \"only_ptr\" };\n",
      "    if (backlight_ioctls[0] && dummy[0] && gc1[0] && gc2[0] &&\n"
      "        table[1][3] && argv_p[0] && names_cp[0] && p_scalar &&\n"
      "        buf16[15] == 0 && buf4[3] == 'd' && tag[2] == 'D' &&\n"
      "        msg[11] == '\\n' && esc[0] == 'a' && br_s[1] == 'i' &&\n"
      "        empty_br[0] == 0 && ws[0] && u16s[2] && u32s[1] && u8s[0] &&\n"
      "        names2d[1][0] == 'b' && ptr_arr[0]) {\n"
      "      buf16[0] = 'X';\n"
      "    }\n"
      "  }\n"
      "  return n;\n"
      "}\n"};
  char full_src[8192];
  size_t ci;
  size_t woff = 0;
  const char *inc_d[1];
  FILE *hf = NULL;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  hf = fopen("c_low_ws4_hdr_b.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_b), fwrite(k_hdr_b, 1, strlen(k_hdr_b), hf));
  ASSERT_EQ(0, fclose(hf));

  hf = fopen("c_low_ws4_hdr_a.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_a), fwrite(k_hdr_a, 1, strlen(k_hdr_a), hf));
  ASSERT_EQ(0, fclose(hf));

  for (ci = 0; ci < sizeof(k_ws4_chunks) / sizeof(k_ws4_chunks[0]); ci++) {
    size_t clen = strlen(k_ws4_chunks[ci]);
    ASSERT(woff + clen + 1 < sizeof(full_src));
    memcpy(full_src + woff, k_ws4_chunks[ci], clen);
    woff += clen;
  }
  full_src[woff] = '\0';

  inc_d[0] = ".";
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  cfg.include_dirs = inc_d;
  cfg.num_include_dirs = 1;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* 6.1 assertions: nested decomposition, const strip, dependent ordering */
  ASSERT(strstr(out, "o1.in.x = a;") != NULL);
  ASSERT(strstr(out, "o1.in.y = b;") != NULL);
  ASSERT(strstr(out, "bo.bi.u = a;") != NULL);
  ASSERT(strstr(out, "const struct Ws4In k_cst = { 1, 2 };") != NULL);
  {
    const char *p_kref = strstr(out, "k_ref.x = a;");
    const char *p_fnd = strstr(out, "found = ws4_find(&k_ref);");
    ASSERT(p_kref != NULL && p_fnd != NULL && p_kref < p_fnd);
  }
  ASSERT(strstr(out, "const char *ptrs[2]") != NULL);
  ASSERT(strstr(out, "const char *const ptrs") == NULL);

  /* 6.2 assertions: macro types, syntactic decls, labels, PP guards, split */
  ASSERT(strstr(out, "RE_TRANSLATE_TYPE xlat;") != NULL);
  ASSERT(strstr(out, "ALIAS_CHUNK_T csz;") != NULL);
  ASSERT(strstr(out, "awk_value_t result;") != NULL);
  ASSERT(strstr(out, "must *lmp;") != NULL);
  ASSERT(strstr(out, "const must *cmp;") == NULL);
  ASSERT(strstr(out, "must *cmp;") != NULL);
  ASSERT(strstr(out, "idx_t idx;") != NULL);
  ASSERT(strstr(out, "xo_ssize_t rc_xo;") != NULL);
  ASSERT(strstr(out, "uintmax_t um;") != NULL);
  ASSERT(strstr(out, "lbl_two:\n  ;") != NULL ||
         strstr(out, "lbl_two: ;") != NULL);
  ASSERT(strstr(out, "__cdd_for_mux_i") == NULL);
  ASSERT(strstr(out, "int after_sp;") != NULL);
  ASSERT(strstr(out, "int in_sp;") != NULL);

  /* 6.3 assertions: const array & pointer const stripping + 2D byte copy */
  ASSERT(strstr(out, "unsigned long backlight_ioctls[3];") != NULL);
  ASSERT(strstr(out, "const unsigned long backlight_ioctls") == NULL);
  ASSERT(strstr(out, "unsigned char dummy[4];") != NULL);
  ASSERT(strstr(out, "unsigned int table[2][4];") != NULL);
  ASSERT(strstr(out, "const char *argv_p[3];") != NULL);
  ASSERT(strstr(out, "const char *names_cp[2];") != NULL);
  ASSERT(strstr(out, "const char *p_scalar;") != NULL);
  ASSERT(strstr(out, "table[__cdd_k_") == NULL);

  /* 6.4 assertions: string array sizing, zero illegal array `=`, 2D copy */
  ASSERT(strstr(out, "char top_par[] = \"top\";") != NULL);
  ASSERT(strstr(out, "char tag[4];") != NULL);
  ASSERT(strstr(out, "char msg[13];") != NULL);
  ASSERT(strstr(out, "signed char esc[7];") != NULL);
  ASSERT(strstr(out, "unsigned char br_s[3];") != NULL);
  ASSERT(strstr(out, "wchar_t ws[3];") != NULL);
  ASSERT(strstr(out, "char16_t u16s[4];") != NULL);
  ASSERT(strstr(out, "char32_t u32s[3];") != NULL);
  ASSERT(strstr(out, "char u8s[3];") != NULL);
  ASSERT(strstr(out, "buf16 = \"\"") == NULL);
  ASSERT(strstr(out, "names2d[__cdd_k_") == NULL);
  ASSERT(strstr(out, "cstr_td_t ptr_arr[1];") != NULL);

  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Direct macro-type, include-hop, and edge-case branch coverage */
  {
    static const char *const k_hop_hdrs[7] = {
        "#include \"c_low_ws4_h1.h\"\n#include MACRO_H\n#include \"\"\n",
        "#include \"c_low_ws4_h2.h\"\n#include \"unterm\r\n",
        "#include \"c_low_ws4_h3.h\"\n#include \"unterm2\n",
        "#include \"c_low_ws4_h4.h\"\n",
        "#include \"c_low_ws4_h5.h\"\n",
        "#include \"c_low_ws4_h6.h\"\n",
        "#include \"c_low_ws4_h0.h\"\n#define WS4_HOP6_TY int\n"};
    static const char k_mac_e1[] =
        "#include \"c_low_ws4_h0.h\"\n"
        "#include \""
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.h"
        "\"\n"
        "#define M_D0 M_D1\n"
        "#define M_D1 M_D2\n"
        "#define M_D2 M_D3\n"
        "#define M_D3 M_D4\n"
        "#define M_D4 int\n"
        "#define M_EMPTY\n"
        "#define M_STAR_BAD *int\n"
        "#define M_TAG_STAR struct *\n"
        "#define M_WORD_TAG_STAR const struct *\n";
    static const char k_mac_e2[] =
        "#define M_TAG_END union\n"
        "#define M_WORD_TAG_END const struct\n"
        "#define M_TAB_TY unsigned\tint\n"
        "#define M_PUNCT int +\n"
        "#define M_FUNC(x) int\n"
        "#define M_STRUCT_OK struct Ws4EdgeS *\n"
        "#define M_OUT_AGG struct Ws4EdgeS\n"
        "#define M_LONG_W "
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\n"
        "enum Ws4EdgeE { WS4_EE0 = 1 };\n"
        "#define M_ENUM_TY enum Ws4EdgeE\n"
        "typedef int u32;\n"
        "#define M_U32 u32\n";
    static const char k_mac_e3[] =
        "struct Ws4EdgeS { int v; int w; };\n"
        "typedef struct Ws4EdgeS Ws4EdgeTd;\n"
        "#define M_TD_OK const Ws4EdgeTd *\n"
        "int f_m_edges(int x, const char *p0, const char *p1) {\n"
        "  char top_p1[] = (\"a\"), top_p2[] = (\"b\");\n"
        "  char top_ns[] = (p0[0]);\n"
        "  struct Ws4EdgeS kz0 = { .v = 0 }, kz1 = { x, 1 };\n"
        "  const int ca1[2] = { x, 1 }, *const cap2[2] = { p0, p1 };\n"
        "  M_OUT_AGG mo = { x, 2 };\n"
        "  Ws4EdgeTd __const eo1 = { x, 3 };\n"
        "  Ws4EdgeTd __const__ eo2 = { x, 4 };\n";
    static const char k_mac_e4[] =
        "  x++;\n"
        "#undef\n"
        "#define BLK_ALIAS M_ENUM_TY\n"
        "#define BLK_FN_A M_FUNC\n"
        "#define BLK_SELF_F(z) int\n"
        "#define BLK_USE_F BLK_SELF_F\n"
        "  BLK_ALIAS ba = WS4_EE0;\n"
        "  BLK_FN_A(1) bf = 0; BLK_USE_F(1) bf2 = 0;\n"
        "  M_TAB_TY tu = 1; M_U32 u3v = 2;\n"
        "  M_STRUCT_OK p1s = 0; M_TD_OK p2s = 0;\n"
        "  M_D0(x); M_EMPTY; M_STAR_BAD; M_TAG_STAR; M_WORD_TAG_STAR;\n"
        "  M_TAG_END; M_WORD_TAG_END; M_LONG_W; M_PUNCT 1; M_FUNC(1) y = 2;\n";
    static const char k_mac_e5[] =
        "  must **mpp = 0; must *mp1, *mp2; must *mp3; must *mpa[2];\n"
        "  must *(not_id2); awk_value_t av1, av2;\n"
        "  int ma = 1, mt[2][2] = { { 1, 2 }, { 3, 4 } };\n"
        "  char p_expr = (\"a\")[0];\n"
        "  char b_expr[2] = { \"a\"[0], 0 };\n"
        "  char s_oct1[] = \"\\1\\12\\x41g\\u041\\U000041\\r9\";\n"
        "  switch (x) { case 1 ? 2 : 3: x++; break; default: ; }\n";
    static const char k_mac_e6[] =
        "#ifdef FOO_SP2\n  if (x > 0) { ws4_nop();\n#else\n  if (x < 0) "
        "{\n#endif\n"
        "    int sp2_v = 1; x += sp2_v; }\n"
        "  (void)top_p1; (void)top_p2; (void)top_ns; (void)kz0; (void)kz1;\n"
        "  (void)ca1; (void)cap2; (void)mo; (void)eo1; (void)eo2; (void)ba;\n"
        "  (void)bf; (void)bf2; (void)tu; (void)u3v; (void)p1s; (void)p2s;\n"
        "  (void)y; (void)mpp; (void)mp1; (void)mp2; (void)mp3; (void)mpa;\n"
        "  (void)av1; (void)av2; (void)ma; (void)mt; (void)p_expr;\n"
        "  (void)b_expr; (void)s_oct1;\n"
        "  return x;\n}\n";
    char mac_edges[4096];
    const char *inc_mix[2];
    cdd_transform_config_t cfg_sdir;
    int hi;
    for (hi = 0; hi < 7; hi++) {
      char hnm[32];
      CDD_SNPRINTF(hnm, sizeof(hnm), "c_low_ws4_h%d.h", hi);
      hf = fopen(hnm, "wb");
      ASSERT(hf != NULL);
      ASSERT_EQ(strlen(k_hop_hdrs[hi]),
                fwrite(k_hop_hdrs[hi], 1, strlen(k_hop_hdrs[hi]), hf));
      ASSERT_EQ(0, fclose(hf));
    }
    CDD_SNPRINTF(mac_edges, sizeof(mac_edges), "%s%s%s%s%s%s", k_mac_e1,
                 k_mac_e2, k_mac_e3, k_mac_e4, k_mac_e5, k_mac_e6);
    inc_mix[0] = "";
    inc_mix[1] = ".";
    memset(&cfg_sdir, 0, sizeof(cfg_sdir));
    cfg_sdir.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg_sdir.target_c89 = 1;
    cfg_sdir.include_dirs = inc_mix;
    cfg_sdir.num_include_dirs = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Also exercise `tree->source_dir != NULL`, `""`, and `NULL` cfg */
    memset(&cfg_sdir, 0, sizeof(cfg_sdir));
    cfg_sdir.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg_sdir.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = ".";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg_sdir.include_dirs = inc_mix;
    cfg_sdir.num_include_dirs = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg_sdir.num_include_dirs = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Exercise `unterm_eof` inside `c_lower_legacy_passes` with source_dir */
    {
      struct c_lowering_ctx_t nctx;
      memset(&nctx, 0, sizeof(nctx));
      memset(&cfg_sdir, 0, sizeof(cfg_sdir));
      cfg_sdir.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg_sdir.target_c89 = 1;
      nctx.config = &cfg_sdir;
      nctx.is_legacy_c89 = 1;
      nctx.is_iso_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "#include \"c_low_ws4_h0.h\"\n"
                                                 "#include \"unterm_eof"),
                                             &tree));
      tree->source_dir = ".";
      nctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &nctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&nctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(nctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Malformed/truncated syntactic decl heads, deep PP stacks, and edges */
    {
      static const char *const k_trunc_ws4[] = {
          "void f(void) { for (must *; 0; ) {} }",
          "void f(void) { for (must const; 0; ) {} }",
          "void f(void) { default; }",
          "void f(void) { default }",
          "void f(void) { case 1 }",
          "void f(int *a) { switch (a[0]) { case a[0]: case ): a[0]++; } }",
          "void f(int x) { x++; { int y; } }",
          "void f(int x) { x++; if (x) { int y; } }",
          "void f(int x) { x++; do { int y; } }",
          "void f(int x) { x++; typedef struct { int a; } LocTd; LocTd z; }",
          "void f(int x) { x++; int : 0; must *mp_fn(void); }",
          "void f(void) { char p[] = (\"a\" + (1, 2)); char q[] = (\"a\") + 1; "
          "}",
          "void f(int x) { x++; char e1[] = ; int u1[] = x; int u2[] = { }; }",
          "void f(int x) { x++;\n#else\n int s = 1;\n#endif\n }",
          "void f(int x) {\n"
          "#if 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n"
          "#elif 1\n#elif 1\n int b9 = x;\n#endif\n }",
          "void f(int x) {\n"
          "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n"
          "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#elif 1\n"
          "  { for (int b17 = 0; b17 < x; b17++) {\n"
          "#if 1\n    for (int d18 = 0; d18 < x; d18++) {}\n#endif\n  } }\n"
          "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
          "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
          "#endif\n}",
          "void f(int x) {\n"
          "#ifdef A\n  for (int sb = 0; sb < x; sb++) {}\n"
          "  for (int sb = 0; sb < x; sb++) {}\n#endif\n"
          "#ifndef B\n  for (int gb = 0; gb < x; gb++) {}\n#endif\n"
          "#ifdef C\n  for (int gb = 0; gb < x; gb++) {}\n#endif\n"
          "  int ci = 0;\n#else\n#endif\n"
          "  for (int ci = 0; ci < x; ci++) { for (int no_s) {} for (ci) {} "
          "}\n}",
          "void f(int x) {\n"
          "#ifdef SPO\n  if (x > 0) {\n#ifdef SPI\n#endif\n"
          "#else\n  if (x < 0) {\n#pragma pack()\n#endif\n"
          "#ifdef POST_SP\n    int pv = 1;\n#endif\n    x++; int v = 1; }\n}",
          "#include \"c_low_ws4_hdr_b.h\"\n"
          "struct Ws4In { int x; int y; };\n"
          "enum { ws4_low_e = 5 };\n"
          "typedef int my_cast_td_t;\n"
          "static const struct Ws4In g_htab[] = { HDR_DESIG_ENT(2) };\n"
          "void f(void) { struct Ws4In c = { (my_cast_td_t)ws4_low_e, 2 }; "
          "(void)c; (void)g_htab; }",
          "struct Ws4Tmp { int a; };\n"
          "struct Ws4OnlyIn { struct Ws4Tmp in; };\n"
          "void f(int x, const char *p0, const char *p1) {\n"
          "  [[maybe_unused]] const struct Ws4Tmp w0 = { 1 }, w1 = { x };\n"
          "  struct Ws4OnlyIn dz0 = { { 0 }, x }, dz1 = { { x } };\n"
          "  const char *const cp0[2] = { \"a\", \"b\" }, *const cp1[2] = { "
          "p0, p1 };\n"
          "  (void)w0; (void)w1; (void)dz0; (void)dz1; (void)cp0; "
          "(void)cp1;\n}",
          "void f(void) { int u = (union UnkExtU){ 1 }.k + (struct UnkExtS){ 1 "
          "}.k; (void)u; }",
          "void f(int x) {\n"
          "  x++;\n"
          "  char p2[] = (\"a\") + 0; char p3[] = (\"a\") + (\"b\");\n"
          "  char sw[] = \"a\" inline \"b\";\n"
          "  char sl[] = L \"b\"; char sx[] = xx\"b\";\n"
          "  char s1c[] = x\"b\"; char s3c[] = xyz\"b\";\n"
          "  char se0[] = \"a\\\"\"; char se1[] = \"a\\0!\";\n"
          "  char se2[] = \"a\\09\"; char se3[] = \"a\\777\";\n"
          "  char se4[] = \"a\\u04g\"; char se5[] = \"a\\\r\";\n"
          "  char se6[] = \"a\\\rx\"; char se7[] = \"a\\7\";\n"
          "  char se8[] = \"a\\x41\"; char se9[] = \"a\\u004\";\n}",
          "#define M_FN_AGG(a) a\n#define M_EMP_AGG\n"
          "void f(int x) { int a = (const M_FN_AGG){ x }; int b = (const "
          "M_EMP_AGG){ x }; (void)a; (void)b; }",
          "void f(void) {\nint x = 1;\nx++;\n"
          "#ifdef "
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
          "int y = 2;\n#endif\n}"};
      size_t ti;
      cdd_transform_config_t cfg_iso;
      memset(&cfg_iso, 0, sizeof(cfg_iso));
      cfg_iso.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg_iso.target_c89 = 1;
      cfg_iso.include_dirs = inc_d;
      cfg_iso.num_include_dirs = 1;
      for (ti = 0; ti < sizeof(k_trunc_ws4) / sizeof(k_trunc_ws4[0]); ti++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_ws4[ti]), &tree));
        if (ti >= 6 && ti <= 8 && tree->base_tokens->size >= 4) {
          tree->base_tokens->tokens[tree->base_tokens->size - 2].kind =
              CDD_TOKEN_SEMICOLON;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_iso));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

#ifdef CDD_BUILD_TESTS
    /* Compact header-free + subdir-header micro-snippet fault sweeps hitting
       every error check in `c_lower_legacy_passes`! */
    {
      static const char *const k_micro_faults[] = {
          "#include \"c_low_ws4_sub/sub.h\"\nint g_hdr_only;\n",
          "struct FsS { int a; };\n"
          "void fm_sp1(int a) { const struct FsS k0 = { 1 }, k1 = { a }; "
          "(void)k0; (void)k1; }\n",
          "struct FsS { int a; };\n"
          "void fm_sp2(int a) { struct FsS k0 = { a }, k1 = { 1 }; (void)k0; "
          "(void)k1; }\n",
          "void fm_sa(void) { _Static_assert(1, \"ok\"); }\n",
          "#define ALIAS_M0 size_t\n"
          "#define LOC_M1 ALIAS_M0\n"
          "struct FsS { int a; int b; };\n"
          "int fm1(int a, int b) {\n"
          "  const int ar0[2] = { a, b }, ar1[2] = { 1, 2 };\n"
          "  struct FsS clv = { .a = (struct FsS){ a, b }.a, .b = 1 };\n"
          "  return ar0[0] + ar1[0] + clv.a;\n}\n",
          "#define RE_XLAT_M unsigned char *\n"
          "int fm2(int a, must *mp) {\n"
          "  char top_par[] = (\"tp\");\n"
          "  int i = 0;\n"
          "  a += i;\n"
          "#define IN_BLK_TY RE_XLAT_M\n"
          "  IN_BLK_TY x = 0;\n"
          "  must * const * pp = 0;\n"
          "  awk_value_t const v = 1;\n"
          "#ifdef G_FOR\n  for (int gi = 0; gi < 1; gi++) {}\n#endif\n"
          "  for (int i = 0; i < 1; i++) { for (idx_t i = 0; i < 1; i++) {} }\n"
          "  int\n#ifdef PP_D\n#endif\n  ppv = 1;\n"
          "#ifdef PP_TD\n  typedef int my_td_t;\n#endif\n"
          "  return (int)top_par[0] + a + (x != 0) + (pp != 0) + (int)v + "
          "ppv;\n}\n",
          "int fm3(int n) {\n"
          "  n++;\n"
          "  char eb[2] = { };\n"
          "  char eb_c[2] = { , };\n"
          "  char s1[] = { \"hi\", };\n"
          "  char s2[] = ((\"ab\"));\n"
          "  wchar_t s3[] = L\"a\" L\"b\";\n"
          "  char s4[] = \"u\" \"v\";\n"
          "  char32_t s5[] = U\"a\";\n"
          "  char s6[] = u8\"a\";\n"
          "  char s7[] = xy\"a\";\n"
          "  return n + eb[0] + eb_c[0] + s1[0] + s2[0] + (int)s3[0] + s4[0] "
          "+\n"
          "         (int)s5[0] + s6[0] + s7[0];\n}\n"};
      size_t fsi;
      cdd_transform_config_t cfg_noinc;
      ASSERT_EQ(CDD_C_SUCCESS, makedirs("c_low_ws4_sub"));
      hf = fopen("c_low_ws4_sub/sub.h", "wb");
      ASSERT(hf != NULL);
      ASSERT_EQ(strlen(k_hdr_b), fwrite(k_hdr_b, 1, strlen(k_hdr_b), hf));
      ASSERT_EQ(0, fclose(hf));
      memset(&cfg_noinc, 0, sizeof(cfg_noinc));
      cfg_noinc.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg_noinc.target_c89 = 1;
      for (fsi = 0; fsi < sizeof(k_micro_faults) / sizeof(k_micro_faults[0]);
           fsi++) {
        const cdd_transform_config_t *use_fcfg = (fsi == 0) ? &cfg : &cfg_noinc;
        int fk;
        for (fk = 1; fk <= 4000; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_cdd_step_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 800; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_malloc_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_malloc_fail;
          g_gnu_malloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_replace_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_bld_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_bld_fail;
          g_gnu_bld_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_cdd_alloc_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
      remove("c_low_ws4_sub/sub.h");
      ASSERT_EQ(0, rmdir("c_low_ws4_sub"));
    }
#endif
    for (hi = 0; hi < 7; hi++) {
      char hnm[32];
      CDD_SNPRINTF(hnm, sizeof(hnm), "c_low_ws4_h%d.h", hi);
      remove(hnm);
    }
  }

  remove("c_low_ws4_hdr_a.h");
  remove("c_low_ws4_hdr_b.h");
  PASS();
}

/**
 * @brief Verifies Workstream 4 section 6.5: external unparsed struct typedef
 * compound literals (`ZSTD_outBuffer`, `ZSTD_inBuffer`, arbitrary unparsed
 * typedefs), macro-wrapped `LITERAL(Type){...}`, nested/lvalue/address-of/
 * `return` and array compound literals, multi-line `#define` compound-literal
 * helpers (`LZMA_NEXT_CODER_INIT`) and call-site expansions, static/local
 * `[TOK - FIRST] = val` and `[LO ... HI] = val` array designators, `#ifdef`
 * conditional struct field designators (`dash` `struct output`), and `{}`
 * lowering across all target profiles.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_65_compound_literals_and_desig_inits(void) {
  static const char k_hdr_65[] =
      "struct HdrFwd65 {\n#ifdef NO_SUCH_H65\n  int a;\n#endif\n};\n"
      "#define HDR_PAIR_CL (struct Pair65){ .x = 7, .y = 8 }\n"
      "#define HDR_OFF_65 (10 - 7)\n";
  static const char *const k_chunks_65[] = {
      "#include \"c_low_ws4_65.h\"\n"
      "#define LITERAL_65(T) (T)\n"
      "#define EMPTY_MAC_65\n"
      "#define EARLY_LATE_CL (struct Late65){ .a = 9 }\n"
      "enum Tok65 { TOK_FIRST_65 = 100, TOK_ADD_65 = 103, TOK_SUB_65 = 105 };\n"
      "struct Pair65 { int x; int y; };\n"
      "struct Late65 { int a; };\n"
      "struct OuterCL65 { struct Pair65 *p; int v; };\n",

      "typedef struct { void *coder; int init; long id; } lzma_next_coder65;\n"
      "#define LZMA_NEXT_CODER_INIT65 \\\n"
      "  (lzma_next_coder65){ \\\n"
      "    .coder = 0, /* comment */ \\\n"
      "    .init = 0, \\\n"
      "    .id = -1 \\\n"
      "  }\n"
      "#define LZMA_ZERO_INIT65 (lzma_next_coder65){ 0 }\n"
      "#define SCALAR_CL_MAC65 (int){ 12 }\n"
      "#define SCALAR_EMPTY_MAC65 (int){}\n",

      "#define MAKE_PAIR65(u, v) ((struct Pair65){ .x = (u), .y = (v) })\n"
      "#define MAKE_PAIR_POS65(u, v) (struct Pair65){ (u), (v) }\n"
      "#define MAKE_POLY65(u) (struct Pair65){ .x = (u) + 1, .y = 2 }\n"
      "#define MAKE_ARR_CL65(u) (const int[]){ (u), 9 }\n"
      "typedef union { int u0; long u1; } Uni65;\n"
      "#define MAKE_UNI65(u) (Uni65){ .u0 = (u) }\n"
      "#define MAKE_UNI_POS65(u) (Uni65){ (u) }\n",

      "#define DEF_ACTIVE_65 1\n"
      "struct dash_out65 {\n"
      "#ifdef USE_GLIBC_STDIO_65\n"
      "  void *stream;\n"
      "#else\n"
      "  char *nextc;\n"
      "  char *end;\n"
      "#ifndef DEF_ACTIVE_65\n"
      "  int dead_f;\n"
      "#else\n"
      "  char buf_inline[4];\n"
      "#endif\n"
      "#if 0\n"
      "  int dead_zero;\n"
      "#endif\n"
      "#if 1\n"
      "  int fd, flags;\n"
      "#endif\n"
      "#endif\n"
      "};\n",

      "struct dash_out65 g_dout65 = { .end = 0, .fd = 1, .flags = 2 };\n"
      "struct HdrFwd65 *g_hfp65;\n"
      "static struct Pair65 g_byval1 = (struct Pair65){ .y = 9, .x = 8 };\n"
      "static struct Pair65 g_byval2 = ((struct Pair65){ .y = 4, .x = 3 });\n"
      "static lzma_next_coder65 g_lz65 = LZMA_NEXT_CODER_INIT65;\n"
      "static struct Pair65 g_mp65 = MAKE_PAIR65(11, 22);\n"
      "static const int g_ops65[] = {\n"
      "  [TOK_ADD_65 - TOK_FIRST_65] = 42,\n"
      "  [TOK_SUB_65 - TOK_FIRST_65] = 99,\n"
      "  [0 ... 1] = 7,\n"
      "  [HDR_OFF_65 + 3] = 55\n"
      "};\n",

      "static const struct Pair65 g_rng_st65[] = {\n"
      "  [1 ... 2] = { .y = 6, .x = 5 }\n"
      "};\n"
      "static const int g_exprs65[] = {\n"
      "  [(+1 + 0x2 + 010 + 0b11 - 4) * 2 / 2 % 9] = 1,\n"
      "  [(1 << 2) | (8 >> 1) ^ 1 & 3] = 2,\n"
      "  [((1 < 2) + (2 <= 2) + (3 > 2) + (3 >= 3) + (1 == 1) + (1 != 2))] = "
      "3,\n"
      "  [(true && !false) ? ('b' - 'a' + '\\n' - 10 + '\\r' - 13 + '\\t' - 9 +"
      " '\\x01' + '\\01' + '\\\\' - '\\\\') : 0] = 4,\n"
      "  [(0 ? (1 + 2) : (1 || unknown_sym)) + (0 && unknown_sym)] = 5\n"
      "};\n",

      "void other_scope_fn65(void) { int ExtOtherScope65 = 1; "
      "(void)ExtOtherScope65; }\n"
      "struct Pair65 ws4_65_ret_fn(int a, int b) {\n"
      "  return (struct Pair65){ .y = b, .x = a };\n"
      "}\n"
      "int ws4_65_main(void *a, unsigned long b, char *s1, char *s2) {\n"
      "  ZSTD_outBuffer zob;\n"
      "  ZSTD_inBuffer zib;\n"
      "  UnparsedExt65 u1, u2;\n"
      "  ExtOtherScope65 u3;\n"
      "  lzma_next_coder65 lz;\n",

      "  struct OuterCL65 ocl;\n"
      "  struct Pair65 *pp;\n"
      "  const int *cip;\n"
      "  int const *icp;\n"
      "  char **cpp;\n"
      "  const char **ccpp;\n"
      "  int rng_loc[] = { [1 ... 3] = (int)b, [TOK_ADD_65 - TOK_FIRST_65] = "
      "4 };\n"
      "  struct Pair65 rng_st_loc[] = { [0 ... 1] = { (int)b, 2 }, "
      "[2 ... 3] = { 0 }, [0 ... 1].x = 9 };\n"
      "  static struct Pair65 st_loc = (struct Pair65){ .y = 2, .x = 1 };\n"
      "  static struct Pair65 s_mp65 = MAKE_PAIR65(1, 2);\n"
      "  struct Late65 lt_v;\n",

      "  zob = (ZSTD_outBuffer){ a, b, 0 };\n"
      "  zib = (ZSTD_inBuffer){ a, b, 0 };\n"
      "  u1 = (UnparsedExt65){ (int)b, 2 };\n"
      "  u2 = (UnparsedExt65){ .k = (int)b };\n"
      "  u3 = (ExtOtherScope65){ (int)b, 1 };\n"
      "  lz = LZMA_NEXT_CODER_INIT65;\n"
      "  lz = LZMA_ZERO_INIT65;\n"
      "  lt_v = EARLY_LATE_CL;\n"
      "  ocl = (struct OuterCL65){ .p = &(struct Pair65){ (int)b, 5 }, .v = "
      "LITERAL_65(struct Pair65 const){ 1, 2 }.x };\n",

      "  pp = &MAKE_PAIR65((int)b, 7);\n"
      "  pp = &(struct Pair65){ (int)b, 8 };\n"
      "  cip = (const int[]){ 1, 2, 3 };\n"
      "  icp = (int const[]){ [1 ... 2] = (int)b };\n"
      "  cpp = (char *[]){ s1, s2, 0 };\n"
      "  ccpp = (const char *const[]){ \"u\", \"v\" };\n"
      "  if (UNDECL_FLAG_65) {}\n",

      "  return ((struct Pair65){ (int)b, 3 }).x + MAKE_PAIR_POS65(1, 2).y +\n"
      "         MAKE_POLY65((int)b).x + MAKE_ARR_CL65((int)b)[0] + HDR_PAIR_CL"
      ".x + SCALAR_CL_MAC65 + SCALAR_EMPTY_MAC65 + MAKE_UNI65(1).u0 +\n"
      "         MAKE_UNI_POS65(2).u0 + cip[0] + icp[1] + (cpp[0] != 0) +\n"
      "         (ccpp[0] != 0) + rng_loc[2] + rng_st_loc[1].x + st_loc.x +\n"
      "         s_mp65.x + (int)zob.size + (int)zib.size + ocl.p->x + lt_v.a +"
      " (u1, u2, u3, lz, pp != 0, &(struct HdrFwd65){ .a = 1 } != g_hfp65);\n"
      "}\n"};
  FILE *hf;
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci;
  const char *inc_d[1] = {"."};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  int prof_i;

  hf = fopen("c_low_ws4_65.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_65), fwrite(k_hdr_65, 1, strlen(k_hdr_65), hf));
  ASSERT_EQ(0, fclose(hf));

  for (ci = 0; ci < sizeof(k_chunks_65) / sizeof(k_chunks_65[0]); ci++)
    total_len += strlen(k_chunks_65[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_65) / sizeof(k_chunks_65[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_65[ci]);

  for (prof_i = 0; prof_i < 2; prof_i++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile =
        (prof_i == 0) ? CDD_TARGET_PROFILE_WATCOM : CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 1;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 1. Multi-line `#define LZMA_NEXT_CODER_INIT65` helper synthesized */
    ASSERT(strstr(out, "__cdd_cl_fn_LZMA_NEXT_CODER_INIT65(void)") != NULL);
    ASSERT(strstr(out, "__cdd_cl_fn_MAKE_PAIR65(int u, int v)") != NULL);
    /* 2. `ZSTD_outBuffer` & `ZSTD_inBuffer` decomposed member-by-member */
    ASSERT(strstr(out, ".dst = a;") != NULL);
    ASSERT(strstr(out, ".src = a;") != NULL);
    ASSERT(strstr(out, ".size = b;") != NULL);
    /* 3. Static `[TOK_ADD_65 - TOK_FIRST_65] = 42` & `[0 ... 1] = 7` lowered */
    ASSERT(strstr(out, "{ 7, 7, 0, 42, 0, 99, 55 }") != NULL);
    /* 4. Conditional `#ifdef` `struct dash_out65` lowered positionally */
    ASSERT(strstr(out, "g_dout65 = { 0, 0, 0, 1, 2 }") != NULL);
    /* 5. File-scope & `static` by-value `(struct Pair65){...}` unwrapped */
    ASSERT(strstr(out, "g_byval1 = { 8, 9 }") != NULL);
    ASSERT(strstr(out, "g_byval2 = { 3, 4 }") != NULL);
    /* 6. Pointee `const` preserved on `const char *const[]` -> `const char *`
     */
    ASSERT(strstr(out, "const char * __cdd_cl_") != NULL ||
           strstr(out, "const char *__cdd_cl_") != NULL);
    /* 7. `if (UNDECL_FLAG_65) {}` preserved untouched */
    ASSERT(strstr(out, "if (UNDECL_FLAG_65) {}") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
  free(src_buf);
  src_buf = NULL;

  /* Bullet 5: Empty `{}` initializer lowering across ALL target profiles */
  {
    static const char k_empty_br[] = "struct EIn { int a; };\n"
                                     "struct EOut { struct EIn in; int b; };\n"
                                     "struct EIn g_eb1 = {};\n"
                                     "struct EOut g_eb2 = { {}, {} };\n"
                                     "struct EIn g_eb3 = (struct EIn){};\n"
                                     "void empty_fn(void) {}\n"
                                     "int test_eb(int x) {\n"
                                     "  mbstate_t mbst = {};\n"
                                     "  struct EOut eo = { {}, {} };\n"
                                     "  mbst = (mbstate_t){};\n"
                                     "  if (x) {}\n"
                                     "  while (0) {}\n"
                                     "  for (; 0; ) {}\n"
                                     "  switch (x) { default: break; }\n"
                                     "  switch (x) {}\n"
                                     "  return eo.b + (int)sizeof(mbst);\n"
                                     "}\n";
    static const cdd_target_msvc_profile_t k_profs[] = {
        CDD_TARGET_PROFILE_DEFAULT,     CDD_TARGET_PROFILE_MSVC_MODERN,
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89,     CDD_TARGET_PROFILE_ISO_C99,
        CDD_TARGET_PROFILE_ISO_C11};
    size_t pi;
    for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_empty_br), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "= {}") == NULL);
      ASSERT(strstr(out, "{ {}") == NULL);
      ASSERT(strstr(out, "void empty_fn(void) {}") != NULL);
      ASSERT(strstr(out, "if (x) {}") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* Edge-case branch exercisers for `c_low_eval_const_int_expr`, negative /
     invalid array designators, macro CL edge shapes, and scope filtering */
  {
    static const char *const k_edge_65[] = {
        /* Division/modulo by zero, out-of-bounds shift, float, call, bad
           ternary, trailing tokens, dynamic local array index */
        "int foo65(int);\n"
        "#define EMP_M65\n"
        "#define FN_M65(a) (a)\n"
        "static int b1[] = { [1 / 0] = 1, [1 % 0] = 1, [1 + foo65(1)] = 1 };\n"
        "static int b2[] = { [(1 << 70) + (1 << -1) + (8 >> -1)] = 1 };\n"
        "static int b3[] = { [1.5] = 1, [foo65(1)] = 1, [3 ... 1] = 1 };\n",

        "int foo65(int);\n"
        "#define EMP_M65\n"
        "#define FN_M65(a) (a)\n"
        "static int b4[] = { [1 2] = 1, [1 ? 2] = 1, [1 ? 2 3] = 1 };\n"
        "static int b5[] = { [0 ? 2] = 1, [(1 + 2)] = 1, [] = 1, [1] };\n"
        "static int b6[] = { [EMP_M65] = 1, [FN_M65] = 1 };\n"
        "static int b7[] = { [foo65(1) ... 2] = 1, [0 ... foo65(1)] = 1,\n"
        "                    [-1 ... 1] = 1, [(1 ? (1 || 2) : 3)] = 1 };\n",

        /* Short-circuit skip over nested parens, brackets, ternaries, and
           lower-precedence operators + local macro in constant expr */
        "#define REC_M0 1\n"
        "#define REC_M1 (REC_M0 + 1)\n"
        "#define BAD_BODY_M +\n"
        "int fn_sc65a(int v, int arr_p[4]) {\n"
        "#define LOC_IDX_65 2\n"
        "  int loc_a[] = {\n"
        "    [0 ? (arr_p[0] + (1 ? 2 : 3)) : (1 || (arr_p[1] + 2) | 4)] = 1,\n"
        "    [1 ? (0 && (v ? 1 : 2) & 3) : (v + 1)] = 2,\n"
        "    [LOC_IDX_65 + REC_M1 + ('\\0' + '\\'' - '\\'' + '\\0z')] = 3,\n"
        "    [BAD_BODY_M] = 4, [v] = 5\n"
        "  };\n"
        "  return loc_a[0];\n"
        "}\n",

        "enum ESc65 { ESC_V = 2 };\n"
        "int fn_sc65b(int v) {\n"
        "  int x0 = (v ? (UnkColon65){ 0 } : (UnkColon65){ 1 }, 0);\n"
        "  int (*p1) = (v){ 1 };\n"
        "  int (*p2) = (ESC_V){ 1 };\n"
        "  int (*p3) = (fn_sc65b){ 1 };\n"
        "  int *p4 = (void){ 1 };\n"
        "  int x1 = (UnkArr65[2]){ 1, 2 }[0];\n"
        "  int x2 = (UnkTd65 * const){ 0 } != 0;\n"
        "  int x3 = (const UnkTd65 + 1){ 0 };\n"
        "  (UnkColon65){ 0 } = (UnkColon65){ 1 };\n"
        "  return (p1 != 0) + (p2 != 0) + (p3 != 0) + (p4 != 0) +\n"
        "         x0 + x1 + x2 + x3;\n"
        "}\n",

        /* Macro CL edge forms: variadic, non-CL parens, semicolon body, void
           cast, array field param, uncalled func macro */
        "struct ArrFld65 { int a[2]; };\n"
        "#define VAR_CL65(...) (struct ArrFld65){ 0 }\n"
        "#define EMPTY_PAR_65 (){ 0 }\n"
        "#define NOT_CL1_65 (1 + 2)\n"
        "#define NOT_CL2_65 (int)(1)\n"
        "#define NOT_CL3_65 (int){ 1; }\n"
        "#define NOT_CL4_65 (void){ 0 }\n"
        "#define NOT_CL5_65 (int){ 0 } + 1\n"
        "#define NOT_TY_CL65 (1 + 2){ 0 }\n"
        "#define NOT_TY2_CL65 (UnkExt65 + 1){ 0 }\n"
        "#define CST_UNK_CL65 (const UnkExt65){ 0 }\n",

        "struct ArrFld65b { int a[2]; };\n"
        "#define EXT_PTR_CL65 (UnkExt65 * const){ 0 }\n"
        "#define EXT_ARR_CL65 (UnkExt65[2]){ 0 }\n"
        "#define ARR_FLD_CL65(x) (struct ArrFld65b){ .a = (x) }\n"
        "#define UNCALLED_FCL65(x) (UnkExt65){ (x) }\n"
        "#define STR_CL65(x) (UnkExt65){ #x }\n"
        "int use_edge_m65(void) {\n"
        "  int u = UNCALLED_FCL65;\n"
        "  int w = UNCALLED_FCL65(1, 2);\n"
        "  int s = STR_CL65(1);\n"
        "  return (EXT_PTR_CL65 != 0) + (EXT_ARR_CL65[0], u + w + s);\n"
        "}\n",

        "struct PairE65 { int x; int y; };\n"
        "typedef union { int u0; long u1; } UniE65;\n"
        "typedef int MyInt65;\n"
        "struct EmptyS65 { int : 4; };\n"
        "#define TAB_CL65 \\\n\t(const struct PairE65){ .x = 1, .y = 2 }\n"
        "#define BAD_F_CL65(u) (struct PairE65){ .missing = (u) }\n"
        "#define EMPTY_VAL_CL65(u) (struct PairE65){ .x = }\n"
        "#define TWO_UNI65(u) (UniE65){ (u), 0 }\n"
        "#define MANY17_65(p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,pa,pb,pc,pd,pe,pf,pg)"
        " (struct PairE65){ .x = (p0), .y = (pg) }\n",

        "typedef int MyInt65b;\n"
        "#define MYINT_CL65 (MyInt65b){ 5 }\n"
        "#define MYINT_F_CL65(x) (MyInt65b){ (x) }\n"
        "#define EARLY_TD_CL65 (LateInt65){ 5 }\n"
        "typedef int LateInt65;\n"
        "struct EmptyS65b {};\n"
        "#define EMPTY_S_CL65(x) (struct EmptyS65b){ (x) }\n"
        "#define ZOB_CL65(p) (ZSTD_outBuffer){ (p), 0, 0 }\n"
        "union EmptyU65 {\n#ifdef NO_65\n  int a;\n#endif\n};\n"
        "union EmptyU65 gu65 = { .a = 0 };\n",

        "struct CndFwd65;\n"
        "struct CndFwd65 {\n"
        "#ifdef UNDEF_OUTER_65\n"
        "#ifdef UNDEF_INNER_65\n  int d1;\n#else\n  int d2;\n#endif\n"
        "#else\n#define IN_ST_65 1\n  int : 4;\n  int ok1;\n#endif\n"
        "};\n"
        "struct CndFwd65 g_cf65 = { .ok1 = 1 };\n"
        "struct PairE65 { int x; int y; };\n"
        "static struct PairE65 g_cm1 = (struct PairE65){ 1, 2 }, g_cm2 = { 3, "
        "4 };\n",

        "static int e_c1[] = {\n"
        "  [(~0 & 1) + 0B10 + 0b10U + '\\xAF' - '\\xaf' + '\\077' - 63] = 1,\n"
        "  [(1<2) + (2>1) + (1&2) + (1|2)] = 2,\n"
        "  [(1 && 2) + (1 && 0) + (0 || 2) + (0 || 0) + (2 < -1) + (2 > -1)] ="
        " 3\n};\n",

        "#define SELF_REC65b SELF_REC65b\n"
        "static int e_c2[] = { [1 >> 70] = 1 };\n"
        "static int e_c3[] = { [1 ? (1 / 0) : 2] = 1 };\n"
        "static int e_c4[] = { [SELF_REC65b] = 1 };\n",

        "struct PairE65 { int x; int y; };\n"
        "int fn_more65a(int v, struct PairE65 s) {\n"
        "  int a1[] = { [(1 || v ? 1 : 2)] = 1, [(0 ? v ? 1 : 2 : 3)] = 2,\n"
        "               [(0 && v || 1)] = 3, [3 ... 1] = v, [s.x] = v,\n"
        "               [v ... 2] = v, [0 ... v] = v, [-1 ... 1] = v,\n"
        "               [-1] = v };\n"
        "  return a1[0];\n}\n",

        "struct PairE65 { int x; int y; };\n"
        "int fn_more65b(int v, struct PairE65 s) {\n"
        "  const int *e_arr = (const int[]){};\n"
        "  const int *s_arr = (const int [ ]){ [2] = 1, [0] = 2, [-1] = 3 };\n"
        "  const int *d_arr = (const int[]){ [s.x] = 1, [v] = 2 };\n"
        "  int *p_cst = (int * const){ 0 };\n"
        "  return e_arr[0] + s_arr[0] + d_arr[0] + (p_cst != 0);\n}\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    cfg.target_c89 = 1;
    for (ei = 0; ei < sizeof(k_edge_65) / sizeof(k_edge_65[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_65[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Direct sub-slice tests on `c_low_eval_const_int_expr` for unclosed `(`,
       trailing wiped tokens, and 2-dot non-ellipsis */
    {
      struct c_lowering_ctx_t dctx;
      long ev = 0;
      int eok = 0;
      memset(&dctx, 0, sizeof(dctx));
      dctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "int x = (1 + 2) + (1 || 2);"),
                                             &tree));
      dctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &dctx.sem_env));
      /* Slice `(1 + 2` omitting closing `)` -> `st.ok == 0` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   3, 7, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Replace `)` (`tok[7]`) with NUMBER in `3..8` -> non-`)` token after
         subexpression */
      tree->base_tokens->tokens[7].kind = CDD_TOKEN_NUMBER;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   3, 8, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Wipe `2` (`tok[13]`) of `(1 || 2)` in `10..14` -> skip_dead hits
         wiped tail `st->pos >= st->end` */
      tree->base_tokens->tokens[13].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   10, 14, 0, &ev, &eok));
      ASSERT_EQ(1, eok);
      ASSERT_EQ(1L, ev);
      /* Non-identifier/non-number primary `int` (`tok[0]`) -> `eok == 0` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   0, 1, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Unknown identifier `x` (`tok[1]`) with `mac_tab == NULL` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   1, 2, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(dctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Direct `0 ? 2 )` slice (missing `:` before `)`) + fault-injection on
         `c_low_eval_const_int_expr` unary & short-circuit skip_dead */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int y = (0 ? 2 : 3) + ((1 ? (0 && 1) : (1 "
                                  "|| 2)) + (-1));"),
                              &tree));
      dctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &dctx.sem_env));
      /* Replace `:` (`tok[7]`) kind with `RPAREN` in `0 ? 2 :` slice `4..8` */
      tree->base_tokens->tokens[7].kind = CDD_TOKEN_RPAREN;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   4, 8, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
#ifdef CDD_BUILD_TESTS
      {
        int cfk;
        for (cfk = 1; cfk <= 80; cfk++) {
          cdd_c_error_t crc;
          g_cdd_step_fail = cfk;
          crc = c_low_eval_const_int_expr(
              &dctx, NULL, NULL, tree->base_tokens->tokens, 11,
              tree->base_tokens->size - 1, 0, &ev, &eok);
          g_cdd_step_fail = 0;
          if (crc == CDD_C_SUCCESS)
            break;
        }
      }
#endif
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(dctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* Fault-injection sweeps (`g_cdd_step_fail`, `g_gnu_malloc_fail`,
     `g_gnu_replace_fail`, `g_gnu_bld_fail`, `g_cdd_alloc_fail`) over 6.5 paths
   */
  {
    static const char *const k_faults_65[] = {
        "typedef struct { int x; int y; } PairF65;\n"
        "#define INIT_PF65 (PairF65){ .x = 1, .y = 2 }\n"
        "#define MK_PF65(a, b) ((PairF65){ .x = (a), .y = (b) })\n"
        "#define SC_PF65 (int){ 3 }\n"
        "#define ZB_PF65 (PairF65){ 0 }\n"
        "static PairF65 g_pf1 = INIT_PF65;\n"
        "static PairF65 g_pf2 = MK_PF65(1, 2);\n"
        "static PairF65 g_pf3 = ((PairF65){ .x = 3, .y = 4 });\n",

        "typedef struct { int x; int y; } PairF65b;\n"
        "#define INIT_PF65b (PairF65b){ .x = 1, .y = 2 }\n"
        "#define MK_PF65b(a, b) ((PairF65b){ .x = (a), .y = (b) })\n"
        "#define POLY_PF65(a) (PairF65b){ .x = (a) + 1, .y = 2 }\n"
        "#define OB_EXT_PF65 (UnkF65){ 1, 2 }\n"
        "int flt_65_a(void *p, unsigned long n) {\n"
        "  ZSTD_outBuffer zb = (ZSTD_outBuffer){ p, n, 0 };\n"
        "  UnkF65 uk = OB_EXT_PF65;\n"
        "  PairF65b *pp = &MK_PF65b(1, 2), *pp2 = &INIT_PF65b;\n"
        "  return POLY_PF65((int)n).x + (int)zb.size + (uk, pp != pp2);\n}\n",

        "int flt_65_arr(unsigned long n) {\n"
        "  const int *ap = (const int[]){ [0 ... 1] = (int)n };\n"
        "  const char **cp = (const char *const[]){ \"a\" };\n"
        "  UnkF65 u1 = (UnkF65){ (int)n, 2 };\n"
        "  UnkF65 *up = (UnkF65 * const){ 0 };\n"
        "  return ap[0] + (cp[0] != 0) + (u1, up != 0);\n}\n",

        "#define IDX_M65 (1 + 1)\n"
        "enum E65 { EF65 = 10, EA65 = 12 };\n"
        "struct Cnd65 {\n"
        "#ifdef IDX_M65\n  int a[2]; int b;\n#else\n  int dead;\n#endif\n"
        "#ifndef NO_SUCH_65\n  int c;\n#endif\n"
        "#if 0\n  int d0;\n#endif\n};\n"
        "struct Cnd65 g_cnd65 = { .b = 3, .c = 4 };\n"
        "static const struct Cnd65 g_ca65[] = {\n"
        "  [0 ... 1] = { .b = 1 }, [EA65 - EF65 + IDX_M65] = { .c = 2 }\n};\n",

        "struct Cnd65b { int b; int c; };\n"
        "int flt_65_b(int v) {\n"
        "  int la[] = { [0 ... 1] = v, [(1 ? 2 : v) + (0 ? v : 1)] = 3,\n"
        "               [(1 || v) + (0 && v)] = 4 };\n"
        "  struct Cnd65b lca[] = { [0 ... 1] = { .b = v }, [2 ... 3] = { 0 },\n"
        "                          [0 ... 1].c = v };\n"
        "  return la[0] + lca[0].b;\n}\n",

        "struct Eb65 { int a; };\n"
        "struct Eb65 g_eb65 = (struct Eb65){};\n"
        "int flt_65_c(int x) {\n"
        "  struct Eb65 e = {};\n"
        "  e = (struct Eb65){};\n"
        "  if (x) {}\n"
        "  while (0) {}\n"
        "  for (; 0; ) {}\n"
        "  switch (x) {}\n"
        "  return e.a;\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    for (fi = 0; fi < sizeof(k_faults_65) / sizeof(k_faults_65[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 2200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_bld_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_bld_fail;
        g_gnu_bld_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  remove("c_low_ws4_65.h");
  PASS();
}

/**
 * @brief Verifies Workstream 4 section 6.6: `_Bool` and `bool` semantic type
 * recording across variables, parameters, struct fields, typedefs, and function
 * return types, C89 `_Bool` -> `unsigned char` lowering (including `#define`
 * bodies and `<stdbool.h>`), and pointer / wide-scalar `((expr) != 0)`
 * normalization across `MSVC_MODERN` (`C4047` fix) and C89 profiles.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_66_bool_conversions(void) {
  static const char *const k_chunks_66[] = {
      "#include <stdbool.h>\n"
      "#define DASH_BOOL_66 _Bool /* _Bool comment */ // _Bool tail\n"
      "#define DASH_BCAST_66(v) ((_Bool)(v))\n"
      "#define DASH_STR_66 \"_Bool\" '_'\n"
      "typedef _Bool my_bool_66;\n"
      "typedef const my_bool_66 cbool_66;\n"
      "struct SubB66 { bool sb; };\n"
      "struct BSt66 { _Bool b1; int mid; bool b2; struct SubB66 sub; char *p;"
      " };\n"
      "typedef union { bool ub; int ui; } BUni66;\n",

      "int take_proto66(int k, _Bool f1, bool, const char * const p, int a[2],"
      " ...);\n"
      "bool is_ok66(int v) { return v > 0; }\n"
      "_Bool ret_ptr66(char *p) { return p; }\n"
      "my_bool_66 ret_wide66(unsigned long long u) { return u; }\n"
      "int take_def66(bool f1, my_bool_66 f2) { return (int)f1 + (int)f2; }\n"
      "static bool g_bptr66 = \"abc\";\n"
      "static _Bool g_bzero66 = 0;\n",

      "int ws4_66_main(char *p, void *vp, unsigned long long u64, double d,"
      " int n, struct BSt66 *stp) {\n"
      "  _Bool b1 = p, b2 = 1, *bp = &b1;\n"
      "  bool b3 = true, b4 = false, b5 = (p != 0), b6 = !p;\n"
      "  bool b7 = (n > 0 && n <= 9) || (n < -1 || n >= 20);\n"
      "  my_bool_66 bw1 = (1ULL << 32), bw2 = 0.25, bw3 = d;\n"
      "  bool b8 = b1, b9 = is_ok66(n), b10 = (n, p);\n",

      "  bool b11 = (n ? true : false), b12 = (n ? p : 0);\n"
      "  bool b13 = ((n == 1) & 2), b14 = (n + 1);\n"
      "  bool barr[3] = { p, 1, [2] = vp };\n"
      "  struct BSt66 s1 = { p, 4, .b2 = u64, .sub = { vp }, .p = p };\n"
      "  BUni66 u1 = { p }, u2 = { .ub = vp };\n"
      "  int c_sz = (int)sizeof(_Bool) + (int)_Alignof(_Bool);\n",

      "  b1 = vp;\n"
      "  b1 = take_def66(vp, d);\n"
      "  *bp = p;\n"
      "  s1.b2 = p;\n"
      "  stp->b1 = u64;\n"
      "  barr[0] = d;\n"
      "  s1 = (struct BSt66){ .b1 = p, .b2 = 0 };\n"
      "  c_sz += (int)(_Bool)p + (int)(bool)u64 + (int)(bool)*bp;\n"
      "  c_sz += (int)(bool)(void *)p + (int)(bool)stp->p + (int)(bool)(p++);\n"
      "  c_sz += take_proto66(1, p, u64, p, 0, 9) + take_def66(vp, d);\n"
      "  return c_sz + b2 + b3 + b4 + b5 + b6 + b7 + bw1 + bw2 + bw3 + b8 +\n"
      "         b9 + b10 + b11 + b12 + b13 + b14 + barr[1] + u1.ui + u2.ui;\n"
      "}\n"};
  cdd_cst_type_info_t tinfo;
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. Primitive `_Bool` & `bool` ABI size/alignment */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_primitive_type("_Bool", CDD_CST_ABI_LLP64, &tinfo));
  ASSERT_EQ(1u, tinfo.size);
  ASSERT_EQ(1u, tinfo.alignment);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_primitive_type("bool", CDD_CST_ABI_LP64, &tinfo));
  ASSERT_EQ(1u, tinfo.size);
  ASSERT_EQ(1u, tinfo.alignment);

  for (ci = 0; ci < sizeof(k_chunks_66) / sizeof(k_chunks_66[0]); ci++)
    total_len += strlen(k_chunks_66[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_66) / sizeof(k_chunks_66[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_66[ci]);

  /* 2. `MSVC_MODERN`: pointer rvalues normalized (`C4047` fix), `_Bool` and
        wide scalars left native C11 */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1944;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "_Bool b1 = ((p) != 0)") != NULL);
  ASSERT(strstr(out, "return ((p) != 0);") != NULL);
  ASSERT(strstr(out, "return u;") != NULL);
  ASSERT(strstr(out, "bw1 = (1ULL << 32)") != NULL);
  ASSERT(strstr(out, "b1 = ((vp) != 0);") != NULL);
  ASSERT(strstr(out, "(_Bool)((p) != 0)") != NULL);
  ASSERT(strstr(out, "take_proto66(1, ((p) != 0), u64") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3. C89 profiles (`MSVC_LEGACY`, `WATCOM`, `ISO_C89`): `_Bool` ->
        `unsigned char`, `<stdbool.h>` lowered, and BOTH pointer and wide-scalar
        rvalues normalized to `((expr) != 0)` */
  {
    static const cdd_target_msvc_profile_t k_c89_p[] = {
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89};
    size_t pi;
    for (pi = 0; pi < sizeof(k_c89_p) / sizeof(k_c89_p[0]); pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_c89_p[pi];
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      /* `_Bool` replaced in declarations AND `#define` body, preserved in str
       */
      ASSERT(strstr(out, "#define DASH_BOOL_66 unsigned char") != NULL);
      ASSERT(strstr(out, "#define DASH_BCAST_66(v) ((unsigned char)(v))") !=
             NULL);
      ASSERT(strstr(out, "\"_Bool\"") != NULL);
      ASSERT(strstr(out, "typedef unsigned char my_bool_66;") != NULL);
      /* Wide scalars & floats normalized on C89 */
      ASSERT(strstr(out, "(((1ULL << 32)) != 0)") != NULL ||
             strstr(out, "((1ULL << 32) != 0)") != NULL);
      ASSERT(strstr(out, "((0.25) != 0)") != NULL);
      ASSERT(strstr(out, "return ((u) != 0);") != NULL);
      ASSERT(strstr(out, "((u64) != 0)") != NULL);
      /* Already-boolean `0`, `1`, `true`, `false`, `!p`, `p != 0` NOT wrapped
       */
      ASSERT(strstr(out, "((1) != 0)") == NULL);
      ASSERT(strstr(out, "((0) != 0)") == NULL);
      ASSERT(strstr(out, "((true) != 0)") == NULL);
      ASSERT(strstr(out, "((false) != 0)") == NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  free(src_buf);
  src_buf = NULL;

  /* 4. Bare C23 `bool` / `true` / `false` without `<stdbool.h>` on C89 + edge
        cases (6-hop typedef, unsized `bool[]`, 2D `bool[2][2]`, cast prefixes/
        postfixes, `1e2`, `0x1`, ternary in assignment, `#define _Bool`,
        included-header bool typedef/param, and malformed boundary inputs) */
  {
    static const char *const k_edge_66[] = {
        ("char *nest_b66(bool x);\n"
         "bool c23_b_fn(char *ptr4, unsigned long long w) {\n"
         "  bool ok = ptr4, nb = nest_b66(nest_b66(nest_b66(ptr4)));\n"
         "  ok = (w >>= 1); ok = (w += 2); ok = (w = 5);\n"
         "  ok = w ? ptr4 : 0;\n"
         "  w ? ok = ptr4 : 0;\n"
         "  if ((ok = ptr4)) { ok = (w ? (w > 1 ? ptr4 : 0) : ptr4); }\n"
         "  return (ok + nb) ? true : false;\n"
         "}\n"),

        ("extern \"C\" { inline int ext_c_inl66(void) { return 0; } }\n"
         "#define _Bool\n"
         "#define UNCL66(x _Bool\n"
         "#define DIVB66 (other + (_Bool)(1 / 2))\n"
         "#define UCM66 _Bool /* *a\n"
         "typedef int MACRO66 UPPER66; */\n"
         "typedef cyc_b_66 cyc_a_66;\n"
         "typedef cyc_a_66 cyc_b_66;\n"
         "cyc_b_66 cyc6_fn66(cyc_b_66 a) { return a; }\n"
         "int edge66_td(bool x) { cyc_b_66 v = cyc6_fn66(1); return (int)x + "
         "(int)sizeof(v); }\n"),

        "#define END66 _Bool",

        ("struct E66 { bool a; int b; };\n"
         "bool edge66_a(char *p, int n) {\n"
         "  bool ba1[] = { p, [1] = p, }, ba2[1][1] = { { 1 } };\n"
         "  bool *bpa[] = { 0 };\n"
         "  int **ipp = { 0 };\n"
         "  struct E66 s = { .missing = 1, .a = p, 2, 3 };\n"
         "  ba1[0] = 1e2; ba1[1] = 0x1; ba1[0] = (n ^ 2); ba1[1] = (n | 2);\n"
         "  ba1[0] = (n <= 9); ba1[1] = (n > 0 && n < 9);\n"
         "  ba1[0] = (n == 1); ba1[1] = (n + -1); ba1[0] = (!n + 2);\n"
         "  return (ba1[0] + ba2[0][0] + s.b + (ipp != bpa)) ? 0 : 1;\n"
         "}\n"),

        ("struct E66b { bool a; int b; int (*fn)(int); };\n"
         "int zero_arg66(void) { return 0; }\n"
         "int edge66_b(char *p, int (*fp)(int), char **pp, struct E66b *sp) {\n"
         "  struct E66b sv = { 0, 0, 0 };\n"
         "  int r = zero_arg66() + sv.fn(1) + sp->fn(1);\n"
         "  return r + (int)(bool)sizeof(p) + (int)(bool)(struct E66b){ 1, 2 "
         "}.b\n"
         "         + (int)(bool)fp(1) + (int)(bool)pp[0] + (int)(bool)p++\n"
         "         + (int)(bool)p-- + (int)(bool)(p + 1) + (int)(bool)(p+1)\n"
         "         + (int)(bool)r+-1 + (int)(bool)'a' + (int)(bool)\"s\";\n"
         "}\n"),

        ("#define bool unsigned char\n"
         "bool def_b_66 = 0;\n"),

        ("typedef unsigned char bool;\n"
         "bool td_b_66 = 0;\n"),

        ("int hdr_b_fn66(_Bool x);\n"
         "int call_hdr_b66(char *p) { return hdr_b_fn66(p); }\n"),

        "{ _Bool }",
        "= { _Bool };",
        "() { _Bool }",
        "; () { _Bool }",
        ") { _Bool }",
        "void m66(void) { M66() { _Bool x = 0; (void)x; } M66(1) { _Bool y = "
        "0; (void)y; } *(p) = { 0 }; unk_v = { 0 }; }",
        ", no_prev66 = { 0 }; _Bool x;",
        "; = _Bool;",
        "_Bool x =",
        "_Bool g_eof66 = 2",
        "_Bool g_c_eof1 = (bool)+",
        "_Bool g_c_eof2 = (bool)(",
        "void c_eof3(void) { _Bool b; (bool)(); (void)b; }",
        "_Bool g_c_eof4 = (bool)(int)",
        "struct S66e { _Bool a; }; struct S66e g_s66e; _Bool g_c_eof5 = "
        "(bool)g_s66e.",
        "struct S66f { _Bool a; }; void c_eof6(struct S66f s) { _Bool b = "
        "(bool)s.0; (void)b; }",
        "char *g_p66; _Bool g_c_eof7 = (bool)g_p66+",
        "char *g_p66b; _Bool g_c_eof8 = (bool)g_p66b",
        "void fb_arr_edge(char *p) { bool ba[4] = { , [1] p, [2] }; (void)ba; "
        "}",
        "struct S66m { bool a; int b; }; void fm66(void) { struct S66m s = { , "
        ".0 = 1, .a, .a.b }; (void)s; }",
        "_Bool g_eof_kw; bool",
        "_Bool g_id_eof66 = fn_eof"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_edge_66[0]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "typedef unsigned char bool;") != NULL);
    ASSERT(strstr(out, "((ptr4) != 0)") != NULL);
    ASSERT(strstr(out, "(((w >>= 1)) != 0)") != NULL ||
           strstr(out, "((w >>= 1) != 0)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ei = 1; ei < sizeof(k_edge_66) / sizeof(k_edge_66[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_66[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Stray file-scope `}` token & truncated `return p` without `;`/`}` */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int z66; _Bool x;"), &tree));
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Truncated `return 1` without `;` or `}` at EOF on `MSVC_MODERN` */
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("_Bool f_eof66(void) { return 1; }"),
                  &tree));
    tree->base_tokens->tokens[tree->base_tokens->size - 3].length = 0;
    tree->base_tokens->tokens[tree->base_tokens->size - 3].kind =
        CDD_TOKEN_OTHER;
    tree->base_tokens->tokens[tree->base_tokens->size - 2].length = 0;
    tree->base_tokens->tokens[tree->base_tokens->size - 2].kind =
        CDD_TOKEN_OTHER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;

    /* Header-only `_Bool` typedef and `_Bool` parameter discovery (TU mentions
       no `_Bool`/`bool`/`true`/`false` tokens directly) */
    {
      const char *inc_dirs[1] = {"."};
      FILE *fh1 = fopen("c66_tmp_h1.h", "wb");
      FILE *fh2 = fopen("c66_tmp_h2.h", "wb");
      ASSERT(fh1 != NULL && fh2 != NULL);
      fputs("typedef _Bool hdr_b66_td;\nstatic _Bool hb_a[1] = { 0 }, hb_b = { "
            "0 };\n",
            fh1);
      fclose(fh1);
      fputs("void hdr_only_fn66(_Bool x);\n", fh2);
      fclose(fh2);
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 1;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "#include \"c66_tmp_h1.h\"\n"
                        "void u1_66(char *p) { hdr_b66_td x = p; (void)x; }\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "((p) != 0)") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "#include \"c66_tmp_h2.h\"\n"
                            "void u2_66(char *p) { hdr_only_fn66(p); }\n"),
                        &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "hdr_only_fn66(((p) != 0))") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      remove("c66_tmp_h1.h");
      remove("c66_tmp_h2.h");
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 5. Fault-injection sweep across 6.6 paths (including micro-snippet for
        `c_low_rewrite_preproc_define_bool_kw`, `g_cdd_sem_fail_step`, and
        `g_cdd_te_fail_step`) */
  {
    static const char *const k_faults_66[] = {
        "#include <stdio.h>\n"
        "#define DB66 _Bool /* c */ // t\n"
        "#define DBC66(x) ((_Bool)\"s\"'c'(x))\n"
        "_Bool g_db66;\n",

        "void mf66(char *p) { M66(1) { _Bool x = (bool)p; (void)x; } }\n",

        ("#include <stdbool.h>\n"
         "typedef _Bool mb66;\n"
         "struct SubF66 { bool sb; };\n"
         "struct SB66 { bool a; struct SubF66 sub; };\n"
         "bool fb66(char *p, void *vp, mb66 q) {\n"
         "  bool x = p, ar[2] = { p, [1] = p }, au[] = { p };\n"
         "  struct SB66 s = { .a = p, .sub = { p } };\n"
         "  x = (q + 1); x = (q ? p : vp);\n"
         "  x = (bool)sizeof(p) + (bool)(struct SB66){ 0 }.a + (bool)ar[0];\n"
         "  return q ? (p, p) : s.a;\n"
         "}\n"),

        ("int cal66(UnkP66 u, bool a, int * const p, int b[2], ...);\n"
         "bool r66(char *p) {\n"
         "  bool fa[2] = { p, p }, fb = { p };\n"
         "  cal66(0, p, 0, 0, 1);\n"
         "  return (bool)p++ + fa[0] + fb;\n"
         "}\n")};
    size_t fi;
    {
      int sfk;
      for (sfk = 1; sfk <= 200; sfk++) {
        cdd_cst_scope_env_t *senv = NULL;
        cdd_c_error_t src;
        int srem;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[2]), &tree));
        g_cdd_sem_fail_step = sfk;
        src = cdd_cst_build_semantic_info_ex(tree, NULL, 0, &senv);
        srem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(senv));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (src == CDD_C_SUCCESS && srem > 0)
          break;
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    for (fi = 0; fi < sizeof(k_faults_66) / sizeof(k_faults_66[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 4000; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 400; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_te_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_te_fail_step;
        g_cdd_te_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.7 IEEE-754 compile-time & runtime
 * floating-point division-by-zero lowering (`#define` macros, file-scope static
 * & struct initializers, `float`/`double`/`long double`, hex floats, and
 * `C4723` zero-initialized variable divisions via `__awm_fzero_val`).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_67_ieee754_div0(void) {
  static const char *const k_chunks_67[] = {
      "#define REDISMODULE_POSITIVE_INFINITE (1.0/0.0)\n"
      "#define REDISMODULE_NEGATIVE_INFINITE (-1.0/0.0)\n"
      "#define VALKEYMODULE_POSITIVE_INFINITE (+1.0 / +0.0)\n"
      "#define VALKEYMODULE_NEGATIVE_INFINITE (-(1.0/0.0))\n"
      "#define MY_NAN_67 (0.0/0.0)\n"
      "#define MY_NZERO_67 (1.0/-0.0)\n"
      "#define MY_PZERO_67 (-1.0/-0.0)\n",

      "#define MY_FN_INF67(a, b) ((a)[0] - 1.0/0.0 + (b) + 1.0f/0.0f + "
      "1.0L/0.0L + .5/.0 + 1e0/0e-0 + 0x1.0p0/0x0.0p0 + 0x0.0p0/0x0.0p0)\n"
      "#define MY_SKIP67 \"1.0/0.0\" '/' /* 1.0/0.0 */ \\\r\n"
      "  (2.0 / 4.0 + 1 / 0 + -x67 / 2) // 1.0/0.0\n"
      "#define MY_DIVEQ67(x) ((x) /= 2.0)\n"
      "#define MY_UNCL_CMT67 1.0 /* unclosed\n"
      "int end_cmt67; */\n",

      "struct InfS67 { double a; double b; double c; float f; long double l; "
      "};\n"
      "static double g_pinf67 = +1.0/0.0, g_ninf67 = -1.0/0.0;\n"
      "static double g_nan67 = -0.0/0.0, g_rneg67 = 1.0/-0.0;\n"
      "static struct InfS67 g_st67 = {\n"
      "  1.0/0.0, -(1.0/0.0), 0.0/-0.0, -1.0f/0.0f, 0.0L/0.0L\n"
      "};\n",

      "double g_rz_glob = 0.0;\n"
      "double run_ieee67(double x, double *outp) {\n"
      "  double R_Zero, R_PosInf, R_NegInf, R_Nan;\n"
      "  double z_addr = 0.0, z_pre = 0.0, z_pre2 = 0.0;\n"
      "  double z_post = 0.0, z_post2 = 0.0, z_comp = 0.0, z_re = 0.0;\n"
      "  R_Zero = 0.0; R_Zero = -0.0;\n"
      "  R_PosInf = 1.0 / R_Zero + 1.0 / +R_Zero;\n"
      "  R_NegInf = -1.0 / R_Zero + 1.0 / -R_Zero;\n"
      "  R_Nan = R_Zero / R_Zero;\n",

      "  *outp = *(double *)&z_addr;\n"
      "  ++z_pre; --z_pre2; z_post++; z_post2--; z_comp += 1.0; z_re = 2.0;\n"
      "  return (x / 0.0) + (x / -0.0) + (1.0 / g_rz_glob) + R_PosInf +\n"
      "         R_NegInf + R_Nan + (1.0 / z_addr) + (1.0 / z_pre) +\n"
      "         (1.0 / z_pre2) + (1.0 / z_post) + (1.0 / z_post2) +\n"
      "         (1.0 / z_comp) + (1.0 / z_re) + g_pinf67 + g_ninf67 +\n"
      "         g_nan67 + g_rneg67 + g_st67.a + (double)g_st67.f +\n"
      "         (double)g_st67.l;\n"
      "}\n"};
  static const cdd_target_msvc_profile_t k_profs[] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_WATCOM, CDD_TARGET_PROFILE_ISO_C89};
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci, pi;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  for (ci = 0; ci < sizeof(k_chunks_67) / sizeof(k_chunks_67[0]); ci++)
    total_len += strlen(k_chunks_67[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_67) / sizeof(k_chunks_67[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_67[ci]);

  /* 1. Preserved unchanged on `ISO_C11` */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#define REDISMODULE_POSITIVE_INFINITE (1.0/0.0)") !=
         NULL);
  ASSERT(strstr(out, "R_PosInf = 1.0 / R_Zero") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. Lowered across `MSVC_MODERN`, `MSVC_LEGACY`, `WATCOM`, and `ISO_C89` */
  for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#define REDISMODULE_POSITIVE_INFINITE "
                       "(((double)((float)(1e+300))))") != NULL);
    ASSERT(strstr(out, "#define REDISMODULE_NEGATIVE_INFINITE "
                       "((-((double)((float)(1e+300)))))") != NULL);
    ASSERT(
        strstr(out, "#define MY_NAN_67 (((double)((float)(1e+300) * 0.0f)))") !=
        NULL);
    ASSERT(strstr(out, "((float)(1e+300))") != NULL);
    ASSERT(strstr(out, "((long double)((float)(1e+300)))") != NULL);
    ASSERT(strstr(out, "\"1.0/0.0\"") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(R_Zero)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(-R_Zero)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(0.0)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(-0.0)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(z_addr)") == NULL);
    ASSERT(strstr(out, "__awm_fzero_val(z_re)") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
  free(src_buf);
  src_buf = NULL;

  /* 3. Boundary & table-cap edge snippets */
  {
    static const char *const k_edge_67[] = {
        "1.0 / 0.0;",
        "-1.0 / 0.0;",
        "+1.0 / 0.0;",
        "1.0 /",
        "1.0 / -",
        "/ 0.0;",
        "#define /* / */",
        "#define /* / */ id_eof67",
        "#define DEF_DOT_EOF67 /* / */ .",
        "#define DEF_DOT_ID67 /* / */ .abc",
        "#define DEF_SUB_ADJ67 (2.0-1.0/0.0)\n",
        "#define DEF_NUM_DIVEQ67 (1.0 /= 2.0)\n",
        "#define DEF_LINE_CMT67 // /\n1.0/0.0\n",
        "#define DEF_EOF_SLASH67 1.0 /",
        "#define DEF_EOF_SIGN67 1.0 / -",
        "#define DEF_EOF_PLUS67 +",
        "#define DEF_UNCL_FN67(a 1.0/0.0",
        "#define DEF_TRAIL_WS67 1.0/0.0   \\\n   ",
        "#define DEF_LONG_NUM67 "
        "123456789012345678901234567890123456789012345678901234567890123456.0/"
        "0.0\n",
        "int g_int_z67 = x67 / 0.0;\n",
        "void fz_post67(int x) { double z = 0.0, z2 = 1.0; int b = x / 0; "
        "double a = 1.0 / z(1) + 1.0 / z2; (void)a; (void)b; }\n",
        "struct ZP67 { double x; };\n"
        "double fz_cap67(struct ZP67 z0) {\n"
        "  double a0=0.0,a1=0.0,a2=0.0,a3=0.0,a4=0.0,a5=0.0,a6=0.0,a7=0.0;\n"
        "  double a8=0.0,a9=0.0,b0=0.0,b1=0.0,b2=0.0,b3=0.0,b4=0.0,b5=0.0;\n"
        "  double b6=0.0;\n"
        "  { double inner_z = 0.0; (void)inner_z; }\n"
        "  return 1.0 / z0.x + "
        "a0+a1+a2+a3+a4+a5+a6+a7+a8+a9+b0+b1+b2+b3+b4+b5+b6;\n"
        "}\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edge_67) / sizeof(k_edge_67[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_67[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Truncated in-block EOF tokens (wipe trailing `;}` post-parse) */
    {
      static const char *const k_trunc_67[] = {
          "double fz_eof_id(void) { double z = 0.0; return 1.0 / z; }",
          "void fz_eof_amp(void) { double z = 0.0; (void)&z; }",
          "void fz_eof_asgn(void) { double z = 0.0; }",
          "void fz_eof_asgn2(void) { double z = -0.0; }",
          "void fz_eof_id2(void) { double z; }",
          "double fz_eof_post(void) { double z = 0.0; return 1.0 / z; }"};
      for (ei = 0; ei < sizeof(k_trunc_67) / sizeof(k_trunc_67[0]); ei++) {
        size_t sz;
        size_t wipe = (ei == 5) ? 2u : ((ei == 1 || ei == 3) ? 4u : 3u);
        size_t wi;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_67[ei]), &tree));
        sz = tree->base_tokens->size;
        for (wi = 1; wi <= wipe; wi++) {
          tree->base_tokens->tokens[sz - wi].length = 0;
          tree->base_tokens->tokens[sz - wi].kind = CDD_TOKEN_OTHER;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("double g_zeof67 = 0.0"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 4. Fault-injection sweep across 6.7 paths */
  {
    static const char *const k_faults_67[] = {
        "#define DF67(a) (\"s\" + -1.0 / -0.0 + 2.0 / 3.0) /* c */\n",
        "static double gf67 = -1.0 / -0.0;\n"
        "double ff67(double x) {\n"
        "  double z = +0.0, y = 0.0;\n"
        "  (void)&y;\n"
        "  return (-1.0 / 0.0) + (x / -0.0) + (1.0 / -z);\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (fi = 0; fi < sizeof(k_faults_67) / sizeof(k_faults_67[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.8 constant-zero dead-branch elimination
 * (`if (0)`, `if (!ENABLE_FOO)`, `if (1) ... else ...`, standalone `while (0)`
 * excluding `do ... while (0)`, constant ternary `0 ? dead : live` /
 * `1 ? live : dead`, `-I` `autoconf.h` `#define` indexing, and label/PP
 * preservation).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_68_const_zero_dce(void) {
  static const char k_autoconf_68[] = "#define ENABLE_FEATURE_CLEAN_UP 0\n"
                                      "#define CONFIG_GUNZIP_Z 0\n"
                                      "#define ENABLE_ACTIVE_68 1\n";
  static const char *const k_chunks_68[] = {
      "#include \"autoconf_68.h\"\n"
      "#define IN_TU_ZERO_68 0\n"
      "void reset_ino_dev_hashtable(void);\n"
      "void sed_free_and_close_stuff(void);\n"
      "int unpack_Z_stream(void);\n"
      "int dead_rhs68(void);\n"
      "int dead_else68(void);\n"
      "int dead_tern68(void);\n"
      "int live_fn68(int v) { return v + 1; }\n",

      "int run_dce68(int x) {\n"
      "  int r = 0;\n"
      "  if (0) reset_ino_dev_hashtable();\n"
      "  if ((0)) { sed_free_and_close_stuff(); }\n"
      "  if (!1) reset_ino_dev_hashtable(); else r += live_fn68(1);\n"
      "  if (!ENABLE_ACTIVE_68) sed_free_and_close_stuff();\n"
      "  else if (0 && unpack_Z_stream()) reset_ino_dev_hashtable();\n"
      "  else r += live_fn68(2);\n",

      "  if (1 || dead_rhs68()) r += live_fn68(3); else r += dead_else68();\n"
      "  if (ENABLE_ACTIVE_68 == 1) { r += live_fn68(4); } else { r += "
      "dead_else68(); }\n"
      "  if (ENABLE_ACTIVE_68) r += live_fn68(5);\n"
      "  if (ENABLE_FEATURE_CLEAN_UP) { sed_free_and_close_stuff(); }\n"
      "  if (IN_TU_ZERO_68) {\n"
      "    int x7chars = 0;\n"
      "    (void)x7chars;\n"
      "#ifdef INNER_BAL_68\n"
      "    sed_free_and_close_stuff();\n"
      "#else\n"
      "#endif\n"
      "  }\n",

      "  while (0) { r += unpack_Z_stream(); }\n"
      "  while (CONFIG_GUNZIP_Z) unpack_Z_stream();\n"
      "  while (x < 0) { break; }\n"
      "  do { r += live_fn68(6); } while (0);\n",

      "  r += (0 ? dead_tern68() : live_fn68(7));\n"
      "  r += (1 ? live_fn68(8) : dead_tern68());\n"
      "  r = ENABLE_FEATURE_CLEAN_UP <= 0 ? live_fn68(r) : dead_tern68();\n"
      "  r <<= 0 ? dead_tern68() : 0;\n"
      "  r += (0 ? (1 ? dead_tern68() : dead_rhs68()) : (1 ? live_fn68(9) : "
      "dead_tern68()));\n"
      "  if (0) { keep_lbl68: r++; }\n"
      "  if (x == 99) goto keep_lbl68;\n"
      "  switch (x) {\n"
      "    if (0) { case 77: r += 10; break; }\n"
      "    if (0) { default: break; }\n"
      "  }\n"
      "  return ENABLE_FEATURE_CLEAN_UP ? dead_tern68() : r;\n"
      "}\n"};
  const char *inc_d[1] = {"."};
  FILE *fh = NULL;
  char *src_buf = NULL;
  size_t total_len = 0, ci;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  fh = fopen("autoconf_68.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_autoconf_68, fh);
  fclose(fh);

  for (ci = 0; ci < sizeof(k_chunks_68) / sizeof(k_chunks_68[0]); ci++)
    total_len += strlen(k_chunks_68[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_68) / sizeof(k_chunks_68[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_68[ci]);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.include_dirs = inc_d;
  cfg.num_include_dirs = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Dead calls inside `if (0)` / `else` / `while (0)` / `0 ? ...` are
     completely pruned (only their top-level prototypes remain!) */
  ASSERT(strstr(out, "reset_ino_dev_hashtable();") == NULL);
  ASSERT(strstr(out, "sed_free_and_close_stuff();") == NULL);
  ASSERT(strstr(out, "unpack_Z_stream()") == NULL);
  ASSERT(strstr(out, "dead_rhs68()") == NULL);
  ASSERT(strstr(out, "dead_else68()") == NULL);
  ASSERT(strstr(out, "dead_tern68()") == NULL);
  /* `do { ... } while (0);` and labeled/switch blocks are preserved! */
  ASSERT(strstr(out, "do { r += live_fn68(6); } while (0);") != NULL);
  ASSERT(strstr(out, "keep_lbl68:") != NULL);
  ASSERT(strstr(out, "case 77:") != NULL);
  ASSERT(strstr(out, "default:") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(src_buf);
  src_buf = NULL;
  remove("autoconf_68.h");

  /* Edge, preprocessor-split, and malformed boundary snippets */
  {
    static const char *const k_edge_68[] = {
        "int no_dce_tokens68 = 1;\n",
        "int top_tern68 = 0 ? 10 : 20, top_t2 = 1 ? 30 : 40;\n",
        "int top_pp_tern68 =\n#ifdef TP68\n1\n#else\n0\n#endif\n? 1 : 2;\n",
        "void split_pp68(int x) {\n"
        "#ifdef SP68\n  if (x) {\n#else\n  if (!x) {\n#endif\n"
        "    x++;\n  }\n"
        "  if (0) { int t = (x ? 1 : 2); (void)t; }\n"
        "#ifdef UNB_A\n  if (0) { x = 1;\n#endif\n"
        "#ifdef UNB_B\n  }\n#endif\n"
        "#ifdef UNB_C\n  if (0) { x = 1;\n#else\n  }\n#endif\n"
        "}\n",
        "void many_do68(void){\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);}\n",
        "int bad_t1 = ? 1 : 2;",
        "int bad_t2 = 1 ? 2;",
        "int bad_t3 = (1 ? 2);",
        "int bad_t4 = 1 ? : 2;",
        "int bad_t5 = 0 ? 1 : ;",
        "int bad_t6 = 0 ? 1 : 2 ? 3 : 4;",
        "0 ? 1 : 2;",
        "= 0 ? 1 : 2;",
        "<= 0 ? 1 : 2;",
        "int adj_le68 = 1<=0 ? 1 : 2;",
        "int eof_t1 = 1 ? 2",
        "int eof_t2 = 0 ? 1 : 2",
        "#ifdef P68\nint pp_u68 = 0 ? 1 :\n#endif\n2;\n",
        "#else\nvoid orphan_el68(void) { if (0) {} }\n#endif\n",
        "void unp_t68(int x) {\n"
        "  int a = 0 ? 1 : x ? 2 : 3;\n"
        "  int b = (x ? 0 ? 1 : 2 : 3);\n"
        "  if (0) { x = x ? 1 : 2; }\n"
        "  while (x) { do {} break; }\n"
        "  do {} x++;\n"
        "  if (x == 7) goto wl68;\n"
        "  while (0) { wl68: x++; }\n"
        "  if (x == 8) goto l0_68;\n"
        "  if (0) { l0_68: x++; } else { x--; }\n"
        "  if (x == 9) goto l1_68;\n"
        "  if (1) { x++; } else { l1_68: x--; }\n"
        "  (void)a; (void)b;\n"
        "}\n",
        "void bad_if68(void) { if; if (); while; while (); "
        "while (0) } void bad_if68b(void) { if (0) } "
        "void bad_if68c(void) { if (0) {} else } "
        "void bad_if68d(void) { if (1) {} else }"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edge_68) / sizeof(k_edge_68[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_68[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Truncated `if (0)` / `if (0) a(); else` / `if (1) a(); else` / `while
       (0)` without body at EOF */
    {
      static const char *const k_trunc_68[] = {
          "void t68_a(void) { if (0) ; }",
          "void t68_b(void) { if (0) {} else ; }",
          "void t68_c(void) { if (1) {} else ; }",
          "void t68_d(void) { while (0) ; }",
          "void t68_e(void) { while ; }",
          "void t68_f(void) { if ; }",
          "void t68_g(void) { if (1) ; do {} ; }",
          "void t68_h(void) { while (0) ; }",
          "void t68_i(void) { if (0) ; }"};
      for (ei = 0; ei < sizeof(k_trunc_68) / sizeof(k_trunc_68[0]); ei++) {
        size_t sz, wi;
        size_t wipe = (ei >= 7) ? 3u : 2u;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_68[ei]), &tree));
        sz = tree->base_tokens->size;
        for (wi = 1; wi <= wipe; wi++) {
          tree->base_tokens->tokens[sz - wi].length = 0;
          tree->base_tokens->tokens[sz - wi].kind = CDD_TOKEN_OTHER;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  /* Fault-injection sweep across 6.8 paths */
  {
    static const char *const k_faults_68[] = {
        "#define FZ68 0\n"
        "int ff68(int x) {\n"
        "  do { x++; } while (0);\n"
        "  while (0) { x++; }\n"
        "  if (FZ68) x++; else x += 2;\n"
        "  if (0) x++;\n"
        "  if (1) x++; else x += 3;\n"
        "  return (0 ? x : 1) + (1 ? 2 : x);\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (fi = 0; fi < sizeof(k_faults_68) / sizeof(k_faults_68[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 2500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.9: universal `static_assert` /
 * `_Static_assert` lowering (1-arg -> 2-arg on `MSVC_MODERN`/`ISO_C99`,
 * file/block typedef + struct/union bit-field on C89), `cdd_max_align_t` union
 * fallback, C23 `_Countof`/`countof` & `<stdcountof.h>`, structural FAM
 * (`T f[];`/`T f[0];` -> `T f[1];` on C89 and MSVC `C4815` aligned union stack
 * wrapper without `#pragma warning`), C89 `va_copy` shim, `f()` -> `f(void)`,
 * and `main` explicit `return 0;`.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_69_sa_maxalign_countof_fam_c89(void) {
  static const char *const k_mod_69[] = {
      "#include <stdcountof.h>\n"
      "#define MACRO_MA_69 max_align_t\n"
      "static_assert(sizeof(int) >= 2);\n"
      "_Static_assert(sizeof(char) == 1);\n"
      "static_assert((1, 2) == 2, \"comma_expr\");\n"
      "_Static_assert(1 == 1, \"already_2arg\");\n",

      "typedef struct hnswNodeLayer { int num_links; } hnswNodeLayer;\n"
      "typedef struct hnswNode {\n"
      "  void *vector;\n"
      "  int level;\n"
      "  hnswNodeLayer layers[];\n"
      "} hnswNode;\n"
      "struct ZeroFam69 { int n; char buf[0]; };\n"
      "struct NonFam69 { int max_align_t; int countof; int _Countof; "
      "int query; int arr[4]; void (*cb)(int a[]); };\n",

      "int use_fam_69(hnswNode *p, struct NonFam69 *nf, hnswNode other) {\n"
      "  int items[5] = {1, 2, 3, 4, 5};\n"
      "  int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};\n"
      "  max_align_t ma = {0};\n"
      "  hnswNode query;\n"
      "  const hnswNode q_init = { .level = 3 };\n"
      "  hnswNode q_copy = other;\n"
      "  struct ZeroFam69 zf;\n"
      "  struct NonFam69 nf_v = { { 0 } };\n"
      "  typedef hnswNode *hnswNodePtr;\n"
      "  hnswNodePtr p_td = p;\n"
      "  int v_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = 0;\n",

      "  if (p_td) query.level = 0; else query.level = 1;\n"
      "  for (; zf.n < 0;) {}\n",

      "  query.level = (int)_Countof(items) + (int)countof(grid[countof(items) "
      "- 4]);\n"
      "  zf.n = nf->max_align_t + nf->countof + nf->_Countof + nf->query + "
      "nf_v.query + v_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;\n"
      "  { int query = 10; zf.n += query; }\n"
      "  if (zf.n < 0) goto query;\n"
      "query:\n"
      "  return (int)sizeof(ma) + (zf.n ? query : q_init).level +\n"
      "         q_copy.level + (p == &query ? 1 : 0);\n"
      "}\n"};
  static const char *const k_c89_69[] = {
      "#include <stdarg.h>\n"
      "#include <stdcountof.h>\n"
      "#include \"ext_fam69.h\"\n"
      "static_assert(sizeof(int) >= 2);\n"
      "struct _gl_verify_type {\n"
      "  _Static_assert(sizeof(char) == 1, \"gl_verify\");\n"
      "  static_assert(1 == 1);\n"
      "  int _gl_dummy;\n"
      "};\n",

      "struct C89FamA { int h; char tail[]; };\n"
      "struct C89FamB { int h; int tail[0]; };\n"
      "void flushall();\n"
      "static int cdopt();\n"
      "static int docd();\n"
      "static int has_body_arg();\n"
      "int hdr_takes_arg();\n"
      "typedef void (*generic_fp69)();\n"
      "TOP_MACRO_69();\n",

      "static int cdopt() { return 2; }\n"
      "static int docd(int x) { return x + 1; }\n"
      "static int has_body_arg(int y) { return y; }\n"
      "int sum_va69(int n, ...) {\n"
      "  va_list ap;\n"
      "  va_start(ap, n);\n"
      "  extern int blk_proto69();\n"
      "  va_list cp;\n"
      "  va_copy(cp, ap);\n"
      "  va_copy(cp, ap);\n"
      "  int v = va_arg(cp, int);\n"
      "  va_end(cp);\n"
      "  va_end(ap);\n"
      "  return v + blk_proto69() + cdopt() + docd(3) + has_body_arg(1);\n"
      "}\n",

      "void flushall() {\n"
      "  int a69[4] = {1, 2, 3, 4};\n"
      "  int b69[_Countof(a69)];\n"
      "  max_align_t ma;\n"
      "  b69[0] = (int)sizeof(struct { _Static_assert(1, \"e\"); int d; });\n"
      "  _Static_assert(sizeof(a69) >= 4);\n"
      "  ExtFam69 ef;\n"
      "  struct C89FamA loc_in_tu;\n"
      "  ef.hdr = b69[0] + (int)sizeof(ma); (void)loc_in_tu;\n"
      "}\n"
      "int main() {\n"
      "  flushall();\n"
      "}\n"};
  static const char k_ext_hdr_69[] =
      "typedef struct ExtFam69 { int hdr; double items[]; } ExtFam69;\n"
      "int hdr_takes_arg(int z);\n";
  const char *inc_d[1] = {"."};
  FILE *fh = NULL;
  char *src_buf = NULL;
  size_t total_len = 0, ci, pi;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. `MSVC_MODERN` & `ISO_C99` & `ISO_C11` verification */
  for (ci = 0; ci < sizeof(k_mod_69) / sizeof(k_mod_69[0]); ci++)
    total_len += strlen(k_mod_69[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_mod_69) / sizeof(k_mod_69[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_mod_69[ci]);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "/* <stdcountof.h> lowered */") != NULL);
  ASSERT(strstr(out, "_Static_assert(sizeof(int) >= 2, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "_Static_assert(sizeof(char) == 1, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "_Static_assert((1, 2) == 2, \"comma_expr\");") != NULL);
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") != NULL);
  ASSERT(strstr(out, "cdd_max_align_t ma") != NULL);
  ASSERT(strstr(out, "nf->max_align_t") != NULL);
  ASSERT(strstr(out, "nf->countof") != NULL);
  ASSERT(strstr(out, "nf->_Countof") != NULL);
  ASSERT(strstr(out, "((size_t)(sizeof(items) / sizeof((items)[0])))") != NULL);
  ASSERT(strstr(out, "char buf[];") != NULL);
  ASSERT(strstr(out, "union { hnswNode node; unsigned char __cdd_fam_pad["
                     "sizeof(hnswNode) + sizeof(hnswNodeLayer)]; } "
                     "__cdd_fam_query;") != NULL);
  ASSERT(strstr(out, "(__cdd_fam_query.node).level") != NULL);
  ASSERT(strstr(out, "&(__cdd_fam_query.node)") != NULL);
  ASSERT(strstr(out, "int query = 10; zf.n += query;") == NULL);
  ASSERT(strstr(out, "int query = 10; (__cdd_fam_zf.node).n += query;") !=
         NULL);
  ASSERT(strstr(out, "#pragma warning") == NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* `ISO_C99` also gets 2-arg `_Static_assert` and `cdd_max_align_t`, while
     `ISO_C11` keeps native `max_align_t` and `buf[0]` untouched */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "_Static_assert(sizeof(int) >= 2, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") == NULL);
  ASSERT(strstr(out, "max_align_t ma") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(src_buf);
  src_buf = NULL;

  /* 2. C89 profiles (`MSVC_LEGACY`, `WATCOM`, `ISO_C89`) verification */
  fh = fopen("ext_fam69.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_ext_hdr_69, fh);
  fclose(fh);

  total_len = 0;
  for (ci = 0; ci < sizeof(k_c89_69) / sizeof(k_c89_69[0]); ci++)
    total_len += strlen(k_c89_69[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_c89_69) / sizeof(k_c89_69[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_c89_69[ci]);

  {
    static const cdd_target_msvc_profile_t k_c89_p[] = {
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89};
    for (pi = 0; pi < sizeof(k_c89_p) / sizeof(k_c89_p[0]); pi++) {
      const char *inc_pos, *va_pos;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_c89_p[pi];
      cfg.include_dirs = inc_d;
      cfg.num_include_dirs = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      /* Bit-field `_Static_assert` inside `struct _gl_verify_type` and anon */
      ASSERT(strstr(out, "unsigned int __cdd_sa_") != NULL);
      ASSERT(strstr(out, ": ((sizeof(char) == 1) ? 1 : -1);") != NULL);
      ASSERT(strstr(out, "typedef char __cdd_sa_") != NULL);
      /* Trailing FAM `[]` and `[0]` lowered to `[1]` */
      ASSERT(strstr(out, "char tail[1];") != NULL);
      ASSERT(strstr(out, "int tail[1];") != NULL);
      /* External-header FAM struct wrapped on `MSVC_LEGACY` */
      if (k_c89_p[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
        ASSERT(strstr(out, "__cdd_fam_ef") != NULL);
        ASSERT(strstr(out, "sizeof(ExtFam69)") != NULL ||
               strstr(out, "sizeof (ExtFam69)") != NULL);
      }
      /* `#ifndef va_copy` placed AFTER `#include <stdarg.h>` */
      inc_pos = strstr(out, "#include <stdarg.h>");
      va_pos = strstr(out, "#ifndef va_copy");
      ASSERT(inc_pos != NULL && va_pos != NULL && va_pos > inc_pos);
      /* `f()` -> `f(void)` when 0-arg, preserved when >=1 arg or macro/fp */
      ASSERT(strstr(out, "void flushall(void);") != NULL);
      ASSERT(strstr(out, "static int cdopt(void);") != NULL);
      ASSERT(strstr(out, "static int cdopt(void) {") != NULL);
      ASSERT(strstr(out, "extern int blk_proto69(void);") != NULL ||
             strstr(out, "extern int blk_proto69 (void);") != NULL);
      ASSERT(strstr(out, "static int docd();") != NULL);
      ASSERT(strstr(out, "static int has_body_arg();") != NULL);
      ASSERT(strstr(out, "int hdr_takes_arg();") != NULL);
      ASSERT(strstr(out, "typedef void (*generic_fp69)();") != NULL);
      ASSERT(strstr(out, "TOP_MACRO_69();") != NULL);
      /* `main()` -> `main(void)` + explicit `return 0;` */
      ASSERT(strstr(out, "int main(void) {") != NULL);
      ASSERT(strstr(out, "flushall(); return 0;") != NULL ||
             strstr(out, "flushall();\n return 0;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  free(src_buf);
  src_buf = NULL;
  remove("ext_fam69.h");

  /* 3. `main` `return 0;`, `countof` shadowing, local `max_align_t`, and
        malformed/truncated boundary snippets */
  {
    static const char *const k_edge_69[] = {
        /* Local `typedef` of `max_align_t` + user `countof` function */
        "typedef double max_align_t;\n"
        "int countof(int x) { return x; }\n"
        "int f_td_ma69(void) { max_align_t m = 0; return countof((int)m); }\n",
        /* User `countof` variable */
        "int countof = 3;\n"
        "int f_var_co69(void) { return countof; }\n",
        /* User `#define countof` + `#define va_copy` */
        "#define OTHER_M69 1\n"
        "#define countof(x) (sizeof(x))\n"
        "#define va_copy(d, s) ((d) = (s))\n"
        "void f_def_co69(int *a, int d, int s) { "
        "(void)countof(a); va_copy(d, s); }\n",
        /* `_Countof` malformed/multi-arg/member cases */
        "struct SC69 { int _Countof; };\n"
        "void f_bad_co69(struct SC69 s) { (void)s._Countof; "
        "_Countof; _Countof(); _Countof(1, 2); }\n",
        /* `main` already returning (with label & PP) -> no extra `return 0` */
        "int main(int c, char **v) {\n"
        "  (void)v;\n"
        "done_lbl:\n"
        "  return c ? 1 : 0;\n"
        "#ifdef TRAILING_PP_69\n"
        "#endif\n"
        "}\n",
        /* Empty `main` */
        "int main(void) {}\n",
        /* `main` ending in compound block */
        "int main(int c, char **v) { (void)v; if (c) { c = 0; } }\n",
        /* `main` ending in `if (c) return 1;` -> needs `return 0;` */
        "int main(int c, char **v) { (void)v; if (c) return 1; }\n",
        /* `main` ending in `_Noreturn` helper and standard `exit(0)` */
        "_Noreturn void exitshell69(int s);\n"
        "int main(void) { exitshell69(0); }\n",
        "void exit(int s);\n"
        "int main(void) { exit(0); }\n",
        /* `void main` & `void *fn()` & multi-decl `void f1(), f2();` */
        "void *ptr_fn69() { return (void *)0; }\n"
        "void f_m1_69(), f_m2_69();\n"
        "int g_eq_fn69 = sizeof(int);\n"
        "void main(void) { (void)ptr_fn69(); }\n",
        /* Implicit-int `main() {}` at token 0 + `(void)` call/proto */
        "main() {}",
        "struct FP69 { int (*zfn69)(int); };\n"
        "int zfn69();\n"
        "int zfn69(void) { struct FP69 s = {0}; (void)zfn69; "
        "return s.zfn69 ? s.zfn69(1) : 0; }\n",
        "_Countof(a);", "max_align_t g_top_ma69;",
        "struct MultiFam69 { char a[], b[]; char c[0 + 1]; char d[0], e[0]; };",
        "int f4_69(); int fvp_69(); int f1_69();\n"
        "void call_4v69(int xxxx) { f4_69(xxxx); fvp_69(void + 1); f1_69(1); "
        "}\n",
        "struct FB69 { int a; char b[]; };\n"
        "void fb69(void) { int x = { 1; }; (void)x; }\n",
        "void work(void);\n"
        "__declspec(noreturn) int main(void) { work(); }\n",
        "typedef struct { union { int same_u69; }; } TdA69;\n"
        "typedef struct { union { int same_u69; }; } TdB69;\n"
        "void f_tdu69(TdB69 b) { b.same_u69 = 1; }\n",
        "void f_td69(void){int size_t[2]={[1]=7};(void)size_t;}",
        "void fv_id69(void) { int va_copy = 1; (void)va_copy; }\n"
        "int g_call69 = fv_id69_init();\n"
        "typedef int main(void);",
        "int main(void);\n"
        "int bad_af69() )",
        "int main(void) { int x = 0; (void)x; [[unused]] }",
        "int main(void) { [[unused]] }",
        "int main(void) {\n#ifdef M_PP69\n#endif\n [[unused]] return\n"
        "#ifdef M_PP69B\n#endif\n 0; }\n",
        "int main(void) { ; }", "int main(void) { x69; }",
        "int main(int *p, char **v) { (void)v; *p = 1; }",
        "int main(void) { int x; x = 1; }",
        "[[unused]] _Noreturn void die1(void);\n"
        "_Noreturn void die2(void) { for (;;) {} }\n"
        "void work(void);\n"
        "int main(void) { work(); }\n",
        /* Local struct with FAM inside nested scope + pointers/arrays/static */
        "void f_local_fam69(void) {\n"
        "  { struct LocF69 { int a; char b[]; };\n"
        "    static struct LocF69 st_f;\n"
        "    struct LocF69 *ptr_f = &st_f;\n"
        "    typedef struct LocF69 TdLocF69;\n"
        "    struct LocF69 lf1, lf2;\n"
        "    (void)ptr_f; (void)lf1; (void)lf2;\n"
        "  }\n"
        "}\n",
        /* Non-zero / float / malformed struct brackets & static_assert edges */
        "struct BadBr69 { int a[1.0]; int b[2]; };\n"
        "static_assert; static_assert(); _Static_assert(1"};
    size_t ei;
    for (ei = 0; ei < sizeof(k_edge_69) / sizeof(k_edge_69[0]); ei++) {
      static const cdd_target_msvc_profile_t k_ep[3] = {
          CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
          CDD_TARGET_PROFILE_ISO_C89};
      for (pi = 0; pi < 3; pi++) {
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = k_ep[pi];
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_edge_69[ei]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        if (pi == 1 && (ei == 4 || ei == 8 || ei == 10)) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
          if (ei == 4) {
            /* Already has `return`, no second `return 0;` appended */
            ASSERT(strstr(out, "return 0;") == NULL);
          } else if (ei == 8) {
            ASSERT(strstr(out, "#if !defined(_MSC_VER)") != NULL);
          } else if (ei == 10) {
            ASSERT(strstr(out, "void *ptr_fn69(void)") != NULL);
            ASSERT(strstr(out, "return 0; }") == NULL);
          }
          free(out);
          out = NULL;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* Truncated post-parse EOF tokens for 6.9 helpers */
    {
      static const char *const k_trunc_69[] = {
          "void ft1(void) { _Countof(a); }",
          "static_assert(1);",
          "struct FT3 { char a[]; };",
          "struct FT4 { char a[0]; };",
          "void ft5(void) { va_copy(a, b); }",
          "int ft6(); void ft6_u(void) { ft6(); (void)ft6; }",
          "int fve_69(); void cve69(void) { fve_69(void); }",
          "struct F7{int a;char b[];};void f7(void){struct F7 q;q;}",
          "int main(void) {}"};
      for (ei = 0; ei < sizeof(k_trunc_69) / sizeof(k_trunc_69[0]); ei++) {
        size_t orig_sz, cut;
        for (pi = 0; pi < 2; pi++) {
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_trunc_69[ei]), &tree));
          orig_sz = tree->base_tokens->size;
          for (cut = 1; cut < orig_sz; cut++) {
            cdd_cst_tree_t *t2 = NULL;
            size_t wi;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_trunc_69[ei]), &t2));
            for (wi = cut; wi < orig_sz; wi++) {
              t2->base_tokens->tokens[wi].length = 0;
              t2->base_tokens->tokens[wi].kind = CDD_TOKEN_OTHER;
            }
            memset(&cfg, 0, sizeof(cfg));
            cfg.target_profile = (pi == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                           : CDD_TARGET_PROFILE_MSVC_LEGACY;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(t2, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t2));
          }
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 4. Fault-injection sweep across all 6.9 paths (Modern & Legacy C89) */
  {
    static const char *const k_faults_69[] = {
        "#include <stdcountof.h>\n"
        "#define M_MA69 max_align_t\n"
        "WRAP_PTR_69(int *) g_atp69;\n"
        "static_assert(sizeof(int) >= 2);\n"
        "typedef struct FNode69 { int lv; char d[]; } FNode69;\n"
        "struct ZF69 { int a; int b[0]; };\n"
        "int ff_mod69(FNode69 o) {\n"
        "  int a[3] = {1, 2, 3};\n"
        "  max_align_t m = {0};\n"
        "  FNode69 q;\n"
        "  FNode69 q2 = {0};\n"
        "  FNode69 q3 = o;\n"
        "  q.lv = (int)_Countof(a) + (int)countof(a);\n"
        "  return q.lv + q2.lv + q3.lv + (int)sizeof(m);\n"
        "}\n",
        "#include <stdarg.h>\n"
        "struct V69 { _Static_assert(1, \"v\"); int d; };\n"
        "struct CF69 { int h; char t[]; int z[0]; };\n"
        "_Noreturn void die69(int s);\n"
        "void helper69();\n"
        "void helper69(void);\n"
        "void helper69() { max_align_t m; (void)m; }\n"
        "int vfn69(int n, ...) {\n"
        "  va_list a, b; va_start(a, n); va_copy(b, a);\n"
        "  va_end(b); va_end(a); helper69(); return n;\n"
        "}\n"
        "int main() { if (vfn69(1, 2) < 0) die69(1); helper69(); }\n",
        "_Noreturn void die69b(int s); int main() { lbl69: die69b(0); }\n"};
    size_t fi;
    for (fi = 0; fi < sizeof(k_faults_69) / sizeof(k_faults_69[0]); fi++) {
      int fk;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (fi == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                     : CDD_TARGET_PROFILE_MSVC_LEGACY;
      for (fk = 1; fk <= 2500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.3 in `c_lowering`: `_Atomic` pointer
 * `(void *)`/`(const void *)` casts on memory APIs, `#define _Atomic` /
 * `#define valkey_atomic _Atomic` macro lowering, and 1-byte packed
 * `_Atomic(uint8_t)` / `atomic_uchar` / `atomic_bool` storage preservation.
 * @return greatest_test_res
 */
TEST test_c_lowering_ws5_73_packed_atomic_u8_and_mem_casts(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *c73_a =
      "#include <stdatomic.h>\n"
      "typedef unsigned char uint8_t;\n"
      "typedef unsigned long size_t;\n"
      "#define valkey_atomic _Atomic\n"
      "#define DECL_AT_U8(x) _Atomic ( uint8_t ) x\n"
      "#define DECL_AT_PTR(x) _Atomic(void *) x\n"
      "#define DECL_AT_FP(x) _Atomic(int (*)(int)) x\n"
      "#define NOOP_AT \"_Atomic(int) \\\"q\\\"\" /* _Atomic */ 'a' x_Atomic "
      "_Atomic_y\n";
  const char *c73_b =
      "void free(void *p);\n"
      "void zfree(void *p);\n"
      "void *memset(void *p, int c, size_t n);\n"
      "void *memcpy(void *d, const void *s, size_t n);\n"
      "int memcmp(const void *a, const void *b, size_t n);\n"
      "struct payloadHeader {\n"
      "  _Atomic(uint8_t) type;\n"
      "  atomic_uchar flags;\n"
      "  atomic_bool ok;\n"
      "  uint8_t pad;\n"
      "};\n"
      "struct queue { _Atomic(void *) *buffer; };\n"
      "struct Vtbl { void (*free)(void *); };\n"
      "struct ExtQ { _Atomic(int) *ext_buf; atomic_uchar ext_arr[4]; };\n";
  const char *c73_c1 =
      "int run_q(struct queue *q, struct queue qv, struct payloadHeader *ph,\n"
      "          struct Vtbl *vt, struct UnkQ *uq, _Atomic int *ap,\n"
      "          atomic_int *aip, int *np) {\n"
      "  _Atomic int av = 0;\n"
      "  int old = atomic_fetch_add_explicit(&ph->type, 1, "
      "memory_order_relaxed);\n"
      "  zfree(q->buffer);\n"
      "  zfree(qv.buffer);\n"
      "  free(ap);\n"
      "  memset(&av, 0, sizeof(av));\n";
  const char *c73_c2 =
      "  memcpy(q->buffer, aip, 4);\n"
      "  if (memcmp(q->buffer, ap, 4) == 0) {}\n"
      "  free((void *)ap);\n"
      "  if (memcmp((const void *)ap, (const void *)aip, 4) == 0) {}\n"
      "  free(np);\n"
      "  vt->free(ap);\n"
      "  zfree(uq->ext_buf);\n"
      "  zfree(uq->ext_arr);\n"
      "  return old;\n"
      "}\n";
  static const char *const k_def_edges[] = {
      "#define _Atomic(T) struct { T v; }\nint g;\n",
      "#define _Atomic( ) bad\nint g;\n",
      "#define _Atomic __fallback_at",
      "#define _Atomic(T) T",
      "#define _Atomic",
      "#define _Atomic(",
      "#define _Atomic(\tT_long_0123456789012345678901234567890123456789012345"
      "67890123456789) T",
      "  #  define valkey_atomic2 _Atomic\nvoid fn_at_unnamed(_Atomic int);\n",
      "#define PREFIX_Atomic",
      "#define TAIL_U _Atomic + _a",
      "#define OTHER_U _Alignas(4) _Atomic",
      "#define DBL_U __Atomic + _Atomic",
      "#define SUF_ALNUM _Atomic2 + _Atomic",
      "#define TAB_AT _Atomic\t(int)",
      "#define PAR_STAR _Atomic(int (*)(int) *)",
      "#define BAD_UNCLOSED(x _Atomic",
      "#define END_AT x + _Atomic",
      "#define UNCL_AT _Atomic((int)",
      "#define EMPTY_AT _Atomic( ) x",
      "#define ESC_EOF \"_Atomic\\",
      "#define SLASH_AT 1 / 2 + _Atomic /",
      "#define CMT_STAR /* a * b */ _Atomic\nint g;\n",
      "#define UNTERM_Q \"_Atomic\nint g;\n",
      "#define UNTERM_C /* _Atomic\nint g;\n",
      "typedef int MyAtTd;\n_Atomic int;\nvoid zfree(void *p){if(p){}}\n",
      ("MY_DECL(_Atomic int *unk_ap, *unk_ap2);\n"
       "MY_DECL(_Atomic int unk_av); MY_DECL(int unk_plain);\n"
       "void zfree(void *p); void *memset(void *, int, unsigned long);\n"
       "void f(int *np) {\n"
       "  zfree(unk_ap); zfree(unk_ap2); zfree(unk_plain); zfree(0);\n"
       "  zfree(*np); zfree(sizeof np);\n"
       "  memset(&unk_av, 0, 4); memset(&unk_plain, 0, 4);\n"
       "  zfree(); zfree(1 + 2);\n"
       "}\n"),
      ("void f_pre(struct UnkQ *uq, struct UnkQ uqv) {\n"
       "  uq->after_rb = 0; uqv.after_rb = 0;\n"
       "}\n"
       "void dummy_rb(void) {}\n"
       "MY_DECL(_Atomic int *after_rb);\n"
       "struct ExtQ2 {\n"
       "  _Atomic int non_at_sc;\n"
       "  unsigned int *plain_u;\n"
       "};\n"
       "void zfree(void *p);\n"
       "void f2(struct UnkQ *uq, struct UnkQ uqv) {\n"
       "  zfree(uqv.after_rb); zfree(uq->non_at_sc); zfree(uq->plain_u);\n"
       "  zfree((void *)uq->after_rb);\n"
       "}\n")};
  static const char *const k_oom_defs[] = {
      "#define _Atomic(T) struct { T v; }\nint g;\n",
      "#define _Atomic( ) bad\nint g;\n",
      ("#define M_PTR_012345678901234567890123456789012345 "
       "_Atomic(unsigned long int /* 012345678901234567890123456789012345 */ "
       "*)\n"
       "int g;\n"),
      ("#define M_VAL_012345678901234567890123456789012345678901234 "
       "_Atomic(unsigned long int /* 012345678901234567890123456789012345 */)\n"
       "int g;\n"),
      ("#define M_PRE_0123456789012345678901234567890123456789012345 _Atomic "
       "/* 0123456789012345678901234567890123456789012345678901234567890123 "
       "*/\n"
       "int g;\n")};
  char full_c73[2600];
  size_t di;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;

  ASSERT(CDD_SNPRINTF(full_c73, sizeof(full_c73), "%s%s%s%s", c73_a, c73_b,
                      c73_c1, c73_c2) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 1-byte atomic typedefs & lowered packed struct field */
  ASSERT(strstr(out, "#ifndef CDD_STDATOMIC_TYPES_DEFINED") != NULL);
  ASSERT(strstr(out, "typedef volatile unsigned char atomic_bool;") != NULL);
  ASSERT(strstr(out, "typedef volatile unsigned char atomic_uchar;") != NULL);
  ASSERT(strstr(out, "volatile uint8_t type;") != NULL);
  /* 1-byte `uint8_t` temporary inferred for `atomic_fetch_add(&ph->type, 1)` */
  ASSERT(strstr(out, "uint8_t __cdd_at_1;") != NULL);
  /* `#define` atomic lowering */
  ASSERT(strstr(out, "#define valkey_atomic volatile") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_U8(x) volatile uint8_t x") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_PTR(x) void * volatile x") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_FP(x) volatile int (*)(int) x") != NULL);
  /* Memory API `(void *)` / `(const void *)` casts */
  ASSERT(strstr(out, "zfree((void *)(q->buffer));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(qv.buffer));") != NULL);
  ASSERT(strstr(out, "free((void *)(ap));") != NULL);
  ASSERT(strstr(out, "memset((void *)(&av), 0,") != NULL);
  ASSERT(strstr(out, "memcpy((void *)(q->buffer), (const void *)(aip), 4);") !=
         NULL);
  ASSERT(strstr(out, "memcmp((const void *)(q->buffer), (const void *)(ap),") !=
         NULL);
  ASSERT(strstr(out, "free((void *)ap);") != NULL);
  ASSERT(strstr(out, "memcmp((const void *)ap, (const void *)aip, 4)") != NULL);
  ASSERT(strstr(out, "free(np);") != NULL);
  ASSERT(strstr(out, "vt->free(ap);") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_buf));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_arr));") != NULL);
  free(out);
  out = NULL;

  for (di = 0; di < sizeof(k_def_edges) / sizeof(k_def_edges[0]); di++) {
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_def_edges[di]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    if (di == 0)
      ASSERT(strstr(out, "#define _Atomic(T) volatile T\n") != NULL);
    else if (di == 1 || di == 2)
      ASSERT(strstr(out, "#define _Atomic volatile") != NULL);
    else if (di == 3)
      ASSERT(strstr(out, "#define _Atomic(T) volatile T") != NULL);
    free(out);
    out = NULL;
  }

  /* Mutated `CDD_TOKEN_KEYWORD_ATOMIC` coverage */
  {
    size_t mi;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("_Atomic int g_kw_at;\n"),
                            &tree));
    for (mi = 0; mi < tree->base_tokens->size; mi++) {
      if (tree->base_tokens->tokens[mi].length == 7 &&
          memcmp(tree->base_tokens->tokens[mi].start, "_Atomic", 7) == 0) {
        tree->base_tokens->tokens[mi].kind = CDD_TOKEN_KEYWORD_ATOMIC;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Token-trim loop on memory API call */
  {
    const char *trim_src = "void zfree(void *p); void f(int *p){ zfree(p); }\n";
    size_t saved_sz;
    size_t tr;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trim_src), &tree));
    saved_sz = tree->base_tokens->size;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    for (tr = 1; tr < saved_sz; tr++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(trim_src), &tree));
      tree->base_tokens->size = saved_sz - tr;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tree->base_tokens->size = saved_sz;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 600; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_cdd_sem_fail_step = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_sem_fail_step;
      g_cdd_sem_fail_step = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 6000; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_cdd_step_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 150; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_gnu_malloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_gnu_malloc_fail;
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 120; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_gnu_replace_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_gnu_replace_fail;
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 200; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (di = 0; di < sizeof(k_oom_defs) / sizeof(k_oom_defs[0]); di++) {
      for (fk = 1; fk <= 500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.5.3e: MSVC preprocessor `C4067` and
 * `C5106`/`C5105` sanitization (`c_low_sanitize_msvc_preproc_c4067_c5106`).
 * @return greatest_test_res
 */
TEST test_c_lowering_ws5_75_preproc_c4067_c5106(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char *const k_75_chunks[] = {
      ("#define NO_DEF_LIT \"defined(X)\" + 'a' /* defined(Y) */ // "
       "defined(Z)\n"
       "#define VERY_LONG_MACRO_NAME_EXCEEDING_SIXTY_FOUR_CHARACTERS_LIMIT_"
       "0123456789 (defined(A))\n"
       "#define HAS_AB ( // cmt \\\n a\\b || defined(A) \\\r\n || \"q\"[0] == "
       "'q' || 1 / 2 || \\\n defined(B))\t/* a * b */ // ln   \t\n"
       "#define FN0() (defined(A) || defined(B))\n"
       "#define FN1( x ) (defined(A) && (x))\n"
       "#define FN_EMP_B(defined)   \t\n"
       "#define FN_LONGP("
       "param_name_over_sixty_four_characters_long_01234567890123456789012345"
       ") (defined(A))\n"),
      ("#define FN_OVER256(x) (defined(A) && "
       "(1111111111+2222222222+3333333333+4444444444+5555555555+6666666666+"
       "7777777777+8888888888+9999999999+1111111111+2222222222+3333333333+"
       "4444444444+5555555555+6666666666+7777777777+8888888888+9999999999+"
       "1111111111+2222222222+3333333333+4444444444+5555555555+6666666666+"
       "7777777777+8888888888+9999999999+(x)))\n"),
      ("#define FN2(a, b) (defined(A) && (a) && (b))\n"
       "#define FN_C1(x) (defined(C1) && (x))\n"
       "#define FN_C2(x) (defined(C2) && (x))\n"
       "#define FN_C3(x) (defined(C3) && (x))\n"
       "#define FN_C4(x) (defined(C4) && (x))\n"
       "#define FN_C5(x) (defined(C5) && (x))\n"
       "#define FN_C6(x) (defined(C6) && (x))\n"
       "#define FN_OVER8(x) (defined(C7) && (x))\n"),
      ("#if FN0() && FN1(1 + (2 * 3)) && FN1 + 1 && FN1;   \n"
       "int g_fn_exp = 1;\n"
       "#elif FN1(0);\n"
       "int g_fn_exp = 2;\n"
       "#else EXTRA_ELSE_TOK   \n"
       "int g_fn_exp = 3;\n"
       "#endif FOO_GUARD * MID */ *   \n"
       "#if FN1\n#endif\n"
       "#if PLAIN_X == 1\n"
       "#else /* already_ok */\n"
       "#endif // already_ln\n"),
      ("#ifdef 0\nint g_d0 = 1;\n#endif\n"
       "#ifdef 1 /* ok */\nint g_d1 = 1;\n#endif\n"
       "#ifndef 0\nint g_nd0 = 1;\n#endif\n"
       "#ifndef 1\nint g_nd1 = 1;\n#endif\n"
       "#ifdef (PAR_A)\nint g_pa = 1;\n#endif\n"
       "#ifndef (PAR_B)\nint g_pb = 1;\n#endif\n"),
      ("#ifdef ID_A && ID_B\nint g_ab = 1;\n#endif\n"
       "#ifndef ID_C || ID_D\nint g_cd = 1;\n#endif\n"
       "#ifdef ID_CMT /* trailing_ok */\nint g_ic = 1;\n#endif\n"
       "#ifdef ID_PLAIN\nint g_ip = 1;\n#endif\n")};
  char full_75[3200];
  size_t ci;
  size_t pos = 0;

  for (ci = 0; ci < sizeof(k_75_chunks) / sizeof(k_75_chunks[0]); ci++) {
    size_t cl = strlen(k_75_chunks[ci]);
    memcpy(full_75 + pos, k_75_chunks[ci], cl);
    pos += cl;
  }
  full_75[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_75), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#define NO_DEF_LIT") != NULL);
  ASSERT(strstr(out, "#define HAS_AB 1\n#else\n#define HAS_AB 0\n#endif") !=
         NULL);
  ASSERT(strstr(out, "#if ((defined(A) || defined(B))) && "
                     "((defined(A) && ((1 + (2 * 3))))) && FN1 + 1 && FN1\n") !=
         NULL);
  ASSERT(strstr(out, "#elif ((defined(A) && ((0))))\n") != NULL);
  ASSERT(strstr(out, "#else /* EXTRA_ELSE_TOK */") != NULL);
  ASSERT(strstr(out, "#endif /* FOO_GUARD * MID  / * */") != NULL);
  ASSERT(strstr(out, "#if 0\nint g_d0 = 1;") != NULL);
  ASSERT(strstr(out, "#if 1\nint g_d1 = 1;") != NULL);
  ASSERT(strstr(out, "#if 1\nint g_nd0 = 1;") != NULL);
  ASSERT(strstr(out, "#if 0\nint g_nd1 = 1;") != NULL);
  ASSERT(strstr(out, "#if defined(PAR_A)") != NULL);
  ASSERT(strstr(out, "#if !defined(PAR_B)") != NULL);
  ASSERT(strstr(out, "#if defined(ID_A) && ID_B") != NULL);
  ASSERT(strstr(out, "#if !defined(ID_C) || ID_D") != NULL);
  ASSERT(strstr(out, "#ifdef ID_CMT") != NULL);
  ASSERT(strstr(out, "#ifdef ID_PLAIN") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Malformed/edge directive token slices via post-parse token mutation */
  {
    static const char *const k_mut_pp = "#define M_UNCL(x defined\n"
                                        "#define M_EMP (defined(A))\n"
                                        "#define M_BSL (defined(A))\n"
                                        "#define M_SLH (defined(A))\n"
                                        "#define M_UNCL_CMT 1 /* unclosed\n"
                                        "#define FN_OK(x) (defined(A) && (x))\n"
                                        "#if FN_OK((1)\n"
                                        "#else\n"
                                        "#endif\n"
                                        "#ifdef 0x\n#endif\n"
                                        "#ifdef +\n#endif\n"
                                        "#ifdef \n#endif\n"
                                        "#if;\n#endif\n";
    size_t ti;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_mut_pp), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
          memcmp(tk->start, "#define M_EMP", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_EMP defined(A) /* uncl";
        tk->length = 32;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
                 memcmp(tk->start, "#define M_BSL", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_BSL defined(A) \\";
        tk->length = 26;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
                 memcmp(tk->start, "#define M_SLH", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_SLH defined(A) /";
        tk->length = 26;
      } else if (tk->kind == CDD_TOKEN_PREPROC_ELSE) {
        tk->start = (const uint8_t *)"#";
        tk->length = 1;
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF && tk->length == 8 &&
                 memcmp(tk->start, "#ifdef +", 8) == 0) {
        /* Test `#ifdef +` plus a 1-char `#` IFDEF on the next `#ifdef ` */
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF && tk->length == 7 &&
                 memcmp(tk->start, "#ifdef ", 7) == 0) {
        tk->start = (const uint8_t *)"# ";
        tk->length = 2;
      }
    }
    if (tree->base_tokens->size > 0) {
      ASSERT_EQ(CDD_C_SUCCESS, c_low_sanitize_msvc_preproc_c4067_c5106(tree));
      /* Exercise `#ifdef ` empty arg separately as well */
      tree->base_tokens->tokens[0].kind = CDD_TOKEN_PREPROC_IFDEF;
      tree->base_tokens->tokens[0].start = (const uint8_t *)"#ifdef ";
      tree->base_tokens->tokens[0].length = 7;
      tree->base_tokens->tokens[tree->base_tokens->size - 1].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_sanitize_msvc_preproc_c4067_c5106(tree));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_75_faults[] = {
        ("#define M_LIT \"q\" /* c */ // l\n"
         "#define HAS_D (defined(A) \\\r\n || \"s\"[0] || /* c */ // l\n"
         " defined(B))   \n"
         "#define F0() (defined(A))\n"
         "#define F1(x) (defined(A) && (x))\n"
         "#if F0() && F1(1);\n#elif F1(0);\n#else EX */\n#endif EN\n"),
        ("#ifdef 0\n#endif\n#ifdef 1 /* c */\n#endif\n"
         "#ifdef (A)\n#endif\n#ifndef B && C\n#endif\n"
         "#ifdef D /* c */\n#endif\n")};
    size_t fi;
    int fk;
    for (fi = 0; fi < sizeof(k_75_faults) / sizeof(k_75_faults[0]); fi++) {
      for (fk = 1; fk <= 800; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Suite registration for `transformer_c_lowering_suite`.
 */
SUITE(transformer_c_lowering_suite) {
  RUN_TEST(test_c_lowering_phase_3_1_modern_and_vla_hybrid);
  RUN_TEST(test_c_lowering_phase_3_2_legacy_msvc_c89);
  RUN_TEST(test_c_lowering_phase_3_3_interop);
  RUN_TEST(test_c_lowering_errors_and_oom);
  RUN_TEST(test_c_lowering_branches_and_pipeline_c89);
  RUN_TEST(test_c_lowering_golden_exhaustive_legacy_modern);
  RUN_TEST(test_c_lowering_complete_coverage);
  RUN_TEST(test_c_lowering_modern_branch_completion);
  RUN_TEST(test_c_lowering_legacy_branch_completion);
  RUN_TEST(test_cross_pass_pipeline_and_int128_coverage);
  RUN_TEST(test_c_lowering_multidim_vla_cl_desig_and_gnu_pipeline);
  RUN_TEST(test_c_lowering_long_tokens_and_attr_caps);
  RUN_TEST(test_c_lowering_const_block_cl_and_nested_file_cl);
  RUN_TEST(test_c_lowering_zero_patch_branch_completion);
  RUN_TEST(test_c_lowering_repro_1_2_3_anon_atomic_c23_safety);
  RUN_TEST(test_c_lowering_repro_4_5_inline_param_watcom_hygiene);
  RUN_TEST(test_c_lowering_repro_6_7_hoisting_for_vla_const_fold);
  RUN_TEST(test_c_lowering_repro_8_desig_struct_arrays_and_cl);
  RUN_TEST(test_c_lowering_repro_branch_and_fault_completion);
  RUN_TEST(test_c_lowering_wave02_typedef_attrs_ckd_and_hoist);
  RUN_TEST(test_c_lowering_cl_disambig_reparse_and_array_hoist);
  RUN_TEST(test_c_lowering_dynamic_atomic_vars_scaling_and_oom);
  RUN_TEST(test_c_lowering_modern_and_legacy_100pct_completion);
  RUN_TEST(test_c_lowering_ws3_noreturn_restrict_and_inline_hygiene);
  RUN_TEST(test_c_lowering_ws4_61_64_hoisting_const_and_str_arrays);
  RUN_TEST(test_c_lowering_ws4_65_compound_literals_and_desig_inits);
  RUN_TEST(test_c_lowering_ws4_66_bool_conversions);
  RUN_TEST(test_c_lowering_ws4_67_ieee754_div0);
  RUN_TEST(test_c_lowering_ws4_68_const_zero_dce);
  RUN_TEST(test_c_lowering_ws4_69_sa_maxalign_countof_fam_c89);
  RUN_TEST(test_c_lowering_ws5_73_packed_atomic_u8_and_mem_casts);
  RUN_TEST(test_c_lowering_ws5_75_preproc_c4067_c5106);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_H */
