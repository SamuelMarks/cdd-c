/**
 * @file test_preprocessor_macros.h
 * @brief Unit tests for preprocessor macros parsing.
 */

#ifndef TEST_PREPROCESSOR_MACROS_H
#define TEST_PREPROCESSOR_MACROS_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cdd_test_helpers/cdd_helpers.h"
#include "functions/parse/fs.h"
#include "functions/parse/preprocessor.h"
#include "functions/parse/macro_evaluator.h"
/* clang-format on */

/**
 * @brief Tests basic evaluation of arithmetic and logical macro expressions.
 *
 * @return The result of the test.
 */
TEST test_macro_evaluator_basic(void) {
  struct PreprocessorContext ctx;
  cdd_macro_eval_result_t res;
  int rc = 0;

  rc += 0;
  g_cdd_last_alloc_err = pp_context_init(&ctx);

  /* Test 1: Simple addition */
  rc = cdd_macro_evaluate(&ctx, "1 + 2 * 3", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(7, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Test 2: Bitwise and shifts */
  rc = cdd_macro_evaluate(&ctx, "1.5 << 3", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5 & 3", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "(1 << 3) | 2", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(10, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Test 3: Logical operations */
  rc = cdd_macro_evaluate(&ctx, "1.5 && 0 && (0 || !0.0)", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(0, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "1.5 && 2.5 && (0.0 || !0.0)", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(1, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Test 4: Macro referencing another macro */
  g_cdd_last_alloc_err =
      write_to_file("test_eval_macros.h", "#define A 10\n#define B (A + 5)\n");
  rc = pp_scan_defines(&ctx, "test_eval_macros.h");
  ASSERT_EQ(0, rc);
  rc = cdd_macro_evaluate(&ctx, "B * 2", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(30, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove("test_eval_macros.h");
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_macro_evaluator_all_ops.
 * @return Greatest test result.
 */
TEST test_macro_evaluator_all_ops(void) {
  struct PreprocessorContext ctx;
  cdd_macro_eval_result_t res;
  int rc = 0;

  rc += 0;
  g_cdd_last_alloc_err = pp_context_init(&ctx);

  /* Bitwise NOT, XOR, AND, Modulo, Integer Subtract, Integer Divide, Unary
   * Minus Int */
  rc = cdd_macro_evaluate(&ctx, "~1 ^ 2 % 3 & 4 - (-1) / 2", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Relational, Equality */
  rc = cdd_macro_evaluate(
      &ctx,
      "(1 < 2) && (2 > 1) && (1 <= 1) && (2 >= 2) && (1 == 1) && (1 != 2)",
      &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(1, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Shifts */
  rc = cdd_macro_evaluate(&ctx, "(4 >> 1) << 2", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_INT, res.type);
  ASSERT_EQ(8, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Floats: Lexing floats, exponents, hex, negate float, divide, relational on
   * floats, float multiply */
  rc = cdd_macro_evaluate(&ctx, "0x10 + 0X20 + 1.5e1 - 5.0 / 2.0 * 1.5", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(MACRO_EVAL_TYPE_FLOAT, res.type);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx,
                          "(1.5 < 2.5) && (2.5 > 1.5) && (1.5 <= 1.5) && (1.5 "
                          ">= 1.5) && (1.5 == 1.5) && (1.5 != 2.5)",
                          &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(1, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "-1.5f + .5L + 1.u + 1e+1F + 1El + 1U", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "!1.5", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(0, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "!1", &res);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(0, res.int_val);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* Identifiers */
  rc = cdd_macro_evaluate(&ctx, "IDENTIFIER_WITH_NO_VALUE", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  PASS();
}

/**
 * @brief Unit test test_macro_evaluator_errors.
 * @return Greatest test result.
 */
TEST test_macro_evaluator_errors(void) {
  struct PreprocessorContext ctx;
  cdd_macro_eval_result_t res;
  int rc = 0;

  rc += 0;
  g_cdd_last_alloc_err = pp_context_init(&ctx);

  rc = cdd_macro_evaluate(NULL, "1", &res);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  rc = cdd_macro_evaluate(&ctx, NULL, &res);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  rc = cdd_macro_evaluate(&ctx, "1", NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  rc = cdd_macro_evaluate(&ctx, "-\"hello\"", &res);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  rc = cdd_macro_evaluate(&ctx, "!\"hello\"", &res);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);

  rc = cdd_macro_evaluate(&ctx, "1 / 0", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 % 0", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5 % 2", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "(1 + 2", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 + ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 - ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 * ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 / ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 << ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 < ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 == ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 & ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5 ^ 2", &res);
  ASSERT_NEQ(0, rc);
  rc = cdd_macro_evaluate(&ctx, "2 ^ 1.5", &res);
  ASSERT_NEQ(0, rc);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5 | 2", &res);
  ASSERT_NEQ(0, rc);
  rc = cdd_macro_evaluate(&ctx, "2 | 1.5", &res);
  ASSERT_NEQ(0, rc);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1 && ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5 || 0", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "0 || 1.5", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  rc = cdd_macro_evaluate(&ctx, "1 || ", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "~1.5", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "$", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "\"unterminated", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "1.5e-", &res);
  ASSERT_EQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "\"foo\" + 1", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "\"foo\" * 2", &res);
  ASSERT_NEQ(0, rc);

  rc = cdd_macro_evaluate(&ctx, "2 * \"foo\"", &res);
  ASSERT_NEQ(0, rc);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  PASS();
}

/**
 * @brief Tests parsing of object-like macros.
 *
 * @return The result of the test.
 */
TEST test_pp_define_object_like(void) {
  const char *fname = cdd_test_mut_str("test_defs.h");
  int rc = 0;
  struct PreprocessorContext ctx;

  rc += 0;
  g_cdd_last_alloc_err =
      write_to_file(fname, "#define MAX_SIZE 100\n#define PI 3.14\n");

  g_cdd_last_alloc_err = pp_context_init(&ctx);
  rc = pp_scan_defines(&ctx, fname);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(2, ctx.macro_count);
  ASSERT_STR_EQ("MAX_SIZE", ctx.macros[0].name);
  ASSERT_EQ(0, ctx.macros[0].is_function_like);

  ASSERT_STR_EQ("PI", ctx.macros[1].name);
  ASSERT_EQ(0, ctx.macros[1].is_function_like);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove(fname);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests parsing of function-like macros.
 *
 * @return The result of the test.
 */
TEST test_pp_define_function_like(void) {
  const char *fname = cdd_test_mut_str("test_func_macros.h");
  int rc = 0;
  struct PreprocessorContext ctx;

  rc += 0;
  g_cdd_last_alloc_err =
      write_to_file(fname, "#define MIN(a, b) ((a)<(b)?(a):(b))\n");

  g_cdd_last_alloc_err = pp_context_init(&ctx);
  rc = pp_scan_defines(&ctx, fname);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(1, ctx.macro_count);
  ASSERT_STR_EQ("MIN", ctx.macros[0].name);
  ASSERT(ctx.macros[0].is_function_like);
  ASSERT_EQ(2, ctx.macros[0].arg_count);
  ASSERT_STR_EQ("a", ctx.macros[0].args[0]);
  ASSERT_STR_EQ("b", ctx.macros[0].args[1]);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove(fname);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests parsing of standard variadic macros.
 *
 * @return The result of the test.
 */
TEST test_pp_define_variadic_standard(void) {
  const char *fname = cdd_test_mut_str("test_variadic.h");
  int rc = 0;
  struct PreprocessorContext ctx;

  /* Standard C99: trailing ellipsis */
  rc += 0;
  g_cdd_last_alloc_err = write_to_file(
      fname, "#define LOG(level, ...) printf(level, __VA_ARGS__)\n");

  g_cdd_last_alloc_err = pp_context_init(&ctx);
  rc = pp_scan_defines(&ctx, fname);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(1, ctx.macro_count);
  ASSERT_STR_EQ("LOG", ctx.macros[0].name);
  ASSERT(ctx.macros[0].is_function_like);
  ASSERT(ctx.macros[0].is_variadic);

  /* Should recognise 'level' as explicit arg, '...' implies variadic */
  ASSERT_EQ(1, ctx.macros[0].arg_count);
  ASSERT_STR_EQ("level", ctx.macros[0].args[0]);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove(fname);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests parsing of empty variadic macros.
 *
 * @return The result of the test.
 */
TEST test_pp_define_variadic_empty(void) {
  const char *fname = cdd_test_mut_str("test_var_empty.h");
  int rc = 0;
  struct PreprocessorContext ctx;

  /* #define TRACE(...) */
  rc += 0;
  g_cdd_last_alloc_err =
      write_to_file(fname, "#define TRACE(...) trace_impl(__VA_ARGS__)\n");

  g_cdd_last_alloc_err = pp_context_init(&ctx);
  rc = pp_scan_defines(&ctx, fname);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(1, ctx.macro_count);
  ASSERT_STR_EQ("TRACE", ctx.macros[0].name);
  ASSERT(ctx.macros[0].is_variadic);
  ASSERT_EQ(0, ctx.macros[0].arg_count);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove(fname);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests parsing of GCC-style named variadic macros.
 *
 * @return The result of the test.
 */
TEST test_pp_define_variadic_gcc(void) {
  const char *fname = cdd_test_mut_str("test_var_gcc.h");
  int rc = 0;
  struct PreprocessorContext ctx;

  /* GCC named variadic: #define LOG(args...) */
  /* Our parser detects this if it finds ID then ... */
  rc += 0;
  g_cdd_last_alloc_err =
      write_to_file(fname, "#define LOG(args...) printf(args)\n");

  g_cdd_last_alloc_err = pp_context_init(&ctx);
  rc = pp_scan_defines(&ctx, fname);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(1, ctx.macro_count);
  ASSERT_STR_EQ("LOG", ctx.macros[0].name);
  ASSERT(ctx.macros[0].is_variadic);
  ASSERT_EQ(1, ctx.macros[0].arg_count);
  ASSERT_STR_EQ("args", ctx.macros[0].args[0]);

  g_cdd_last_alloc_err = pp_context_free(&ctx);
  remove(fname);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Preprocessor macros test suite.
 * @return Test or helper result.
 */

TEST test_macro_evaluator_uncovered(void) {
  struct PreprocessorContext ctx;
  cdd_macro_eval_result_t res;
  int rc = 0;
  struct MacroDef def;

  g_cdd_last_alloc_err = pp_context_init(&ctx);

  /* float + int */
  rc = cdd_macro_evaluate(&ctx, "1.5 + 2", &res);
  ASSERT_EQ(0, rc);

  /* logical OR & AND branches with 0 and 0.0 */
  rc = cdd_macro_evaluate(&ctx, "1 || 0", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "0 || 1", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "0 || 0", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "0 || 0.0", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "0.0 || 0", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "0.0 && 1", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, res.int_val);

  rc = cdd_macro_evaluate(&ctx, "1.0 && 0.0", &res);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, res.int_val);

  /* escaped string */
  rc = cdd_macro_evaluate(&ctx, "\"foo\\\"bar\"", &res);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);

  /* unary plus */
  rc = cdd_macro_evaluate(&ctx, "+5", &res);
  ASSERT_EQ(0, rc);

  /* equal error */
  rc = cdd_macro_evaluate(&ctx, "1 = 2", &res);
  ASSERT_NEQ(0, rc);

  /* recursive error */
  def.name = cdd_test_mut_str("BAD");
  def.value = cdd_test_mut_str("1 = 2");
  def.is_function_like = 0;
  def.arg_count = 0;
  def.args = NULL;

  ctx.macros = &def;
  ctx.macro_count = 1;

  rc = cdd_macro_evaluate(&ctx, "BAD", &res);
  ASSERT_NEQ(0, rc);

  ctx.macros = NULL;
  ctx.macro_count = 0;

  /* OOM handlers in lexer */
  {
    int fail_idx;
    for (fail_idx = 1; fail_idx < 15; fail_idx++) {
      g_cdd_alloc_fail = fail_idx;
      rc = cdd_macro_evaluate(&ctx, "123U + _foo + \"abc\"", &res);
      ASSERT(rc != 0);
      g_cdd_alloc_fail = 0;
    }

    g_cdd_alloc_fail = 1;
    rc = cdd_macro_evaluate(&ctx, "\"str\"", &res);
    ASSERT(rc != 0);
    g_cdd_alloc_fail = 0;

    g_cdd_alloc_fail = 2;
    rc = cdd_macro_evaluate(&ctx, "\"str\"", &res);
    ASSERT(rc != 0);
    g_cdd_alloc_fail = 0;

    rc = cdd_macro_evaluate(&ctx, "\"success_str\"", &res);
    g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);
    g_cdd_last_alloc_err = cdd_macro_eval_result_free(NULL);

    rc = cdd_macro_evaluate(&ctx, "   ", &res);
    ASSERT_NEQ(0, rc);

    rc = cdd_macro_evaluate(&ctx, "1 & 1.5", &res);
    ASSERT_NEQ(0, rc);

    rc = cdd_macro_evaluate(&ctx, "1 << 1.5", &res);
    ASSERT_NEQ(0, rc);

    g_cdd_alloc_fail = 1;
    rc = cdd_macro_evaluate(&ctx, "ABC", &res);
    g_cdd_alloc_fail = 0;

#ifdef CDD_BUILD_TESTS
    {
      int step;
      def.name = cdd_test_mut_str("MREF");
      def.value = cdd_test_mut_str("4");
      def.is_function_like = 0;
      def.arg_count = 0;
      def.args = NULL;
      ctx.macros = &def;
      ctx.macro_count = 1;

      for (step = 1; step <= 300; ++step) {
        g_cdd_step_fail = step;
        rc = cdd_macro_evaluate(
            &ctx,
            "(((+1 - -2 + ~3 + !0 + (5 * 2 / 1 % 3)) << 1 >> 1) < 99 == 1) "
            "& 3 ^ 2 | 1 && MREF || UNDEF",
            &res);
        if (rc == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;
      }

      for (step = 1; step <= 120; ++step) {
        g_cdd_step_fail = step;
        rc = cdd_macro_evaluate(
            &ctx, "(1.5 * 2.0 / 1.0 + 1.0 - 0.5) < 9.0 == 1", &res);
        if (rc == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;
      }

      for (step = 1; step <= 30; ++step) {
        g_cdd_step_fail = step;
        rc = cdd_macro_evaluate(&ctx, "\"hello\"", &res);
        if (rc == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_macro_eval_result_free(&res);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;
      }

      ctx.macros = NULL;
      ctx.macro_count = 0;
    }
#endif

    g_cdd_last_alloc_err = pp_context_free(&ctx);
    PASS();
  }
}

/**
 * @brief Executes the preprocessor_macros_suite test suite.
 */
SUITE(preprocessor_macros_suite) {

  RUN_TEST(test_macro_evaluator_basic);
  RUN_TEST(test_macro_evaluator_all_ops);
  RUN_TEST(test_macro_evaluator_errors);
  RUN_TEST(test_macro_evaluator_uncovered);
  RUN_TEST(test_pp_define_object_like);
  RUN_TEST(test_pp_define_function_like);
  RUN_TEST(test_pp_define_variadic_standard);
  RUN_TEST(test_pp_define_variadic_empty);
  RUN_TEST(test_pp_define_variadic_gcc);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_PREPROCESSOR_MACROS_H */
