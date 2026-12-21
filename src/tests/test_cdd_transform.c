/**
 * @file test_cdd_transform.c
 * @brief Standalone C89 unit test suite for `c_cdd_transform` (including MS-DOS
 * 16-bit I86 and 32-bit I386 targets).
 */

/* clang-format off */
#include <stdlib.h>
#include <string.h>
#include <greatest.h>
#include <c_str_span.h>
#include "c_cdd/code_writer.h"
#include "c_cdd/context.h"
#include "c_cdd/memory.h"
#include "cdd_c_error.h"
#include "cdd_cst_transform.h"
#include "cdd_int128.h"
#include "classes/emit/cdd_cst_emit.h"
#include "classes/parse/cdd_cst_parser.h"
#include "routes/parse/cli_cst.h"
#include "cdd_test_helpers/cdd_greatest_oom.h"
/* clang-format on */

/**
 * @brief Verify error string formatting and error preservation helpers.
 *
 * @return Greatest test result status.
 */
TEST test_error_helpers(void) {
  const char *msg = NULL;
  cdd_c_error_t rc;

  rc = cdd_c_strerror(CDD_C_SUCCESS, &msg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(msg != NULL);

  rc = cdd_c_strerror(CDD_C_ERROR_INVALID_ARGUMENT, &msg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(msg != NULL);

  rc = cdd_c_strerror(CDD_C_SUCCESS, NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_c_keep_err(CDD_C_ERROR_MEMORY, CDD_C_ERROR_IO));
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_c_keep_err(CDD_C_SUCCESS, CDD_C_ERROR_IO));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_c_keep_err(CDD_C_SUCCESS, CDD_C_SUCCESS));
  PASS();
}

/**
 * @brief Verify default `cdd_context_t` initialization and global accessors.
 *
 * @return Greatest test result status.
 */
TEST test_context_defaults(void) {
  cdd_context_t ctx;
  const cdd_context_t *global_ctx = NULL;
  void *ptr = NULL;
  cdd_c_error_t rc;

  rc = cdd_context_init_default(&ctx);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(ctx.allocator.malloc_fn != NULL);
  ASSERT(ctx.allocator.free_fn != NULL);

  rc = ctx.allocator.malloc_fn((size_t)32, &ptr);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(ptr != NULL);

  rc = ctx.allocator.free_fn(ptr);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_context_get_global(&global_ctx);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(global_ctx != NULL);
  PASS();
}

/**
 * @brief Verify in-memory `cdd_code_writer_t` indentation and formatting.
 *
 * @return Greatest test result status.
 */
TEST test_code_writer_buffer(void) {
  cdd_code_writer_t writer;
  cdd_c_error_t sticky = CDD_C_SUCCESS;
  char *out = NULL;
  cdd_c_error_t rc;

  rc = cdd_code_writer_init_buffer(&writer);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_writeln(&writer, "int f(void) {");
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_indent(&writer);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_printf(&writer, "return %d;\n", 42);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_dedent(&writer);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_write(&writer, "}\n");
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_code_writer_check_error(&writer, &sticky);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(CDD_C_SUCCESS, sticky);

  rc = cdd_code_writer_take_string(&writer, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(out != NULL);
  ASSERT(strstr(out, "return 42;") != NULL);

  free(out);
  rc = cdd_code_writer_free(&writer);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  PASS();
}

/**
 * @brief Verify 128-bit integer polyfill addition, subtraction, and multiply.
 *
 * @return Greatest test result status.
 */
TEST test_int128_arithmetic(void) {
  cdd_uint128_t a;
  cdd_uint128_t b;
  cdd_uint128_t sum;
  cdd_uint128_t diff;
  cdd_uint128_t prod;
  cdd_c_error_t rc;

  rc = cdd_make_uint128((uint64_t)0, (uint64_t)0xFFFFFFFFUL, &a);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_make_uint128((uint64_t)0, (uint64_t)1, &b);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_uint128_add(a, b, &sum);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ((uint64_t)0, sum.high);
  ASSERT_EQ(((uint64_t)1 << 32), sum.low);

  rc = cdd_uint128_sub(sum, b, &diff);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(a.low, diff.low);

  rc = cdd_make_uint128((uint64_t)0, (uint64_t)1000000UL, &a);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_make_uint128((uint64_t)0, (uint64_t)1000000UL, &b);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_uint128_mul(a, b, &prod);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ((uint64_t)0, prod.high);
  ASSERT_EQ(((uint64_t)1000000UL * (uint64_t)1000000UL), prod.low);
  PASS();
}

/**
 * @brief Verify lossless CST parsing and re-emission round-trip.
 *
 * @return Greatest test result status.
 */
TEST test_cst_parse_emit_roundtrip(void) {
  static char src[] = "int add(int a, int b) {\n  return a + b;\n}\n";
  cdd_cst_tree_t *tree = NULL;
  char *emitted = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(tree != NULL);

  rc = cdd_cst_emit(tree, &emitted);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_NOT_NULL(emitted);
  ASSERT_TEXT_EQ(src, emitted);

  free_rc = c_cdd_do_free(emitted);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  PASS();
}

/**
 * @brief LIFO `DEFER` callback releasing a heap pointer slot through
 * `c_cdd_do_free`.
 *
 * @param[in,out] udata Pointer to `char *` slot (`char **`).
 * @return `GREATEST_ERR_SUCCESS` on clean release, or `GREATEST_ERR_FAILURE`.
 */
NO_DISCARD static greatest_err_t test_defer_free_cdd_str_slot(void *udata) {
  char **slot = (char **)udata;
  char *ptr = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (slot == NULL || *slot == NULL) {
    return GREATEST_ERR_SUCCESS;
  }
  ptr = *slot;
  *slot = NULL;
  rc = c_cdd_do_free(ptr);
  if (rc != CDD_C_SUCCESS) {
    return GREATEST_ERR_FAILURE;
  }
  return GREATEST_ERR_SUCCESS;
}

/**
 * @brief Exhaustive `greatest_oom_target_cb` sweeping `cdd_code_writer_t`
 * buffer growth, indentation, formatting, and string extraction.
 *
 * @param[in,out] udata Optional unused closure pointer.
 * @return `GREATEST_ERR_SUCCESS` or `GREATEST_ERR_OUT_OF_MEMORY`.
 */
NO_DISCARD static greatest_err_t
test_sweep_code_writer_oom_target(void *udata) {
  cdd_context_t ctx;
  cdd_code_writer_t writer;
  char *out = NULL;
  greatest_err_t b_rc = GREATEST_ERR_SUCCESS;
  greatest_err_t u_rc = GREATEST_ERR_SUCCESS;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t f_rc = CDD_C_SUCCESS;

  memset(&writer, 0, sizeof(writer));
  b_rc = cdd_greatest_oom_bind_context(&ctx);
  if (b_rc != GREATEST_ERR_SUCCESS) {
    return b_rc;
  }
  rc = cdd_code_writer_init_buffer(&writer);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_writeln(&writer, udata != NULL ? (const char *)udata
                                                      : "int fn(void) {");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_indent(&writer);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_printf(&writer, "return %d;\n", 7);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_dedent(&writer);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_write(&writer, "}\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_code_writer_take_string(&writer, &out);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup:
  if (out != NULL) {
    f_rc = c_cdd_do_free(out);
  }
  if (f_rc == CDD_C_SUCCESS) {
    f_rc = cdd_code_writer_free(&writer);
  } else {
    cdd_c_error_t w_rc = cdd_code_writer_free(&writer);
    if (w_rc != CDD_C_SUCCESS) {
      f_rc = w_rc;
    }
  }
  u_rc = cdd_greatest_oom_unbind_defer(NULL);
  if (u_rc != GREATEST_ERR_SUCCESS) {
    return u_rc;
  }
  if (f_rc != CDD_C_SUCCESS) {
    return cdd_to_greatest_oom_err(f_rc);
  }
  return cdd_to_greatest_oom_err(rc);
}

/**
 * @brief Exhaustive `greatest_oom_target_cb` sweeping lossless CST parse,
 * `extern "C"` transformation, emission, and full AST cleanup.
 *
 * @param[in,out] udata Optional C snippet override (`char *`).
 * @return `GREATEST_ERR_SUCCESS` or `GREATEST_ERR_OUT_OF_MEMORY`.
 */
NO_DISCARD static greatest_err_t
test_sweep_cst_extern_c_oom_target(void *udata) {
  static char k_default_src[] = "int api(void);\n";
  cdd_context_t ctx;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *emitted = NULL;
  char *src = udata != NULL ? (char *)udata : k_default_src;
  greatest_err_t b_rc = GREATEST_ERR_SUCCESS;
  greatest_err_t u_rc = GREATEST_ERR_SUCCESS;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t f_rc = CDD_C_SUCCESS;

  memset(&cfg, 0, sizeof(cfg));
  b_rc = cdd_greatest_oom_bind_context(&ctx);
  if (b_rc != GREATEST_ERR_SUCCESS) {
    return b_rc;
  }
  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_transform_extern_c(tree, &cfg);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = cdd_cst_emit(tree, &emitted);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup:
  if (emitted != NULL) {
    f_rc = c_cdd_do_free(emitted);
  }
  if (tree != NULL) {
    cdd_c_error_t t_rc = cdd_cst_tree_free(tree);
    if (f_rc == CDD_C_SUCCESS) {
      f_rc = t_rc;
    }
  }
  u_rc = cdd_greatest_oom_unbind_defer(NULL);
  if (u_rc != GREATEST_ERR_SUCCESS) {
    return u_rc;
  }
  if (f_rc != CDD_C_SUCCESS) {
    return cdd_to_greatest_oom_err(f_rc);
  }
  return cdd_to_greatest_oom_err(rc);
}

/**
 * @brief Verify sticky and single-shot OOM sweeps, heap budgets, zero-alloc
 * invariants, and LIFO `DEFER` / `DEFER_FREE` cleanup across
 * `cdd_code_writer_t` and CST.
 *
 * @return Greatest test result status.
 */
TEST test_transform_oom_sweeps_and_budgets(void) {
  static char k_hdr[] = "int swept_fn(int a) {";
  static char k_decl[] = "int x;\n";
  static cdd_context_t ctx;
  static char *dup_s = NULL;
  void *raw_scratch = NULL;
  const char *err_msg = NULL;
  cdd_c_error_t c_rc = CDD_C_SUCCESS;

  dup_s = NULL;

  /* 1. Sticky & single-shot OOM sweeps verify 0 leaks and 0 double-frees */
  ASSERT_OOM_SWEEP(test_sweep_code_writer_oom_target, k_hdr, 1);
  ASSERT_OOM_SWEEP(test_sweep_code_writer_oom_target, k_hdr, 0);
  ASSERT_OOM_SWEEP(test_sweep_cst_extern_c_oom_target, k_decl, 1);
  ASSERT_OOM_SWEEP(test_sweep_cst_extern_c_oom_target, k_decl, 0);

  /* 2. Tracked context with LIFO DEFER/DEFER_FREE, zero-alloc, and budget */
  OOM_RESET();
  CDD_GREATEST_OOM_BIND_CONTEXT(&ctx);
  DEFER(cdd_greatest_oom_unbind_defer, &ctx);
  DEFER(test_defer_free_cdd_str_slot, &dup_s);

  raw_scratch = malloc(16U);
  ASSERT_NOT_NULL(raw_scratch);
  DEFER_FREE(raw_scratch);

  ASSERT_ZERO_ALLOCS(c_rc = cdd_c_strerror(CDD_C_ERROR_MEMORY, &err_msg));
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(err_msg);

  ASSERT_MAX_PEAK_BYTES(64U, c_rc = c_cdd_do_strdup("greatest_oom", &dup_s));
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(dup_s);
  ASSERT_STR_PREFIX(dup_s, "greatest");
  ASSERT_STR_SUFFIX(dup_s, "_oom");
  ASSERT_STR_SPAN_EQ("greatest", dup_s, 8U);
  ASSERT_SPAN_CASE_EQ("GREATEST_OOM", 12U, dup_s, 12U);

  /* Enforce live heap budget ceiling via 1-line OOM_SET_BUDGET */
  OOM_SET_BUDGET(16U);
  {
    void *over_budget = NULL;
    c_rc = c_cdd_do_malloc(32U, &over_budget);
    EXPECT_EQ_INT(CDD_C_ERROR_MEMORY, c_rc);
    EXPECT_NULL(over_budget);
  }
  OOM_SET_BUDGET(0U);

  c_rc = c_cdd_do_free(dup_s);
  dup_s = NULL;
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NO_LEAKS();
  PASS();
}

/** @brief Row definition for C89 `RUN_TABLE` CST transformation matrix. */
typedef struct cst_table_case {
  /** @brief Case suffix appended by `RUN_TABLE`. */
  const char *name;
  /** @brief Mutable input C source snippet for `az_span_create_from_str`. */
  char input[96];
  /** @brief Pipeline pass bitmask to execute. */
  unsigned int passes;
  /** @brief Expected substring present in transformed output. */
  const char *must_contain;
} cst_table_case_t;

/**
 * @brief Reusable assertion helper invoked via `CHECK_CALL` to validate emitted
 * CST output.
 *
 * @param[in] emitted Emitted C source buffer.
 * @param[in] must_contain Required substring in `emitted`.
 * @return Greatest test result status.
 */
TEST test_assert_valid_emitted_c_helper(const char *emitted,
                                        const char *must_contain) {
  ASSERT_NOT_NULL(emitted);
  ASSERT_GT(strlen(emitted), 0U);
  ASSERT_STR_CONTAINS(emitted, must_contain);
  PASS();
}

/**
 * @brief Parametric `RUN_TABLE` test body verifying CST pipeline cases with
 * `SCOPED_TRACE_BEGIN` / `SCOPED_TRACE_END` and `CHECK_CALL`.
 *
 * @param[in] row_ptr Pointer to `cst_table_case_t` row.
 * @return Greatest test result status.
 */
TEST test_cst_pipeline_table_row(void *row_ptr) {
  cst_table_case_t *row = (cst_table_case_t *)row_ptr;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  static char *emitted = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t free_rc = CDD_C_SUCCESS;

  emitted = NULL;

  ASSERT_NOT_NULL(row);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;

  SCOPED_TRACE_BEGIN(row->name);
  rc = cdd_cst_parse(az_span_create_from_str(row->input), &tree);
  ASSERT_EQ_INT(CDD_C_SUCCESS, rc);
  ASSERT_NOT_NULL(tree);

#if defined(CDD_DOS_I86_LEAN)
  if (row->passes != 0U) {
    rc = cdd_transform_extern_c(tree, &cfg);
  }
#else
  rc = cdd_transform_pipeline(tree, row->passes, &cfg);
#endif
  ASSERT_EQ_INT(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &emitted);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ_INT(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ_INT(CDD_C_SUCCESS, rc);

  DEFER(test_defer_free_cdd_str_slot, &emitted);
  CHECK_CALL(test_assert_valid_emitted_c_helper(emitted, row->must_contain));
  SCOPED_TRACE_END();
  PASS();
}

/**
 * @brief Verify `extern "C"` CST guard insertion pass.
 *
 * @return Greatest test result status.
 */
TEST test_transform_extern_c_pass(void) {
  static char src[] = "int foo(int x);\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *emitted = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  memset(&cfg, 0, sizeof(cfg));
  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_extern_c(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &emitted);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "__cplusplus") != NULL);
  ASSERT(strstr(emitted, "extern \"C\"") != NULL);

  free(emitted);
  PASS();
}

#if !defined(CDD_DOS_I86_LEAN)
/**
 * @brief Verify C99-to-C89/Watcom CST lowering pass (`//` comments and
 * `for`-init declaration hoisting).
 *
 * @return Greatest test result status.
 */
TEST test_transform_c_lowering_watcom(void) {
  static char src[] = "// line comment\n"
                      "int sum_n(int n) {\n"
                      "  int s = 0;\n"
                      "  for (int i = 0; i < n; i++) {\n"
                      "    s += i;\n"
                      "  }\n"
                      "  return s;\n"
                      "}\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *emitted = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_c_lowering(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &emitted);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "/*") != NULL);
  ASSERT(strstr(emitted, "for (int i") == NULL);

  free(emitted);
  PASS();
}

/**
 * @brief Verify multi-pass CST transformation pipeline (`CDD_PASS_GNU` +
 * `CDD_PASS_C_LOWERING`).
 *
 * @return Greatest test result status.
 */
TEST test_transform_pipeline_watcom(void) {
  static char src[] = "__attribute__((unused)) int id(int x) {\n"
                      "  return x;\n"
                      "}\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *emitted = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_pipeline(
      tree, (unsigned int)(CDD_PASS_GNU | CDD_PASS_C_LOWERING), &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &emitted);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "__attribute__") == NULL);
  ASSERT(strstr(emitted, "return x;") != NULL);

  free(emitted);
  PASS();
}

/**
 * @brief Verify end-to-end zero-patch porting pipeline across GNU, C99/C11,
 * LLP64, and BSD constructs from all 10 downstream port repositories.
 *
 * @return Greatest test result status.
 */
TEST test_zero_patch_porting_pipeline(void) {
  static const char *const k_lines[] = {
      "#define INTOFF ({ g_int++; asm volatile(\"\" : : : \"memory\"); })\n",
      "#define LITERAL(T) (T)\n",
      "typedef struct ep_port ep_port_t;\n",
      "typedef struct ep_port { int fd; } ep_port_t;\n",
      "typedef unsigned int WORD;\n",
      "struct Pair { int a; int b; } __packed;\n",
      "static const struct Pair k_pair = (struct Pair){ .b = 2, .a = 1 };\n",
      "typedef struct { int kind; union { void *p; double number; } u; } jv;\n",
      "static int g_int = 0;\n",
      "inline void helper_inl(void) { g_int++; }\n",
      "void empty_fn(void) {}\n",
      "void side_void(void) { helper_inl(); empty_fn(); }\n",
      "void VoidCaller(int c) { if (c) INTOFF; return side_void(); }\n",
      "double port_all(int n, double x) {\n",
      "  const int kMax = 8;\n",
      "  char seq[kMax];\n",
      "  char prefixes[n + 1][16];\n",
      "  const char *esc = \"\\e[0m\";\n",
      "  jv j = { 1, { .number = x } };\n",
      "  struct Pair p2 = LITERAL(struct Pair){ 3, 4 };\n",
      "  double inf = 1.0 / 0.0;\n",
      "  unsigned long fn_u = (unsigned long)side_void;\n",
      "  seq[0] = esc[0]; prefixes[0][0] = seq[0];\n",
      "  return j.u.number + (double)p2.a + inf + (double)fn_u +\n",
      "         (double)prefixes[0][0] + (double)k_pair.a;\n",
      "}\n"};
  char src[2048];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  src[0] = '\0';
  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_pipeline(tree,
                              (unsigned int)(CDD_PASS_MACROS | CDD_PASS_GNU |
                                             CDD_PASS_C_LOWERING |
                                             CDD_PASS_MSVC_PORT),
                              &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &out);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(out != NULL);

  ASSERT(strstr(out, "#pragma pack(push, 1)") != NULL);
  ASSERT(strstr(out, "#pragma pack(pop)") != NULL);
  ASSERT(strstr(out, "if (c) { g_int++;") != NULL);
  ASSERT(strstr(out, "_ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "side_void(); return;") != NULL);
  ASSERT(strstr(out, "char seq[8]") != NULL);
  ASSERT(strstr(out, "(*prefixes)[16]") != NULL);
  ASSERT(strstr(out, "\"\\033[0m\"") != NULL);
  ASSERT(strstr(out, "j.u.number = x;") != NULL);
  ASSERT(strstr(out, "((double)((float)(1e+300)))") != NULL);
  ASSERT(strstr(out, "uintptr_t") != NULL);
  ASSERT(strstr(out, "#define WORD __awm_tu_WORD") != NULL);
  ASSERT(strstr(out, "void empty_fn(void) {}") != NULL);

  free(out);
  PASS();
}

/**
 * @brief Verify standalone CLI dispatcher `--help` and invalid subcommand
 * error propagation.
 *
 * @return Greatest test result status.
 */
TEST test_cli_transform_dispatch(void) {
  char prog[] = "cdd-c-transform";
  char help_flag[] = "--help";
  char bad_cmd[] = "non_existent_command";
  char *argv_help[2];
  char *argv_bad[2];
  cdd_c_error_t rc;

  argv_help[0] = prog;
  argv_help[1] = help_flag;
  rc = cli_transform_dispatch_main(2, argv_help);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  argv_bad[0] = prog;
  argv_bad[1] = bad_cmd;
  rc = cli_transform_dispatch_main(2, argv_bad);
  ASSERT_NEQ(CDD_C_SUCCESS, rc);
  PASS();
}

/**
 * @brief Verify `CDD_PASS_GNULIB` template instantiation and multicall symbol
 * isolation + `main` signature normalization in the standalone transformer.
 *
 * @return Greatest test result status.
 */
TEST test_gnulib_and_multicall_standalone(void) {
  static char src[] = "#undef PACKAGE\n"
                      "int helper_val = @GNULIB_VAL@;\n"
                      "int main(void) { return helper_val; }\n";
  static const cdd_key_val_t k_defs[] = {{"PACKAGE", "\"sed\""}};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  memset(&cfg, 0, sizeof(cfg));
  cfg.is_autoconf_config_h = 1;
  cfg.autoconf_defines = k_defs;
  cfg.num_autoconf_defines = 1u;
  cfg.gnulib_default_zero = 1;
  cfg.multicall_prefix = "app_";
  cfg.normalize_main_signature = 1;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_pipeline(tree, (unsigned int)CDD_PASS_GNULIB, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &out);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(out != NULL);
  ASSERT(strstr(out, "#define PACKAGE \"sed\"") != NULL);
  ASSERT(strstr(out, "int app_helper_val = 0;") != NULL);
  ASSERT(strstr(out, "int app_main(int __cdd_argc, char *__cdd_argv[])") !=
         NULL);
  ASSERT(strstr(out, "(void)") == NULL);
  free(out);
  PASS();
}

/**
 * @brief Verify `CDD_PASS_TESTABLE` state-reset synthesis and
 * `--with-auto-win-msvc` caller-frame `vfork()` lowering in the standalone
 * transformer library.
 *
 * @return Greatest test result status.
 */
TEST test_testable_and_vfork_standalone(void) {
  static char src[] = "static int counter = 5;\n"
                      "int run_sub(void) {\n"
                      "  int pid = vfork();\n"
                      "  if (pid == 0) { counter = 0; _exit(0); }\n"
                      "  return counter;\n"
                      "}\n";
  static const cdd_key_val_t k_hooks[] = {{"_exit", "hook_exit"}};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t free_rc;

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  cfg.tu_stem = "sub";
  cfg.emit_tu_reset = 1;
  cfg.hook_calls = k_hooks;
  cfg.num_hook_calls = 1u;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_transform_pipeline(
      tree, (unsigned int)(CDD_PASS_MSVC_PORT | CDD_PASS_TESTABLE), &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  rc = cdd_cst_emit(tree, &out);
  free_rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, free_rc);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(out != NULL);
  ASSERT(strstr(out, "__CDD_AWM_VFORK_CALL") != NULL);
  ASSERT(strstr(out, "void cdd_testable_reset_sub(void)") != NULL);
  ASSERT(strstr(out, "counter = 5;") != NULL);
  ASSERT(strstr(out, "(void)__") == NULL);
  ASSERT(strstr(out, "; (void)") == NULL);
  free(out);
  PASS();
}
#endif /* !defined(CDD_DOS_I86_LEAN) */

/**
 * @brief Standalone `c_cdd_transform` test suite definition.
 */
SUITE(cdd_transform_suite) {
#if defined(CDD_DOS_I86_LEAN)
  static cst_table_case_t k_cst_cases[] = {
      {"extern_c_guard", "int proto(int a);\n", 1U, "extern \"C\""},
      {"noop_roundtrip", "int g(void) { return 1; }\n", 0U, "return 1;"}};
#else
  static cst_table_case_t k_cst_cases[] = {
      {"extern_c_guard", "int proto(int a);\n", (unsigned int)CDD_PASS_EXTERN_C,
       "extern \"C\""},
      {"gnu_attr_strip", "__attribute__((unused)) int g(void) { return 1; }\n",
       (unsigned int)CDD_PASS_GNU, "return 1;"}};
#endif

  RUN_TEST(test_error_helpers);
  RUN_TEST(test_context_defaults);
  RUN_TEST(test_code_writer_buffer);
  RUN_TEST(test_int128_arithmetic);
  RUN_TEST(test_cst_parse_emit_roundtrip);
  RUN_TEST(test_transform_extern_c_pass);
  RUN_TEST(test_transform_oom_sweeps_and_budgets);
  RUN_OOM_TEST(test_sweep_code_writer_oom_target, NULL, 1);
  RUN_TABLE(k_cst_cases, sizeof(k_cst_cases) / sizeof(k_cst_cases[0]), name,
            test_cst_pipeline_table_row);
#if !defined(CDD_DOS_I86_LEAN)
  RUN_TEST(test_transform_c_lowering_watcom);
  RUN_TEST(test_transform_pipeline_watcom);
  RUN_TEST(test_zero_patch_porting_pipeline);
  RUN_TEST(test_cli_transform_dispatch);
  RUN_TEST(test_gnulib_and_multicall_standalone);
  RUN_TEST(test_testable_and_vfork_standalone);
#endif
}

/** @brief Greatest test runner global state definitions. */
GREATEST_MAIN_DEFS();

/**
 * @brief Entry point for the standalone `c_cdd_transform` test runner.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument values.
 * @return 0 if all tests pass, non-zero otherwise.
 */
int main(int argc, char **argv) {
  GREATEST_MAIN_BEGIN();
  RUN_SUITE(cdd_transform_suite);
  GREATEST_MAIN_END();
}
