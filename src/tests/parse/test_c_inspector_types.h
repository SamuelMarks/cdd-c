/**
 * @file test_c_inspector_types.h
 * @brief Unit tests for C inspector type scanning logic.
 *
 * Verifies parsing of struct and enum definitions, including C23 specific
 * syntax.
 *
 * @author Samuel Marks
 */

#ifndef TEST_C_INSPECTOR_TYPES_H
#define TEST_C_INSPECTOR_TYPES_H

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
#include "classes/parse/cdd_serde_internal.h"
#include "classes/parse/inspector.h"
#include "functions/parse/fs.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif
/* clang-format on */

/**
 * @brief test_scan_c23_enum_fixed_type
 * @return TEST
 */
TEST test_scan_c23_enum_fixed_type(void) {
  const char *filename = cdd_test_mut_str("test_c23_enum.h");
  const char *content = cdd_test_mut_str("enum E : long { A, B };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  rc = type_def_list_init(&types);
  ASSERT_EQ(0, rc);

  rc = c_inspector_scan_file_types(filename, &types);
  ASSERT_EQ(0, rc);

  /* Should identify one enum named "E", stripping ": long" */
  ASSERT_EQ(1, types.size);
  ASSERT_EQ(KIND_ENUM, types.items[0].kind);
  ASSERT_STR_EQ("E", types.items[0].name);

  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_scan_c23_enum_fixed_type_whitespace
 * @return TEST
 */
TEST test_scan_c23_enum_fixed_type_whitespace(void) {
  const char *filename = cdd_test_mut_str("test_c23_enum_ws.h");
  const char *content =
      cdd_test_mut_str("enum  MyEnum  :  unsigned int  { X , Y };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  g_cdd_last_alloc_err = type_def_list_init(&types);

  rc = c_inspector_scan_file_types(filename, &types);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(1, types.size);
  ASSERT_STR_EQ("MyEnum", types.items[0].name);

  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_scan_classic_enum
 * @return TEST
 */
TEST test_scan_classic_enum(void) {
  const char *filename = cdd_test_mut_str("test_classic.h");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif

  rc = write_to_file(filename, "enum Classic { ONE };");
  ASSERT_EQ(0, rc);

  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);

  ASSERT_EQ(1, types.size);
  ASSERT_STR_EQ("Classic", types.items[0].name);

  g_cdd_last_alloc_err = type_def_list_free(&types);
  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief c_inspector_types_suite
 * @return Test or helper result.
 */

TEST test_inspector_nulls(void) {
  struct TypeDefList list = {0};
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, type_def_list_init(NULL));
  g_cdd_last_alloc_err = type_def_list_free(NULL);

  /* Create an empty struct/enum with NULL details to test free bounds */
  g_cdd_last_alloc_err = type_def_list_init(&list);

  list.items = calloc(2, sizeof(struct TypeDefinition));
  list.size = 2;
  list.capacity = 2;

  list.items[0].kind = KIND_ENUM;
  list.items[0].details.enum_members = NULL;

  list.items[1].kind = KIND_STRUCT;
  list.items[1].details.struct_fields = NULL;

  g_cdd_last_alloc_err = type_def_list_free(&list);

  /* Create a struct with fields, one of which has NULL name */
  g_cdd_last_alloc_err = type_def_list_init(&list);
  list.items = calloc(1, sizeof(struct TypeDefinition));
  list.size = 1;
  list.capacity = 1;
  list.items[0].kind = KIND_STRUCT;
  list.items[0].details.struct_fields = calloc(1, sizeof(struct StructFields));
  list.items[0].details.struct_fields->fields =
      calloc(1, sizeof(struct StructField));
  list.items[0].details.struct_fields->size = 1;
  list.items[0].details.struct_fields->capacity = 1;
  g_cdd_last_alloc_err = type_def_list_free(&list);
  /* 3. Hit capacity logic and k < end_idx without LBRACE */
  {
    struct FuncSigList sig_list;
    g_cdd_last_alloc_err = func_sig_list_init(&sig_list);
    g_cdd_last_alloc_err = c_inspector_extract_signatures(
        "void f1() {} void f2() {} void f3() {} void f4() {} void f5() {} "
        "void f6() {} void f7() {} void f8() {} void f9() {} void f10() {}"
        "void proto(int a);",
        &sig_list);
    g_cdd_last_alloc_err = func_sig_list_free(&sig_list);
  }

  /* 4. Hit n > start_idx false condition */
  {
    struct FuncSigList sig_list;
    g_cdd_last_alloc_err = func_sig_list_init(&sig_list);
    g_cdd_last_alloc_err = c_inspector_extract_signatures("(){}", &sig_list);
    g_cdd_last_alloc_err = func_sig_list_free(&sig_list);
  }

  /* 5. Another attempt for n > start_idx */
  {
    struct FuncSigList sig_list;
    g_cdd_last_alloc_err = func_sig_list_init(&sig_list);
    g_cdd_last_alloc_err = c_inspector_extract_signatures(" ( ) {}", &sig_list);
    g_cdd_last_alloc_err = func_sig_list_free(&sig_list);
  }

  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief test_inspector_oom
 * @return TEST
 */
TEST test_inspector_oom(void) {
  const char *filename = cdd_test_mut_str("test_oom.h");
  const char *content =
      cdd_test_mut_str("enum E { A, B }; struct S { int x; };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  for (i = 1; i < 20; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    rc = c_inspector_scan_file_types(filename, &types);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = type_def_list_free(&types);
    /* remove early break to force all limits */ /* Success means we passed the
                                                    allocations */
  }

  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom
 * @return TEST
 */
TEST test_inspector_extract_sig_oom(void) {
  const char *code = cdd_test_mut_str("/* doc */ void foo(int a, ...) { }");
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 1; i < 40; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures(code, &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
    /* remove early break to force all limits */
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_extract_sig_nulls
 * @return TEST
 */
TEST test_inspector_extract_sig_nulls(void) {
  struct FuncSigList out;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, func_sig_list_init(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c_inspector_extract_signatures(NULL, &out));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c_inspector_extract_signatures("void foo(void){}", NULL));

  g_cdd_last_alloc_err = func_sig_list_init(&out);

  /* Missing name logic */
  ASSERT_EQ(CDD_C_SUCCESS,
            c_inspector_extract_signatures("void (void){}", &out));
  g_cdd_last_alloc_err = func_sig_list_free(&out);

  /* Variadic coverage */
  g_cdd_last_alloc_err = func_sig_list_init(&out);
  ASSERT_EQ(CDD_C_SUCCESS,
            c_inspector_extract_signatures("void bar(int a, ...) {}", &out));
  g_cdd_last_alloc_err = func_sig_list_free(&out);

  g_cdd_last_alloc_err = func_sig_list_free(NULL);

  /* File IO branch coverage */
  {
    struct TypeDefList types;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_inspector_scan_file_types(NULL, &types));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_inspector_scan_file_types("f.c", NULL));

    /* Missing file */
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              c_inspector_scan_file_types("does_not_exist_999.h", &types));

    g_cdd_last_alloc_err = type_def_list_free(&types);
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_struct_empty_fields
 * @return TEST
 */
TEST test_inspector_struct_empty_fields(void) {
  const char *filename = cdd_test_mut_str("test_empty_struct.h");
  const char *content = cdd_test_mut_str("struct Empty { };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  g_cdd_last_alloc_err = type_def_list_init(&types);
  rc = c_inspector_scan_file_types(filename, &types);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = type_def_list_free(&types);

  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom_2
 * @return TEST
 */
TEST test_inspector_extract_sig_oom_2(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 1; i < 20; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures(
        "void my_func() { /* body */ } void /* doc */ other(int a) {}", &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
    /* remove early break to force all limits */
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom_3
 * @return TEST
 */
TEST test_inspector_extract_sig_oom_3(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 1; i < 20; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures(
        "void my_func() { /* body */ } void other(int a) {}", &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
    /* remove early break to force all limits */
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_list_frees_with_partial_alloc
 * @return TEST
 */
TEST test_inspector_list_frees_with_partial_alloc(void) {
  /* Provide empty spans for func sigs */
  struct FuncSigList out;
  g_cdd_last_alloc_err = func_sig_list_init(&out);
  g_cdd_last_alloc_err = c_inspector_extract_signatures("void() {}", &out);
  g_cdd_last_alloc_err = func_sig_list_free(&out);
  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom_4
 * @return TEST
 */
TEST test_inspector_extract_sig_oom_4(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 1; i < 30; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures(
        "/* doc1 */ void my_func() {} /* doc2 */ void other(int a) {}", &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
    /* remove early break to force all limits */
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_struct_fields_oom_2
 * @return TEST
 */
TEST test_inspector_struct_fields_oom_2(void) {
  const char *filename = cdd_test_mut_str("test_oom_struct2.h");
  const char *content =
      cdd_test_mut_str("struct Empty { }; struct NotEmpty { int a; };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  for (i = 1; i < 30; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    rc = c_inspector_scan_file_types(filename, &types);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = type_def_list_free(&types);
    /* remove early break to force all limits */
  }

  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_struct_empty_fields_oom_3
 * @return TEST
 */
TEST test_inspector_struct_empty_fields_oom_3(void) {
  const char *filename = cdd_test_mut_str("test_oom_struct3.h");
  const char *content = cdd_test_mut_str("struct Empty { };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  for (i = 1; i < 30; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    rc = c_inspector_scan_file_types(filename, &types);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = type_def_list_free(&types);
    /* remove early break to force all limits */
  }

  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_struct_empty_fields_no_name_oom
 * @return TEST
 */
TEST test_inspector_struct_empty_fields_no_name_oom(void) {
  const char *filename = cdd_test_mut_str("test_oom_struct4.h");
  const char *content = cdd_test_mut_str("struct { }; struct { int a; "
                                         "}; enum { }; enum { A };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  for (i = 1; i < 30; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    rc = c_inspector_scan_file_types(filename, &types);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = type_def_list_free(&types);
    /* remove early break to force all limits */
  }

  remove(filename);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom_tokenize
 * @return TEST
 */
TEST test_inspector_extract_sig_oom_tokenize(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 1; i < 40; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures("void foo(int a, ...) {}", &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
  }

  PASS();
}

/**
 * @brief test_inspector_extract_sig_oom_parse_tokens
 * @return TEST
 */
TEST test_inspector_extract_sig_oom_parse_tokens(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /*  (moved to global) */

  for (i = 40; i < 80; ++i) {
    g_cdd_alloc_fail = i;
    g_cdd_last_alloc_err = func_sig_list_init(&out);
    rc = c_inspector_extract_signatures("void foo(int a, ...) {}", &out);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = func_sig_list_free(&out);
  }

  PASS();
}

/**
 * @brief test_inspector_extract_sig_fail_tokenizer
 * @return TEST
 */
TEST test_inspector_extract_sig_fail_tokenizer(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  g_cdd_last_alloc_err = func_sig_list_init(&out);
  rc = c_inspector_extract_signatures("int a = \xff\xff;", &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out.size);
  g_cdd_last_alloc_err = func_sig_list_free(&out);
  PASS();
}

/**
 * @brief test_inspector_extract_sig_fail_parser
 * @return TEST
 */
TEST test_inspector_extract_sig_fail_parser(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  g_cdd_last_alloc_err = func_sig_list_init(&out);
  rc = c_inspector_extract_signatures("int f( { }", &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out.size);
  g_cdd_last_alloc_err = func_sig_list_free(&out);
  PASS();
}

/**
 * @brief test_inspector_extract_sig_fail_parser_err
 * @return TEST
 */
TEST test_inspector_extract_sig_fail_parser_err(void) {
  struct FuncSigList out;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  g_cdd_last_alloc_err = func_sig_list_init(&out);
  rc = c_inspector_extract_signatures("int f( { }", &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out.size);
  g_cdd_last_alloc_err = func_sig_list_free(&out);

  g_cdd_last_alloc_err = func_sig_list_init(&out);
  /* Covers: while (n > start_idx) exit */
  rc = c_inspector_extract_signatures("int () { }", &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out.size);
  g_cdd_last_alloc_err = func_sig_list_free(&out);

  PASS();
}

/**
 * @brief test_inspector_strdup_oom
 * @return TEST
 */
TEST test_inspector_strdup_oom(void) {
  const char *filename = cdd_test_mut_str("test_oom_strdup.h");
  const char *content = cdd_test_mut_str("enum MyEnum { A, B };");
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  int i;
  /* extern C_CDD_EXPORT int g_cdd_strdup_fail; (moved to global) */

  rc = write_to_file(filename, content);
  ASSERT_EQ(0, rc);

  for (i = 1; i < 10; ++i) {
    g_cdd_strdup_fail = i;
    g_cdd_last_alloc_err = type_def_list_init(&types);
    rc = c_inspector_scan_file_types(filename, &types);
    g_cdd_strdup_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_last_alloc_err = type_def_list_free(&types);
    /* break removed to force all strdup fails */
  }

  remove(filename);
  PASS();
}

#ifndef _WIN32
/* Moved extern declarations for C89 compliance */
extern C_CDD_EXPORT int g_cdd_strdup_fail;

#endif

/**
 * @brief test_inspector_io_error_perms
 * @return TEST
 */
TEST test_inspector_io_error_perms(void) {
  struct TypeDefList types;
#ifdef _MSC_VER
  int rc;
#else
  int rc __attribute__((unused));
#endif
  const char *filename = cdd_test_mut_str("test_no_read.h");

  g_cdd_last_alloc_err = write_to_file(filename, "");
#if !defined(_WIN32) && !defined(__CYGWIN__)
  chmod(filename, 0200);
#endif

  g_cdd_last_alloc_err = type_def_list_init(&types);
  rc = c_inspector_scan_file_types(filename, &types);
#if !defined(_WIN32) && !defined(__CYGWIN__)
  ASSERT_EQ(CDD_C_ERROR_IO, rc);
#else
  ASSERT_EQ(CDD_C_SUCCESS, rc);
#endif
  g_cdd_last_alloc_err = type_def_list_free(&types);

#if !defined(_WIN32) && !defined(__CYGWIN__)
  chmod(filename, 0644);
#endif
  remove(filename);

  PASS();
}
/**
 * @brief Unit test test_inspector_branch_coverage.
 * @return Greatest test result.
 */
TEST test_inspector_branch_coverage(void) {
  const char *filename = cdd_test_mut_str("test_branch_cov.h");
  struct TypeDefList types;

  /* 1. All-whitespace name: "struct    {" */
  g_cdd_last_alloc_err = write_to_file(filename, "struct    { int a; };");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_last_alloc_err = type_def_list_free(&types);

  /* 2. enum_members_init failure */
  g_cdd_last_alloc_err = write_to_file(filename, "enum X { A };");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_alloc_fail = 5;
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_alloc_fail = 0;
  g_cdd_last_alloc_err = type_def_list_free(&types);

  /* 3. struct_fields_init failure */
  g_cdd_last_alloc_err = write_to_file(filename, "struct Y { int a; };");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_alloc_fail = 5;
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_alloc_fail = 0;
  g_cdd_last_alloc_err = type_def_list_free(&types);

  /* 4. strdup failure inside struct field processing (line 277) */
  g_cdd_last_alloc_err = write_to_file(filename, "struct Z { int a; };");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_strdup_fail = 1;
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_strdup_fail = 0;
  g_cdd_last_alloc_err = type_def_list_free(&types);

  /* 5. strdup failure inside enum field processing */
  g_cdd_last_alloc_err = write_to_file(filename, "enum W { A, B };");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_strdup_fail = 1;
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_strdup_fail = 0;
  g_cdd_last_alloc_err = type_def_list_free(&types);

  /* 5b. Struct member parsing failure via g_cdd_strdup_fail = 2 */
  g_cdd_last_alloc_err =
      write_to_file(filename, "struct BadMember {\n  int a; };\n");
  g_cdd_last_alloc_err = type_def_list_init(&types);
  g_cdd_strdup_fail = 2;
  g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
  g_cdd_strdup_fail = 0;
  g_cdd_last_alloc_err = type_def_list_free(&types);

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_str_starts_with;
    g_cdd_last_alloc_err = write_to_file(filename, "enum X { A };");
    g_cdd_last_alloc_err = type_def_list_init(&types);

    g_cdd_fail_str_starts_with = 1;
    g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
    g_cdd_fail_str_starts_with = 0;

    g_cdd_fail_str_starts_with = 2;
    g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
    g_cdd_fail_str_starts_with = 0;

    g_cdd_last_alloc_err = type_def_list_free(&types);
  }
#endif

  /* 6. Zero capacity list */
  {
    struct FuncSigList zout = {0};
    g_cdd_last_alloc_err = c_inspector_extract_signatures("int f() {}", &zout);
    g_cdd_last_alloc_err = func_sig_list_free(&zout);
  }

  /* 7. Comprehensive comment, union, enum, and OOM coverage in inspector.c */
  {
    FILE *fp = fopen(filename, "w");
    int k;
    fprintf(fp, "/* ");
    for (k = 0; k < 2040; ++k)
      fputc('c', fp);
    fprintf(fp, " */\n/* second */\n");
    fputs("/not_a_comment;\n"
          "// single line comment\n"
          "/* multi line\n"
          "   block comment */\n"
          "/** @details Enum details\n * @cdd(alias = \"e_alias\", rename_all "
          "= \"snake_case\") */\n"
          "enum RichInspEnum {\n"
          "  /not_enum_cmt,\n"
          "  // single line enum cmt\n"
          "  RichInspEnum /* closed inline */ ,\n"
          "  RichInspEnum_ /* unclosed inline,\n"
          "  RichInspEnum_,\n"
          "  RichInspEnum_V1 = 1,\n",
          fp);
    fputs("  /** @details V2 details */\n"
          "  /** @cdd(rename = \"v2_explicit\") */\n"
          "  /** @cdd(other) */\n"
          "  RichInspEnum_V2 = 2,\n"
          "  /** @cdd(case = \"lowercase\") */\n"
          "  /** @cdd(replace(\"_\" \"-\")) */\n"
          "  RichInspEnum_V3,\n"
          "  /** @cdd(replace(\"_\" \"-\")) */\n"
          "  /** @cdd(alias = \"v4_alias\") */\n"
          "  RichInspEnum_V4,\n"
          "  /** @cdd(case = \"UPPERCASE\") */\n"
          "  OTHER_V5\n"
          "};\n",
          fp);
    fputs("/** @details Container details\n * @cdd(alias = \"s_alias\") */\n"
          "struct RichInspStruct {\n"
          "  ; /** @brief trailing on empty struct */\n"
          "  // single line struct cmt\n"
          "  /** @details Field 1 details\n * @cdd(alias = \"f1_alias\") */\n"
          "  int f1; // trailing single line cmt\n"
          "  int f1b; /** @details Trailing f1\n * @cdd(alias = \"f1_tr\") */\n"
          "  ; /** @brief trailing on empty field */\n",
          fp);
    fputs("  /** @details Ignored singleword cmt */\n"
          "  singleword;\n"
          "  int no_cmt_field;\n"
          "  union { int u1; } data;\n"
          "  union{\n    int u2;\n  }\n"
          "  union{\n    int u3;\n  }}\n"
          "struct TaggedU {\n"
          "  int not_tag;\n"
          "  union { int a; } u;\n"
          "  union not_brace;\n"
          "  unionx;\n"
          "  /not_cmt;\n"
          "  int z; /not_cmt_tr\n"
          "};\n"
          "struct UnclosedUnion {\n"
          "  union { int a;\n",
          fp);
    fclose(fp);

    g_cdd_last_alloc_err = type_def_list_init(&types);
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(filename, &types));
    g_cdd_last_alloc_err = type_def_list_free(&types);

    for (k = 1; k <= 60; ++k) {
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = type_def_list_init(&types);
      g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
      g_cdd_strdup_fail = 0;
      g_cdd_last_alloc_err = type_def_list_free(&types);
    }
    for (k = 1; k <= 60; ++k) {
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err = type_def_list_init(&types);
      g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = type_def_list_free(&types);
    }
    for (k = 1; k <= 400; ++k) {
      g_cdd_last_alloc_err = type_def_list_init(&types);
      g_cdd_step_fail = k;
      g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
      g_cdd_step_fail = 0;
      g_cdd_last_alloc_err = type_def_list_free(&types);
    }

    /* Function with callback parameter (multiple parens) */
    {
      struct FuncSigList sigs = {0};
      ASSERT_EQ(
          CDD_C_SUCCESS,
          c_inspector_extract_signatures(
              "/* doc */ int with_cb(const char *name, int (*cb)(void), int x) "
              "{}",
              &sigs));
      ASSERT_EQ(1, sigs.size);
      ASSERT_STR_EQ("int", sigs.items[0].return_type);
      ASSERT_EQ(3, sigs.items[0].n_params);
      ASSERT_STR_EQ("const char *", sigs.items[0].params[0].type);
      ASSERT_STR_EQ("name", sigs.items[0].params[0].name);
      ASSERT_STR_EQ("int", sigs.items[0].params[2].type);
      ASSERT_STR_EQ("x", sigs.items[0].params[2].name);
      g_cdd_last_alloc_err = func_sig_list_free(&sigs);

      /* Test >16 parameters dynamic reallocation, OOM, and >63 char span */
      {
        const char *many_params_src =
            "/** doc */\n"
            "unsigned long long int const volatile * const "
            "very_long_return_type_func("
            "int p0, int p1, int p2, int p3, int p4, int p5, int p6, int p7, "
            "int p8, int p9, int p10, int p11, int p12, int p13, int p14, "
            "int p15, int p16, int p17, int p18, "
            "unsigned long long int const volatile * const "
            "very_long_parameter_identifier_name_that_exceeds_sixty_four_bytes"
            ") {}";
        g_cdd_last_alloc_err = func_sig_list_init(&sigs);
        ASSERT_EQ(CDD_C_SUCCESS,
                  c_inspector_extract_signatures(many_params_src, &sigs));
        ASSERT_EQ(1, sigs.size);
        ASSERT_EQ(20, sigs.items[0].n_params);
        g_cdd_last_alloc_err = func_sig_list_free(&sigs);

        for (k = 1; k <= 25; ++k) {
          g_cdd_alloc_fail = k;
          g_cdd_last_alloc_err = func_sig_list_init(&sigs);
          g_cdd_last_alloc_err =
              c_inspector_extract_signatures(many_params_src, &sigs);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = func_sig_list_free(&sigs);
        }
        for (k = 1; k <= 80; ++k) {
          g_cdd_last_alloc_err = func_sig_list_init(&sigs);
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err =
              c_inspector_extract_signatures("int f(int a) {}", &sigs);
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = func_sig_list_free(&sigs);
        }
        /* Also test without docstring when param realloc fails */
        for (k = 1; k <= 25; ++k) {
          g_cdd_alloc_fail = k;
          g_cdd_last_alloc_err = func_sig_list_init(&sigs);
          g_cdd_last_alloc_err = c_inspector_extract_signatures(
              "void f(int a0, int a1, int a2, int a3, int a4, int a5, int a6, "
              "int a7, int a8) {}",
              &sigs);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = func_sig_list_free(&sigs);
        }
      }
    }

    /* Typedef struct/enum, multi-line brace, and inline comment delimiters */
    fp = fopen(filename, "w");
    fputs("typedef struct {\n"
          "  int a; /* comment with ; and } inside */\n"
          "  const char *s; /* \"quoted;}\" */\n"
          "} AnonTypedefStruct;\n"
          "typedef enum {\n"
          "   E_ONE = 1, /* a, b, } */\n"
          "   E_TWO = 2\n"
          "} AnonTypedefEnum;\n"
          "/** @cdd rename_all = \"camelCase\" */\n"
          "struct MultiLineStruct\n"
          "{\n"
          "  int first_field;\n"
          "};\n"
          "/** @cdd rename_all = \"UPPERCASE\" */\n"
          "enum MultiLineEnum\n"
          "{\n"
          "  ML_A,\n"
          "  ML_B\n"
          "};\n"
          "enum{AnonE1};\n"
          "struct{int x;};\n",
          fp);
    fclose(fp);
    g_cdd_last_alloc_err = type_def_list_init(&types);
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(filename, &types));
    ASSERT_EQ(4, types.size);
    ASSERT_STR_EQ("AnonTypedefStruct", types.items[0].name);
    ASSERT_EQ(2, types.items[0].details.struct_fields->size);
    ASSERT_STR_EQ("AnonTypedefEnum", types.items[1].name);
    ASSERT_EQ(2, types.items[1].details.enum_members->size);
    ASSERT_STR_EQ("MultiLineStruct", types.items[2].name);
    ASSERT_EQ(CDD_SERDE_CASE_CAMELCASE,
              types.items[2].details.struct_fields->serde_rename_all);
    ASSERT_STR_EQ("MultiLineEnum", types.items[3].name);
    ASSERT_EQ(CDD_SERDE_CASE_UPPERCASE,
              types.items[3].details.enum_members->serde_rename_all);
    g_cdd_last_alloc_err = type_def_list_free(&types);
    for (k = 1; k <= 30; ++k) {
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err = type_def_list_init(&types);
      g_cdd_last_alloc_err = c_inspector_scan_file_types(filename, &types);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = type_def_list_free(&types);
    }

    /* Long comments inside enum and struct (>2048 chars and >512 chars) */
    fp = fopen(filename, "w");
    fprintf(fp, "enum LongEnumCmt {\n  /* ");
    for (k = 0; k < 600; ++k)
      fputc('e', fp);
    fprintf(fp, " */\n  /* ");
    for (k = 0; k < 1600; ++k)
      fputc('f', fp);
    fprintf(fp, " */\n  V1 /* ");
    for (k = 0; k < 600; ++k)
      fputc('g', fp);
    fprintf(fp, " */\n};\nstruct LongStructCmt {\n  /* ");
    for (k = 0; k < 1200; ++k)
      fputc('s', fp);
    fprintf(fp, " */\n  /* ");
    for (k = 0; k < 1200; ++k)
      fputc('t', fp);
    fprintf(fp, " */\n  int x;\n};\n");
    fclose(fp);
    g_cdd_last_alloc_err = type_def_list_init(&types);
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(filename, &types));
    g_cdd_last_alloc_err = type_def_list_free(&types);
  }

  remove(filename);

#ifdef CDD_BUILD_TESTS
  {
    int step;
    const char *tup = "(\"a\" -> \"b\")";
    const char *keys = " ) key";
    const char *dox_tags[] = {
        "/** @brief b\n * @details d\n * @version 1\n * @author a */",
        ("/** @summary s\n * @description d\n * @infoVersion 2\n * @contact c "
         "*/"),
        "/** Plain brief */"};
    size_t di;
    for (step = 1; step <= 3; ++step) {
      const char *p = tup;
      char fbuf[16], tbuf[16];
      g_cdd_step_fail = step;
      g_cdd_last_alloc_err = cdd_serde_parse_replace_tuple(
          &p, tup + strlen(tup), fbuf, sizeof(fbuf), tbuf, sizeof(tbuf));
      g_cdd_step_fail = 0;
    }
    for (step = 1; step <= 3; ++step) {
      const char *p = keys;
      char kbuf[16];
      g_cdd_step_fail = step;
      g_cdd_last_alloc_err =
          cdd_serde_next_key(&p, keys + strlen(keys), kbuf, sizeof(kbuf));
      g_cdd_step_fail = 0;
    }
    for (step = 1; step <= 4; ++step) {
      int bval = 0;
      g_cdd_step_fail = step;
      g_cdd_last_alloc_err = cdd_serde_parse_bool_val("true", &bval);
      g_cdd_step_fail = 0;
    }
    for (di = 0; di < sizeof(dox_tags) / sizeof(dox_tags[0]); ++di) {
      for (step = 1; step <= 6; ++step) {
        char bb[32], db[32], vb[32], ab[32];
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err = cdd_serde_extract_doxygen_fallbacks(
            dox_tags[di], bb, sizeof(bb), db, sizeof(db), vb, sizeof(vb), ab,
            sizeof(ab));
        g_cdd_step_fail = 0;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Executes the c_inspector_types_suite test suite.
 */
SUITE(c_inspector_types_suite) {
  RUN_TEST(test_scan_c23_enum_fixed_type);
  RUN_TEST(test_scan_c23_enum_fixed_type_whitespace);
  RUN_TEST(test_scan_classic_enum);
  RUN_TEST(test_inspector_nulls);
  RUN_TEST(test_inspector_oom);
  RUN_TEST(test_inspector_extract_sig_oom);
  RUN_TEST(test_inspector_extract_sig_nulls);
  RUN_TEST(test_inspector_struct_empty_fields);
  RUN_TEST(test_inspector_extract_sig_oom_2);
  RUN_TEST(test_inspector_extract_sig_oom_3);
  RUN_TEST(test_inspector_list_frees_with_partial_alloc);
  RUN_TEST(test_inspector_extract_sig_oom_4);
  RUN_TEST(test_inspector_struct_fields_oom_2);
  RUN_TEST(test_inspector_struct_empty_fields_oom_3);
  RUN_TEST(test_inspector_struct_empty_fields_no_name_oom);
  RUN_TEST(test_inspector_extract_sig_oom_tokenize);
  RUN_TEST(test_inspector_extract_sig_oom_parse_tokens);
  RUN_TEST(test_inspector_extract_sig_fail_tokenizer);
  RUN_TEST(test_inspector_extract_sig_fail_parser);
  RUN_TEST(test_inspector_extract_sig_fail_parser_err);
  RUN_TEST(test_inspector_strdup_oom);
  RUN_TEST(test_inspector_io_error_perms);
  RUN_TEST(test_inspector_branch_coverage);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_C_INSPECTOR_TYPES_H */
