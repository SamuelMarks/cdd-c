/**
 * @file test_cdd_c_error.h
 * @brief Unit tests and mocks in test_cdd_c_error.h.
 */
#ifndef TEST_CDD_C_ERROR_H
#define TEST_CDD_C_ERROR_H

/* clang-format off */
#include "greatest.h"
#include "cdd_c_error.h"
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test test_cdd_c_strerror.
 * @return Greatest test result.
 */
TEST test_cdd_c_strerror(void) {
  const char *out = NULL;
  cdd_c_error_t rc = 0;

  rc = cdd_c_strerror(CDD_C_SUCCESS, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(out != NULL);
  ASSERT_EQ(0, strcmp(out, "Success"));

  rc = cdd_c_strerror(CDD_C_ERROR_MEMORY, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Memory allocation failed"));

  rc = cdd_c_strerror(CDD_C_ERROR_INVALID_ARGUMENT, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Invalid argument"));

  rc = cdd_c_strerror(CDD_C_ERROR_IO, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "I/O error"));

  rc = cdd_c_strerror(CDD_C_ERROR_SYSTEM, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "System error"));

  rc = cdd_c_strerror(CDD_C_ERROR_NOT_FOUND, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Not found"));

  rc = cdd_c_strerror(CDD_C_ERROR_PARSE, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Parse error"));

  rc = cdd_c_strerror(CDD_C_ERROR_UNKNOWN, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Unknown error"));

  rc = cdd_c_strerror((cdd_c_error_t)999, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, strcmp(out, "Unknown error"));

  /* Test out == NULL */
  rc = cdd_c_strerror(CDD_C_SUCCESS, NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_c_keep_err(CDD_C_SUCCESS, CDD_C_SUCCESS));
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_c_keep_err(CDD_C_SUCCESS, CDD_C_ERROR_IO));
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_c_keep_err(CDD_C_ERROR_MEMORY, CDD_C_SUCCESS));
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_c_keep_err(CDD_C_ERROR_MEMORY, CDD_C_ERROR_IO));

  rc = CDD_C_SUCCESS;
  ASSERT_EQ(CDD_C_SUCCESS, CDD_C_FIRST_ERR(rc, CDD_C_SUCCESS));
  ASSERT_EQ(CDD_C_ERROR_IO, CDD_C_FIRST_ERR(rc, CDD_C_ERROR_IO));
  rc = CDD_C_ERROR_MEMORY;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, CDD_C_FIRST_ERR(rc, CDD_C_SUCCESS));
  ASSERT_EQ(CDD_C_ERROR_MEMORY, CDD_C_FIRST_ERR(rc, CDD_C_ERROR_IO));

#ifdef CDD_BUILD_TESTS
  {
    int custom_ctr = 0;
    int hit_i;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_step_fail_hit_ptr(NULL, 10, 20, CDD_C_ERROR_IO));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_step_fail_hit_ptr(&custom_ctr, 10, 20, CDD_C_ERROR_IO));
    CDD_STEP_FAIL_BEGIN(9);
    for (hit_i = 0; hit_i < 9; hit_i++) {
      rc = cdd_step_fail_hit(111, 0);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
    }
    /* Capped at 6 decrements for untagged `(111, 0)`: 9 - 6 == 3 */
    ASSERT_EQ(3, g_cdd_step_fail);
    for (hit_i = 0; hit_i < 4; hit_i++) {
      g_cdd_step_caller_id = 777;
      rc = cdd_step_fail_hit(111, 0);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
    }
    /* Capped at 2 decrements for caller-tagged `(111, 777)`: 3 - 2 == 1 */
    ASSERT_EQ(1, g_cdd_step_fail);
    ASSERT_EQ(CDD_C_ERROR_UNKNOWN,
              CDD_STEP_CALL(888, cdd_step_fail_hit(111, 0)));
    ASSERT_EQ(0, g_cdd_step_fail);
    CDD_STEP_FAIL_BEGIN(0);
  }
#endif

  PASS();
}

/**
 * @brief Executes the cdd_c_error_suite test suite.
 */
SUITE(cdd_c_error_suite) { RUN_TEST(test_cdd_c_strerror); }

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_C_ERROR_H */
