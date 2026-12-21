/**
 * @file test_oom.c
 * @brief Standalone C89 deterministic OOM fault-sweep verification using
 * `greatest.h` and `cdd_greatest_oom.h`.
 */

/* clang-format off */
#include <greatest.h>
#include "c_cdd/code_writer.h"
#include "c_cdd/context.h"
#include "c_cdd/memory.h"
#include "cdd_test_helpers/cdd_greatest_oom.h"
/* clang-format on */

/**
 * @brief OOM sweep target exercising `cdd_code_writer_t` buffer emission.
 *
 * @param[in] udata Optional unused user closure.
 * @return `GREATEST_ERR_SUCCESS` or `GREATEST_ERR_OUT_OF_MEMORY`.
 */
NO_DISCARD static greatest_err_t test_sweep_emit_oom_target(void *udata) {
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
                                                      : "struct S { int x; };");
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
 * @brief Verifies sticky and single-shot OOM sweeps on `cdd_code_writer_t`.
 * @return Greatest test result.
 */
TEST test_emit_oom_sweep(void) {
  ASSERT_OOM_SWEEP(test_sweep_emit_oom_target, NULL, 1);
  ASSERT_OOM_SWEEP(test_sweep_emit_oom_target, NULL, 0);
  DEFER(cdd_greatest_oom_unbind_defer, NULL);
  PASS();
}

/** @brief Suite for standalone emitter OOM verification. */
SUITE(emit_oom_suite) {
  RUN_TEST(test_emit_oom_sweep);
  RUN_OOM_TEST(test_sweep_emit_oom_target, NULL, 1);
}

/** @brief Greatest runner state definitions. */
GREATEST_MAIN_DEFS();

/**
 * @brief Standalone OOM test runner entry point.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @return `EXIT_SUCCESS` if all OOM sweeps pass, `EXIT_FAILURE` otherwise.
 */
int main(int argc, char **argv) {
  GREATEST_MAIN_BEGIN();
  RUN_SUITE(emit_oom_suite);
  GREATEST_MAIN_END();
}
