#ifndef TEST_UNIONS_H
#define TEST_UNIONS_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */
/* extern C_CDD_EXPORT int g_fail_io_after; (moved to global) */
/* extern C_CDD_EXPORT int g_io_calls; (moved to global) */
/**
 * @file test_unions.h
 * @brief Unit tests for Tagged Union code generation.
 * Verifies that the generator produces code that correctly handles
 * polymorphism (oneOf) via a discriminator tag.
 */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_test_helpers_export.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <greatest.h>

#include "cdd_test_helpers/cdd_helpers.h"
#include "functions/emit/codegen.h"
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/* Moved extern declarations for C89 compliance */
/** @brief Test definition g_io_calls. */
extern C_CDD_EXPORT int g_io_calls;
/** @brief Test definition g_fail_io_after. */
extern C_CDD_EXPORT int g_fail_io_after;

/* Add definitions that need to be in the test runner's main file. */

/**
 * @brief Unit test test_write_union_to_json.
 * @return Greatest test result.
 */
TEST test_write_union_to_json(void) {
  struct StructFields sf;
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  char *content = NULL;
  long sz;

  ASSERT(tmp);
  struct_fields_init(&sf);
  struct_fields_add(&sf, "id", "integer", NULL, NULL, NULL);
  struct_fields_add(&sf, "name", "string", NULL, NULL, NULL);

  /* Generate */
  ASSERT_EQ(0, write_union_to_json_func(tmp, "MyUnion", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)malloc(sz + 1);
  if (!content)
    FAILm("OOM");
  ASSERT_EQ((size_t)sz, fread(content, 1, (size_t)sz, tmp));
  content[sz] = 0;

  /* Check for switch on tag */
  ASSERT(strstr(content, "switch (obj->tag)"));
  /* Check case for id */
  ASSERT(strstr(content, "case MyUnion_id:"));
  ASSERT(strstr(content, "obj->data.id"));
  /* Check case for name */
  ASSERT(strstr(content, "case MyUnion_name:"));
  ASSERT(strstr(content, "obj->data.name"));

  free(content);
  struct_fields_free(&sf);
  if (tmp)
    fclose(tmp);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_write_union_from_json_object.
 * @return Greatest test result.
 */
TEST test_write_union_from_json_object(void) {
  struct StructFields sf;
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  char *content = NULL;
  long sz;

  ASSERT(tmp);
  struct_fields_init(&sf);
  struct_fields_add(&sf, "pet", "object", "Pet", NULL, NULL);

  /* Generate */
  ASSERT_EQ(0, write_union_from_jsonObject_func(tmp, "ObjU", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)malloc(sz + 1);
  if (!content)
    FAILm("OOM");
  ASSERT_EQ((size_t)sz, fread(content, 1, (size_t)sz, tmp));
  content[sz] = 0;

  /* Check malloc */
  ASSERT(strstr(content, "malloc(sizeof(struct ObjU))"));
  ASSERT(strstr(content, "match_count"));
  ASSERT(strstr(content, "json_object_get_count"));
  ASSERT(strstr(content, "ret->tag = ObjU_pet;"));
  ASSERT(strstr(content, "Pet_from_jsonObject"));

  free(content);
  struct_fields_free(&sf);
  if (tmp)
    fclose(tmp);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_write_union_from_json.
 * @return Greatest test result.
 */
TEST test_write_union_from_json(void) {
  struct StructFields sf;
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  char *content = NULL;
  long sz;

  ASSERT(tmp);
  struct_fields_init(&sf);
  struct_fields_add(&sf, "s", "string", NULL, NULL, NULL);
  struct_fields_add(&sf, "i", "integer", NULL, NULL, NULL);

  ASSERT_EQ(0, write_union_from_json_func(tmp, "MixU", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)malloc(sz + 1);
  if (!content)
    FAILm("OOM");
  ASSERT_EQ((size_t)sz, fread(content, 1, (size_t)sz, tmp));
  content[sz] = 0;

  ASSERT(strstr(content, "json_parse_string"));
  ASSERT(strstr(content, "case JSONString"));
  ASSERT(strstr(content, "ret->tag = MixU_s;"));
  ASSERT(strstr(content, "case JSONNumber"));
  ASSERT(strstr(content, "ret->tag = MixU_i;"));

  free(content);
  struct_fields_free(&sf);
  if (tmp)
    fclose(tmp);
  g_fail_io_after = -1;
  PASS();
}
/**
 * @brief Unit test test_write_union_cleanup.
 * @return Greatest test result.
 */
TEST test_write_union_cleanup(void) {
  struct StructFields sf;
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  char *content = NULL;
  long sz;

  ASSERT(tmp);
  struct_fields_init(&sf);
  struct_fields_add(&sf, "str", "string", NULL, NULL, NULL);
  struct_fields_add(&sf, "num", "integer", NULL, NULL, NULL);

  ASSERT_EQ(0, write_union_cleanup_func(tmp, "U", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)malloc(sz + 1);
  if (!content)
    FAILm("OOM");
  ASSERT_EQ((size_t)sz, fread(content, 1, (size_t)sz, tmp));
  content[sz] = 0;

  /* Check switch */
  ASSERT(strstr(content, "switch (obj->tag)"));
  /* Integer should do nothing (just break) */
  ASSERT(strstr(content, "case U_num:\n      break;"));
  /* String should free */
  ASSERT(strstr(content, "case U_str:\n      free((void*)obj->data.str);"));

  free(content);
  struct_fields_free(&sf);
  if (tmp)
    fclose(tmp);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Executes the unions_suite test suite.
 */
SUITE(unions_suite) {
  RUN_TEST(test_write_union_to_json);
  RUN_TEST(test_write_union_from_json_object);
  RUN_TEST(test_write_union_from_json);
  RUN_TEST(test_write_union_cleanup);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */
#endif /* TEST_UNIONS_H */
