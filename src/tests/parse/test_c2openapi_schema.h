/**
 * @file test_c2openapi_schema.h
 * @brief Unit tests for C to OpenAPI schema mapping.
 */

#ifndef TEST_C2OPENAPI_SCHEMA_H
#define TEST_C2OPENAPI_SCHEMA_H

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
#include "classes/emit/schema.h"
#include "classes/parse/inspector.h"
#include "routes/parse/cli.h"
#include "functions/parse/fs.h"
#include "openapi/parse/openapi.h"
/* clang-format on */

/**
 * @brief Unit test test_register_single_struct.
 * @return Greatest test result.
 */
TEST test_register_single_struct(void) {
  struct OpenAPI_Spec spec;
  struct TypeDefList types;
  char *header_file = cdd_test_mut_str("test_reg_single.h");
  int rc = 0;

  /* Setup */
  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  g_cdd_last_alloc_err =
      write_to_file(header_file, "struct User { int id; char *name; };");

  /* Inspect */
  rc = c_inspector_scan_file_types(header_file, &types);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(1, types.size);

  /* Register */
  rc = c2openapi_register_types(&spec, &types);
  ASSERT_EQ(0, rc);

  /* Verify in Spec */
  ASSERT_EQ(1, spec.n_defined_schemas);
  ASSERT_STR_EQ("User", spec.defined_schema_names[0]);
  {
    const struct StructFields *sf = &spec.defined_schemas[0];
    ASSERT_EQ(2, sf->size);
    ASSERT_STR_EQ("id", sf->fields[0].name);
    ASSERT_STR_EQ("name", sf->fields[1].name);
  }

  /* Cleanup */
  g_cdd_last_alloc_err = openapi_spec_free(&spec);
  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(header_file);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_register_deduplication.
 * @return Greatest test result.
 */
TEST test_register_deduplication(void) {
  struct OpenAPI_Spec spec;
  struct TypeDefList types;
  char *header_file = cdd_test_mut_str("test_reg_dedup.h");

  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  /* Define struct twice (simulator for parsing multiple files) */
  /* c_inspector will list it once per scan, but we simulate calling register
   * twice */
  g_cdd_last_alloc_err = write_to_file(header_file, "struct Point { int x; };");
  g_cdd_last_alloc_err = c_inspector_scan_file_types(header_file, &types);

  /* Call 1 */
  ASSERT_EQ(0, c2openapi_register_types(&spec, &types));
  ASSERT_EQ(1, spec.n_defined_schemas);

  /* Call 2 (Same input) */
  ASSERT_EQ(0, c2openapi_register_types(&spec, &types));
  ASSERT_EQ(1, spec.n_defined_schemas); /* Should remain 1 */

  g_cdd_last_alloc_err = openapi_spec_free(&spec);
  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(header_file);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_register_multiple_structs.
 * @return Greatest test result.
 */
TEST test_register_multiple_structs(void) {
  struct StructFields *_ast_openapi_spec_find_schema_0;
  struct StructFields *_ast_openapi_spec_find_schema_1;
  struct OpenAPI_Spec spec;
  struct TypeDefList types;
  char *header_file = cdd_test_mut_str("test_reg_multi.h");

  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  g_cdd_last_alloc_err = write_to_file(
      header_file, "struct A { int a; };\nstruct B { struct A *nested; };");

  g_cdd_last_alloc_err = c_inspector_scan_file_types(header_file, &types);
  ASSERT_EQ(2, types.size);

  g_cdd_last_alloc_err = c2openapi_register_types(&spec, &types);
  ASSERT_EQ(2, spec.n_defined_schemas);

  /* Order depends on file scan order, usually linear */
  /* Verify existence, not strict index */
  {
    const struct StructFields *sfA =
        (g_cdd_last_alloc_err = openapi_spec_find_schema(
             &spec, "A", &_ast_openapi_spec_find_schema_0),
         _ast_openapi_spec_find_schema_0);
    const struct StructFields *sfB =
        (g_cdd_last_alloc_err = openapi_spec_find_schema(
             &spec, "B", &_ast_openapi_spec_find_schema_1),
         _ast_openapi_spec_find_schema_1);
    ASSERT(sfA != NULL);
    ASSERT(sfB != NULL);

    ASSERT_STR_EQ("a", sfA->fields[0].name);
    ASSERT_STR_EQ("nested", sfB->fields[0].name);
    ASSERT_STR_EQ("A", sfB->fields[0].ref);
  }

  g_cdd_last_alloc_err = openapi_spec_free(&spec);
  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(header_file);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_register_null_safety.
 * @return Greatest test result.
 */
TEST test_register_null_safety(void) {
  struct OpenAPI_Spec spec;
  struct TypeDefList types;

  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c2openapi_register_types(NULL, &types));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c2openapi_register_types(&spec, NULL));

  g_cdd_last_alloc_err = openapi_spec_free(&spec);
  g_cdd_last_alloc_err = type_def_list_free(&types);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_register_enum_schema.
 * @return Greatest test result.
 */
TEST test_register_enum_schema(void) {
  struct StructFields *_ast_openapi_spec_find_schema_2;
  struct OpenAPI_Spec spec;
  struct TypeDefList types;
  char *header_file = cdd_test_mut_str("test_reg_enum.h");
  int rc = 0;

  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  g_cdd_last_alloc_err =
      write_to_file(header_file, "enum Color { RED, GREEN, BLUE };");

  rc = c_inspector_scan_file_types(header_file, &types);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(1, types.size);

  rc = c2openapi_register_types(&spec, &types);
  ASSERT_EQ(0, rc);

  {
    const struct StructFields *sf =
        (g_cdd_last_alloc_err = openapi_spec_find_schema(
             &spec, "Color", &_ast_openapi_spec_find_schema_2),
         _ast_openapi_spec_find_schema_2);
    ASSERT(sf != NULL);
    ASSERT_EQ(1, sf->is_enum);
    ASSERT_EQ(3, sf->enum_members.size);
    ASSERT_STR_EQ("RED", sf->enum_members.members[0]);
    ASSERT_STR_EQ("GREEN", sf->enum_members.members[1]);
    ASSERT_STR_EQ("BLUE", sf->enum_members.members[2]);
  }

  g_cdd_last_alloc_err = openapi_spec_free(&spec);
  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(header_file);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_register_type_union_copy.
 * @return Greatest test result.
 */
TEST test_register_type_union_copy(void) {
  struct OpenAPI_Spec spec;
  struct TypeDefList types;
  int rc = 0;
  char *types_arr[2];

  types_arr[0] = cdd_test_mut_str("string");
  types_arr[1] = cdd_test_mut_str("integer");
  ASSERT_EQ(CDD_C_SUCCESS, openapi_spec_init(&spec));
  g_cdd_last_alloc_err = type_def_list_init(&types);

  /* Instead of scanning a file, we manually construct a TypeDefList */
  types.items = calloc(1, sizeof(struct TypeDefinition));
  types.size = 1;
  types.capacity = 1;
  types.items[0].name = cdd_test_mut_str("TestUnion");
  types.items[0].kind = KIND_STRUCT;
  types.items[0].details.struct_fields = calloc(1, sizeof(struct StructFields));

  {
    struct StructFields *sf = types.items[0].details.struct_fields;
    g_cdd_last_alloc_err = struct_fields_init(sf);
    g_cdd_last_alloc_err =
        struct_fields_add(sf, "prop1", "union", NULL, NULL, NULL);

    sf->fields[0].type_union = types_arr;
    sf->fields[0].n_type_union = 2;
    sf->fields[0].items_type_union = types_arr;
    sf->fields[0].n_items_type_union = 2;

    rc = c2openapi_register_types(&spec, &types);
    ASSERT_EQ(0, rc);

    ASSERT_EQ(1, spec.n_defined_schemas);
    ASSERT_STR_EQ("TestUnion", spec.defined_schema_names[0]);
    ASSERT_EQ(2, spec.defined_schemas[0].fields[0].n_type_union);
    ASSERT_STR_EQ("string", spec.defined_schemas[0].fields[0].type_union[0]);

    g_cdd_last_alloc_err = openapi_spec_free(&spec);

    sf->fields[0].type_union = NULL;
    sf->fields[0].items_type_union = NULL;
    /* struct_fields_free(sf) is handled by type_def_list_free! */
    types.items[0].name = NULL; /* prevent free */
    g_cdd_last_alloc_err = type_def_list_free(&types);
    g_fail_io_after = -1;

    PASS();
  }
}

/**
 * @brief Unit test test_openapi_spec_init_null.
 * @return Greatest test result.
 */
TEST test_openapi_spec_init_null(void) {
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, openapi_spec_init(NULL));
  PASS();
}

/**
 * @brief Unit test test_openapi_spec_init_null2.
 * @return Greatest test result.
 */
TEST test_openapi_spec_init_null2(void) {
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, openapi_spec_init(NULL));
  PASS();
}

/**
 * @brief Unit test test_register_ids_anchors.
 * @return Greatest test result.
 */
TEST test_register_ids_anchors(void) {
  struct OpenAPI_Spec spec = {0};
  struct TypeDefList types = {0};
  struct TypeDefinition def_struct = {0};
  struct TypeDefinition def_enum = {0};
  struct StructFields *sf =
      (struct StructFields *)C_CDD_CALLOC(1, sizeof(struct StructFields));
  struct EnumMembers *em =
      (struct EnumMembers *)C_CDD_CALLOC(1, sizeof(struct EnumMembers));

  spec.n_defined_schemas = 0;
  spec.defined_schema_ids = (char **)C_CDD_CALLOC(1, sizeof(char *));
  spec.defined_schema_anchors = (char **)C_CDD_CALLOC(1, sizeof(char *));
  spec.defined_schema_dynamic_anchors =
      (char **)C_CDD_CALLOC(1, sizeof(char *));

  def_struct.name = C_CDD_STRDUP("TestStruct");
  def_struct.kind = KIND_STRUCT;
  def_struct.details.struct_fields = sf;

  def_enum.name = C_CDD_STRDUP("TestEnum");
  def_enum.kind = KIND_ENUM;
  def_enum.details.enum_members = em;

  types.size = 2;
  types.capacity = 2;
  types.items =
      (struct TypeDefinition *)C_CDD_CALLOC(2, sizeof(struct TypeDefinition));
  types.items[0] = def_struct;
  types.items[1] = def_enum;

  ASSERT_EQ(CDD_C_SUCCESS, c2openapi_register_types(&spec, &types));
  g_cdd_last_alloc_err = openapi_spec_free(&spec);

  /* OOM & strdup sweep across reserve_defined_schema_slot and
   * c2openapi_register_types (struct unions + enum) */
  {
    char *u_arr[2];
    int step;
    cdd_c_error_t sweep_rc = CDD_C_ERROR_MEMORY;
    u_arr[0] = cdd_test_mut_str("string");
    u_arr[1] = cdd_test_mut_str("integer");
    g_cdd_last_alloc_err = struct_fields_init(sf);
    g_cdd_last_alloc_err =
        struct_fields_add(sf, "u_prop", "union", NULL, NULL, NULL);
    sf->fields[0].type_union = u_arr;
    sf->fields[0].n_type_union = 2;
    sf->fields[0].items_type_union = u_arr;
    sf->fields[0].n_items_type_union = 2;
    g_cdd_last_alloc_err = enum_members_init(em);
    g_cdd_last_alloc_err = enum_members_add(em, "VAL_A");

    for (step = 1; step <= 40; ++step) {
      struct OpenAPI_Spec s_oom;
      memset(&s_oom, 0, sizeof(s_oom));
      s_oom.defined_schema_ids = (char **)C_CDD_CALLOC(1, sizeof(char *));
      s_oom.defined_schema_anchors = (char **)C_CDD_CALLOC(1, sizeof(char *));
      s_oom.defined_schema_dynamic_anchors =
          (char **)C_CDD_CALLOC(1, sizeof(char *));
      g_cdd_alloc_fail = step;
      sweep_rc = c2openapi_register_types(&s_oom, &types);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = openapi_spec_free(&s_oom);
      if (sweep_rc == CDD_C_SUCCESS) {
        break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, sweep_rc);

    sweep_rc = CDD_C_ERROR_MEMORY;
    for (step = 1; step <= 30; ++step) {
      struct OpenAPI_Spec s_oom;
      memset(&s_oom, 0, sizeof(s_oom));
      g_cdd_strdup_fail = step;
      sweep_rc = c2openapi_register_types(&s_oom, &types);
      g_cdd_strdup_fail = 0;
      g_cdd_last_alloc_err = openapi_spec_free(&s_oom);
      if (sweep_rc == CDD_C_SUCCESS) {
        break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, sweep_rc);

    sf->fields[0].type_union = NULL;
    sf->fields[0].n_type_union = 0;
    sf->fields[0].items_type_union = NULL;
    sf->fields[0].n_items_type_union = 0;
  }

  g_cdd_last_alloc_err = type_def_list_free(&types);
  PASS();
}

/**
 * @brief Executes the c2openapi_schema_suite test suite.
 */
SUITE(c2openapi_schema_suite) {
  RUN_TEST(test_openapi_spec_init_null);
  RUN_TEST(test_openapi_spec_init_null2);
  RUN_TEST(test_register_single_struct);
  RUN_TEST(test_register_deduplication);
  RUN_TEST(test_register_multiple_structs);
  RUN_TEST(test_register_null_safety);
  RUN_TEST(test_register_enum_schema);
  RUN_TEST(test_register_type_union_copy);
  RUN_TEST(test_register_ids_anchors);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */
#endif /* TEST_C2OPENAPI_SCHEMA_H */
