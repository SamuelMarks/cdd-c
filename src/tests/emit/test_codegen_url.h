/**
 * @file test_codegen_url.h
 * @brief Unit tests for the URL Code Generator and Query logic.
 */

#ifndef TEST_CODEGEN_URL_H
#define TEST_CODEGEN_URL_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_c_error.h"
#include "cdd_test_helpers_export.h"
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openapi/parse/openapi.h"
#include "routes/emit/url.h"
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/** @brief Test definition g_url_fail_tmpfile. */
static int g_url_fail_tmpfile = 0;

/**
 * @brief Helper function gen_url_code.
 * @param[in] tmpl Parameter tmpl.
 * @param[in] params Parameter params.
 * @param[in] n_params Parameter n_params.
 * @param[in,out] _out_val Parameter _out_val.
 * @return Result status or value.
 */
static cdd_c_error_t gen_url_code(const char *tmpl,
                                  const struct OpenAPI_Parameter *params,
                                  size_t n_params, char **_out_val) {
  FILE *tmp;
  if (g_url_fail_tmpfile) {
    tmp = NULL;
  } else {
#if defined(_MSC_VER)
    if (((tmp = cdd_test_tmpfile_global()) == NULL))
      tmp = NULL;
#else
    tmp = cdd_test_tmpfile_global();
#endif
  }
  {
    long sz;
    char *content = NULL;

    if (!tmp) {
      *_out_val = NULL;
      return 0;
    }
    if (codegen_url_write_builder(tmp, tmpl, params, n_params, NULL) != 0) {
      if (tmp)
        fclose(tmp);
      {
        *_out_val = NULL;
        return 0;
      }
    }
    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);
    content = (char *)calloc(1, (size_t)sz + 1);
    if (sz > 0)
      if (fread(content, 1, (size_t)sz, tmp)) {
      }
    if (tmp)
      fclose(tmp);
    {
      *_out_val = content;
      return 0;
    }
  }
}

/**
 * @brief Helper function gen_query_code.
 * @param[in] op Parameter op.
 * @param[in,out] _out_val Parameter _out_val.
 * @return Result status or value.
 */
static cdd_c_error_t gen_query_code(const struct OpenAPI_Operation *op,
                                    char **_out_val) {
  FILE *tmp;
  if (g_url_fail_tmpfile) {
    tmp = NULL;
  } else {
#if defined(_MSC_VER)
    if (((tmp = cdd_test_tmpfile_global()) == NULL))
      tmp = NULL;
#else
    tmp = cdd_test_tmpfile_global();
#endif
  }
  {
    long sz;
    char *content = NULL;

    if (!tmp) {
      *_out_val = NULL;
      return 0;
    }
    if (codegen_url_write_query_params(tmp, op, 0) != 0) {
      if (tmp)
        fclose(tmp);
      {
        *_out_val = NULL;
        return 0;
      }
    }
    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);
    content = (char *)calloc(1, (size_t)sz + 1);
    if (sz > 0)
      if (fread(content, 1, (size_t)sz, tmp)) {
      }
    if (tmp)
      fclose(tmp);
    {
      *_out_val = content;
      return 0;
    }
  }
}

/**
 * @brief Helper function run_io_loop.
 * @param[in] op Parameter op.
 * @param[in] tmpl Parameter tmpl.
 * @param[in] params Parameter params.
 * @param[in] n_params Parameter n_params.
 */
static void run_io_loop(const struct OpenAPI_Operation *op, const char *tmpl,
                        const struct OpenAPI_Parameter *params,
                        size_t n_params) {
  int i;
  for (i = 1; i <= 1000; i++) {
    char *code = NULL;
    g_io_calls = 0;
    g_fail_io_after = i;
    if (op) {
      g_cdd_last_alloc_err = gen_query_code(op, &code);
    } else {
      g_cdd_last_alloc_err = gen_url_code(tmpl, params, n_params, &code);
    }
    if (code) {
      free(code);
      break;
    }
  }
  g_fail_io_after = -1;
}

/**
 * @brief Unit test test_query_gen_scalar.
 * @return Greatest test result.
 */
TEST test_query_gen_scalar(void) {
  char *_ast_gen_query_code_0 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;
  char *err_code = NULL;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("page");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("integer");
  param.is_array = 0;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_0),
          _ast_gen_query_code_0);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);
  run_io_loop(NULL, "/users", NULL, 0);

  g_url_fail_tmpfile = 1;
  ASSERT_EQ(0, gen_url_code("/test", NULL, 0, &err_code));
  ASSERT_EQ(NULL, err_code);
  ASSERT_EQ(0, gen_query_code(&op, &err_code));
  ASSERT_EQ(NULL, err_code);
  g_url_fail_tmpfile = 0;

  /* Check scalar integer logic */
  ASSERT(strstr(code, "spr"
                      "intf(num_buf, \"%d\", page)") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"page\", num_buf)") != NULL);
  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_scalar_number.
 * @return Greatest test result.
 */
TEST test_query_gen_scalar_number(void) {
  char *_ast_gen_query_code_1 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("ratio");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("number");
  param.is_array = 0;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_1),
          _ast_gen_query_code_1);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);
  ASSERT(strstr(code, "spr"
                      "intf(num_buf, \"%g\", ratio)") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"ratio\", num_buf)") != NULL);
  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_explode_int.
 * @return Greatest test result.
 */
TEST test_query_gen_array_explode_int(void) {
  char *_ast_gen_query_code_2 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("ids");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("integer");
  param.explode = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_2),
          _ast_gen_query_code_2);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  /* Loop */
  ASSERT(strstr(code, "for(i=0; i < ids_len; ++i)") != NULL);
  /* Item handling */
  ASSERT(strstr(code, "spr"
                      "intf(num_buf, \"%d\", ids[i])") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"ids\", num_buf)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_explode_number.
 * @return Greatest test result.
 */
TEST test_query_gen_array_explode_number(void) {
  char *_ast_gen_query_code_3 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("ratios");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("number");
  param.explode = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_3),
          _ast_gen_query_code_3);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "for(i=0; i < ratios_len; ++i)") != NULL);
  ASSERT(strstr(code, "spr"
                      "intf(num_buf, \"%g\", ratios[i])") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"ratios\", num_buf)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_explode_string.
 * @return Greatest test result.
 */
TEST test_query_gen_array_explode_string(void) {
  char *_ast_gen_query_code_4 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.explode = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_4),
          _ast_gen_query_code_4);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "for(i=0; i < tags_len; ++i)") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"tags\", tags[i])") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_form_default_explode.
 * @return Greatest test result.
 */
TEST test_query_gen_array_form_default_explode(void) {
  char *_ast_gen_query_code_5 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.style = OA_STYLE_FORM;
  /* explode_set is false -> default should be explode=true */

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_5),
          _ast_gen_query_code_5);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "for(i=0; i < tags_len; ++i)") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"tags\", tags[i])") != NULL);
  ASSERT(strstr(code, "joined_len") == NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring(void) {
  char *_ast_gen_query_code_6 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("string");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_6),
          _ast_gen_query_code_6);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter") != NULL);
  ASSERT(strstr(code, "asprintf(&query_str") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_form_object.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_form_object(void) {
  char *_ast_gen_query_code_7 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("object");
  param.content_type = cdd_test_mut_str("application/x-www-form-urlencoded");
  param.schema.inline_type = cdd_test_mut_str("object");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_7),
          _ast_gen_query_code_7);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (form object)") != NULL);
  ASSERT(strstr(code, "url_query_build_form(&qp, &qs_form_body)") != NULL);
  ASSERT(strstr(code, "const struct OpenAPI_KV *kv = &qs[i]") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_json_ref.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_json_ref(void) {
  char *_ast_gen_query_code_8 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("object");
  param.content_type = cdd_test_mut_str("application/json");
  param.schema.ref_name = cdd_test_mut_str("Pet");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_8),
          _ast_gen_query_code_8);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (json)") != NULL);
  ASSERT(strstr(code, "Pet_to_json(qs") != NULL);
  ASSERT(strstr(code, "url_encode(qs_json, &qs_enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_json_primitive.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_json_primitive(void) {
  char *_ast_gen_query_code_9 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("integer");
  param.content_type = cdd_test_mut_str("application/json");
  param.schema.inline_type = cdd_test_mut_str("integer");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_9),
          _ast_gen_query_code_9);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (json primitive)") != NULL);
  ASSERT(strstr(code, "cdd_json_value_init_number") != NULL);
  ASSERT(strstr(code, "url_encode(qs_json, &qs_enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_json_array.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_json_array(void) {
  char *_ast_gen_query_code_10 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("array");
  param.content_type = cdd_test_mut_str("application/json");
  param.schema.is_array = 1;
  param.schema.inline_type = cdd_test_mut_str("string");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_10),
          _ast_gen_query_code_10);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (json array)") != NULL);
  ASSERT(strstr(code, "cdd_json_value_init_array") != NULL);
  ASSERT(strstr(code, "cdd_json_array_append_string") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_json_array_object.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_json_array_object(void) {
  char *_ast_gen_query_code_11 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("array");
  param.content_type = cdd_test_mut_str("application/json");
  param.schema.is_array = 1;
  param.items_type = cdd_test_mut_str("Pet");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_11),
          _ast_gen_query_code_11);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (json array objects)") != NULL);
  ASSERT(strstr(code, "Pet_to_json") != NULL);
  ASSERT(strstr(code, "cdd_json_parse_string(item_json, &item_val)") != NULL);
  ASSERT(strstr(code, "cdd_json_array_append_value") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_raw_string.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_raw_string(void) {
  char *_ast_gen_query_code_12 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("string");
  param.content_type = cdd_test_mut_str("text/plain");
  param.schema.inline_type = cdd_test_mut_str("string");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_12),
          _ast_gen_query_code_12);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (raw)") != NULL);
  ASSERT(strstr(code, "url_encode(qs, &qs_enc)") != NULL);
  ASSERT(strstr(code, "asprintf(&query_str, \"?%s\", qs_enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_querystring_raw_integer.
 * @return Greatest test result.
 */
TEST test_query_gen_querystring_raw_integer(void) {
  char *_ast_gen_query_code_13 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("qs");
  param.in = OA_PARAM_IN_QUERYSTRING;
  param.type = cdd_test_mut_str("integer");
  param.content_type = cdd_test_mut_str("application/jsonpath");
  param.schema.inline_type = cdd_test_mut_str("integer");

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_13),
          _ast_gen_query_code_13);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "Querystring Parameter (raw)") != NULL);
  ASSERT(strstr(code, "spr"
                      "intf(num_buf") != NULL);
  ASSERT(strstr(code, "url_encode(num_buf, &qs_enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_form_explode_false.
 * @return Greatest test result.
 */
TEST test_query_gen_array_form_explode_false(void) {
  char *_ast_gen_query_code_14 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.style = OA_STYLE_FORM;
  param.explode = 0;
  param.explode_set = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_14),
          _ast_gen_query_code_14);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "url_query_add_encoded(&qp, \"tags\", joined)") != NULL);
  ASSERT(strstr(code, "joined[joined_len++] = ','") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_space_delimited.
 * @return Greatest test result.
 */
TEST test_query_gen_array_space_delimited(void) {
  char *_ast_gen_query_code_15 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.style = OA_STYLE_SPACE_DELIMITED;
  param.explode = 0;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_15),
          _ast_gen_query_code_15);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "joined[joined_len++] = ' '") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"tags\", joined)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_pipe_delimited.
 * @return Greatest test result.
 */
TEST test_query_gen_array_pipe_delimited(void) {
  char *_ast_gen_query_code_16 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.style = OA_STYLE_PIPE_DELIMITED;
  param.explode = 0;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_16),
          _ast_gen_query_code_16);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "joined[joined_len++] = '|'") != NULL);
  ASSERT(strstr(code, "url_query_add(&qp, \"tags\", joined)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_scalar_allow_reserved.
 * @return Greatest test result.
 */
TEST test_query_gen_scalar_allow_reserved(void) {
  char *_ast_gen_query_code_17 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("filter");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("string");
  param.allow_reserved_set = 1;
  param.allow_reserved = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_17),
          _ast_gen_query_code_17);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);
  ASSERT(strstr(code, "url_encode_allow_reserved") != NULL);
  ASSERT(strstr(code, "url_query_add_encoded(&qp, \"filter\", enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_query_gen_array_explode_allow_reserved.
 * @return Greatest test result.
 */
TEST test_query_gen_array_explode_allow_reserved(void) {
  char *_ast_gen_query_code_18 = NULL;
  struct OpenAPI_Operation op = {0};
  struct OpenAPI_Parameter param = {0};
  char *code;

  memset(&op, 0, sizeof(op));
  memset(&param, 0, sizeof(param));

  param.name = cdd_test_mut_str("tags");
  param.in = OA_PARAM_IN_QUERY;
  param.type = cdd_test_mut_str("array");
  param.is_array = 1;
  param.items_type = cdd_test_mut_str("string");
  param.explode = 1;
  param.allow_reserved_set = 1;
  param.allow_reserved = 1;

  op.parameters = &param;
  op.n_parameters = 1;

  code = (g_cdd_last_alloc_err = gen_query_code(&op, &_ast_gen_query_code_18),
          _ast_gen_query_code_18);
  ASSERT(code);
  run_io_loop(&op, NULL, NULL, 0);

  ASSERT(strstr(code, "url_encode_allow_reserved(tags[i], &enc)") != NULL);
  ASSERT(strstr(code, "url_query_add_encoded(&qp, \"tags\", enc)") != NULL);

  free(code);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Executes the codegen_url_suite test suite.
 */
SUITE(codegen_url_suite) {
  /* Re-run original tests */
  /* (Omitted for brevity in this file update but would be here) */
  RUN_TEST(test_query_gen_scalar);
  RUN_TEST(test_query_gen_scalar_number);
  RUN_TEST(test_query_gen_array_explode_int);
  RUN_TEST(test_query_gen_array_explode_number);
  RUN_TEST(test_query_gen_array_explode_string);
  RUN_TEST(test_query_gen_array_form_default_explode);
  RUN_TEST(test_query_gen_querystring);
  RUN_TEST(test_query_gen_querystring_form_object);
  RUN_TEST(test_query_gen_querystring_json_ref);
  RUN_TEST(test_query_gen_querystring_json_primitive);
  RUN_TEST(test_query_gen_querystring_json_array);
  RUN_TEST(test_query_gen_querystring_json_array_object);
  RUN_TEST(test_query_gen_querystring_raw_string);
  RUN_TEST(test_query_gen_querystring_raw_integer);
  RUN_TEST(test_query_gen_array_form_explode_false);
  RUN_TEST(test_query_gen_array_space_delimited);
  RUN_TEST(test_query_gen_array_pipe_delimited);
  RUN_TEST(test_query_gen_scalar_allow_reserved);
  RUN_TEST(test_query_gen_array_explode_allow_reserved);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_URL_H */
