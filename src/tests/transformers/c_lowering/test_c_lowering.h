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
  h = (h ^ (unsigned long)tree->num_synthesized) * 16777619UL;
  h = (h ^ (unsigned long)tree->num_strings) * 16777619UL;
  h = (h ^
       (unsigned long)(tree->root != NULL ? tree->root->num_children : 0u)) *
      16777619UL;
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
 * @brief Checks whether `node` or any descendant references a token inside
 * `[base_b, base_b + base_n)`.
 *
 * @param[in] node CST node to inspect.
 * @param[in] base_b Start of `tree->base_tokens->tokens`.
 * @param[in] base_n Length of `tree->base_tokens->tokens`.
 * @param[out] out_has Set to 1 if a base token is found, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t test_c_low_node_has_base_tok(const cdd_cst_node_t *node,
                                                  const cdd_token_t *base_b,
                                                  size_t base_n, int *out_has) {
  size_t i;
  cdd_c_error_t rc;
  *out_has = 0;
  if (!node)
    return CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    const cdd_cst_child_t *ch = &node->children[i];
    if (ch->kind == CDD_CST_CHILD_TOKEN) {
      if (ch->val.token >= base_b && ch->val.token < base_b + base_n) {
        *out_has = 1;
        return CDD_C_SUCCESS;
      }
    } else {
      rc = test_c_low_node_has_base_tok(ch->val.node, base_b, base_n, out_has);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (*out_has)
        return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Emits `tree` to `*out_str` while omitting any leading root children
 * synthesized by `c_low_prepend_root` (whose tokens lie outside
 * `tree->base_tokens`).
 *
 * @param[in,out] tree Parsed CST tree.
 * @param[out] out_str Receives heap-allocated emitted C source.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t test_c_low_emit_without_shims(cdd_cst_tree_t *tree,
                                                   char **out_str) {
  size_t skip = 0;
  cdd_c_error_t rc;
  if (tree->root != NULL) {
    const cdd_token_t *base_b = tree->base_tokens->tokens;
    size_t base_n = tree->base_tokens->size;
    while (skip < tree->root->num_children) {
      const cdd_cst_child_t *ch = &tree->root->children[skip];
      int has_base = 0;
      if (ch->kind == CDD_CST_CHILD_TOKEN) {
        has_base = (ch->val.token >= base_b && ch->val.token < base_b + base_n)
                       ? 1
                       : 0;
      } else {
        rc = test_c_low_node_has_base_tok(ch->val.node, base_b, base_n,
                                          &has_base);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (has_base)
        break;
      skip++;
    }
    tree->root->children += skip;
    tree->root->num_children -= skip;
  }
  rc = cdd_cst_emit(tree, out_str);
  if (tree->root != NULL && skip > 0) {
    tree->root->children -= skip;
    tree->root->num_children += skip;
  }
  return rc;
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
  int dce_mutated = 0;
  int fi;
  unsigned long h0 = 0;
  unsigned long h1 = 0;
  unsigned long h2 = 0;
  unsigned long h3 = 0;
  char *post_mod_src = NULL;
  char *post_leg_src = NULL;
  const char *leg_in_src = tu_src;
  const char *dce_in_src = tu_src;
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
    CDD_STEP_FAIL_BEGIN(100000);
    rc = cdd_transform_c_lowering(t, cfg);
    tot_ms = 100000 - g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
    t = NULL;
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (fi = 1; fi <= tot_ms; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      CDD_STEP_FAIL_BEGIN(fi);
      g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
      CDD_STEP_FAIL_BEGIN(0);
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
  CDD_STEP_FAIL_BEGIN(100000);
  rc = c_lower_modern_passes(&lctx);
  mod_steps = 100000 - g_cdd_step_fail;
  CDD_STEP_FAIL_BEGIN(0);
  if (rc == CDD_C_SUCCESS)
    rc = test_c_low_token_hash(t, &h1);
  mod_mutated = (h1 != h0) ? 1 : 0;
  h2 = h1;
  if (rc == CDD_C_SUCCESS && mod_mutated) {
    rc = test_c_low_emit_without_shims(t, &post_mod_src);
    if (rc == CDD_C_SUCCESS && post_mod_src)
      leg_in_src = post_mod_src;
  }
  dce_in_src = leg_in_src;

  if (rc == CDD_C_SUCCESS && is_legacy_c89) {
    CDD_STEP_FAIL_BEGIN(100000);
    rc = c_lower_legacy_passes(&lctx);
    leg_steps = 100000 - g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    if (rc == CDD_C_SUCCESS)
      rc = test_c_low_token_hash(t, &h2);
    leg_mutated = (h2 != h1) ? 1 : 0;
    if (rc == CDD_C_SUCCESS && leg_mutated && with_dce) {
      rc = test_c_low_emit_without_shims(t, &post_leg_src);
      if (rc == CDD_C_SUCCESS && post_leg_src)
        dce_in_src = post_leg_src;
    }
  }

  if (rc == CDD_C_SUCCESS && with_dce && (is_msvc || is_legacy_c89)) {
    CDD_STEP_FAIL_BEGIN(100000);
    rc = c_lower_const_zero_dce(&lctx);
    dce_steps = 100000 - g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    if (rc == CDD_C_SUCCESS)
      rc = test_c_low_token_hash(t, &h3);
    dce_mutated = (h3 != h2) ? 1 : 0;
  }

  rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(lctx.sem_env));
  rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
  t = NULL;
  if (rc != CDD_C_SUCCESS) {
    free(post_mod_src);
    free(post_leg_src);
    return rc;
  }

  if (mod_mutated || (!leg_mutated && !dce_mutated)) {
    for (fi = 1; fi <= mod_steps; fi++) {
      rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      }
      CDD_STEP_FAIL_BEGIN(fi);
      g_cdd_last_alloc_err = c_lower_modern_passes(&lctx);
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
    }
  }

  if (is_legacy_c89 && (leg_mutated || (!mod_mutated && !dce_mutated))) {
    int leg_cap = leg_steps + 256;
    for (fi = 1; fi <= leg_cap; fi++) {
      int rem_leg = 0;
      rc = cdd_cst_parse(az_span_create_from_str(leg_in_src), &t);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      }
      CDD_STEP_FAIL_BEGIN(fi);
      g_cdd_last_alloc_err = c_lower_legacy_passes(&lctx);
      rem_leg = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
      if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem_leg > 0)
        break;
    }
  }

  if (with_dce && dce_mutated && dce_steps > 1) {
    int dce_cap = dce_steps + 256;
    for (fi = 1; fi <= dce_cap; fi++) {
      int rem_dce = 0;
      rc = cdd_cst_parse(az_span_create_from_str(dce_in_src), &t);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
      memset(&lctx, 0, sizeof(lctx));
      lctx.tree = t;
      lctx.config = cfg;
      lctx.is_msvc = is_msvc;
      lctx.is_legacy_c89 = is_legacy_c89;
      lctx.is_iso_c89 = is_iso_c89;
      rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                          cfg ? cfg->num_include_dirs : 0,
                                          &lctx.sem_env);
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      }
      CDD_STEP_FAIL_BEGIN(fi);
      g_cdd_last_alloc_err = c_lower_const_zero_dce(&lctx);
      rem_dce = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
      t = NULL;
      if (rc != CDD_C_SUCCESS) {
        free(post_mod_src);
        free(post_leg_src);
        return rc;
      }
      if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem_dce > 0)
        break;
    }
  }

  free(post_mod_src);
  free(post_leg_src);
  return CDD_C_SUCCESS;
}

/**
 * @brief Runs `g_cdd_alloc_fail` OOM sweeps over `cdd_transform_c_lowering` up
 * to `max_iters`, optionally skipping redundant
 * `cdd_cst_build_semantic_info_ex` allocations.
 *
 * @param[in] tu_src C translation unit source text.
 * @param[in] cfg Lowering configuration.
 * @param[in] test_sem_oom Non-zero to also fault-inject semantic builder OOMs.
 * @param[in] max_iters Maximum number of lowering OOM steps to sweep.
 * @return CDD_C_SUCCESS on success, or error code if parsing/cleanup fails.
 */
static cdd_c_error_t
test_c_low_sweep_allocs_max(const char *tu_src,
                            const cdd_transform_config_t *cfg, int test_sem_oom,
                            int max_iters) {
  cdd_cst_tree_t *t = NULL;
  cdd_cst_scope_env_t *sem_tmp = NULL;
  int start_fi = 1;
  int fi;
  cdd_c_error_t rc;

  if (!test_sem_oom) {
    int sem_used = 0;
    rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_alloc_fail = 100000;
    rc = cdd_cst_build_semantic_info_ex(t, cfg ? cfg->include_dirs : NULL,
                                        cfg ? cfg->num_include_dirs : 0,
                                        &sem_tmp);
    sem_used = 100000 - g_cdd_alloc_fail;
    g_cdd_alloc_fail = 0;
    rc = cdd_c_keep_err(rc, cdd_cst_scope_env_free(sem_tmp));
    rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
    t = NULL;
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sem_used > 0)
      start_fi = sem_used + 1;
  }

  for (fi = start_fi; fi <= start_fi + max_iters; fi++) {
    int rem = 0;
    rc = cdd_cst_parse(az_span_create_from_str(tu_src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_alloc_fail = fi;
    g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
    rem = g_cdd_alloc_fail;
    g_cdd_alloc_fail = 0;
    rc = cdd_cst_tree_free(t);
    t = NULL;
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rem > 0)
      break;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Runs `g_cdd_alloc_fail` OOM sweeps over `cdd_transform_c_lowering`,
 * optionally skipping redundant `cdd_cst_build_semantic_info_ex` allocations.
 *
 * @param[in] tu_src C translation unit source text.
 * @param[in] cfg Lowering configuration.
 * @param[in] test_sem_oom Non-zero to also fault-inject semantic builder OOMs.
 * @return CDD_C_SUCCESS on success, or error code if parsing/cleanup fails.
 */
static cdd_c_error_t test_c_low_sweep_allocs(const char *tu_src,
                                             const cdd_transform_config_t *cfg,
                                             int test_sem_oom) {
  return test_c_low_sweep_allocs_max(tu_src, cfg, test_sem_oom, 500);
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

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_H */
