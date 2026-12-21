/**
 * @file test_declarator_parser.h
 * @brief Unit tests and mocks in test_declarator_parser.h.
 */
#ifndef TEST_DECLARATOR_PARSER_H
#define TEST_DECLARATOR_PARSER_H

#ifdef __cplusplus
extern "C" {
#endif
/* extern C_CDD_EXPORT int g_io_calls; (moved to global) */
/* extern C_CDD_EXPORT int g_fail_io_after; (moved to global) */
/* extern C_CDD_EXPORT int g_cdd_strdup_fail; (moved to global) */

/* clang-format off */
#include "c_cdd_export.h"
#include <assert.h>
#include <greatest.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "functions/parse/declarator.h"
#include "functions/parse/tokenizer.h"

extern C_CDD_EXPORT cdd_c_error_t add_type_node(struct DeclInfo *info,
                                                struct DeclType **current_tail,
                                                struct DeclType *node);

extern C_CDD_EXPORT cdd_c_error_t
is_grouping_paren(const struct TokenList *tokens, size_t paren_idx,
                  size_t limit, int *out_is_grouping);
/* clang-format on */

/* Moved extern declarations for C89 compliance */
/** @brief Test definition g_io_calls. */
extern C_CDD_EXPORT int g_io_calls;
/** @brief Test definition g_fail_io_after. */
extern C_CDD_EXPORT int g_fail_io_after;
extern C_CDD_EXPORT int g_cdd_strdup_fail;
extern C_CDD_EXPORT int g_cdd_alloc_fail;
/** @brief Test definition g_cdd_fail_skip_ws. */
extern C_CDD_EXPORT int g_cdd_fail_skip_ws;
/** @brief Test definition g_cdd_fail_skip_ws_back. */
extern C_CDD_EXPORT int g_cdd_fail_skip_ws_back;
/** @brief Test definition g_cdd_fail_skip_group. */
extern C_CDD_EXPORT int g_cdd_fail_skip_group;
/** @brief Test definition g_cdd_fail_add_type_node. */
extern C_CDD_EXPORT int g_cdd_fail_add_type_node;
/** @brief Test definition g_cdd_fail_create_node. */
extern C_CDD_EXPORT int g_cdd_fail_create_node;
/** @brief Test definition g_cdd_fail_find_pivot. */
extern C_CDD_EXPORT int g_cdd_fail_find_pivot;
/** @brief Test definition g_cdd_fail_is_grouping_paren. */
extern C_CDD_EXPORT int g_cdd_fail_is_grouping_paren;

/**
 * @brief Resets mock failure counters for declarator tests.
 */
static void reset_decl_mocks(void) {
  g_cdd_fail_skip_ws = 0;
  g_cdd_fail_skip_ws_back = 0;
  g_cdd_fail_skip_group = 0;
  g_cdd_fail_add_type_node = 0;
  g_cdd_fail_create_node = 0;
  g_cdd_fail_find_pivot = 0;
  g_cdd_fail_is_grouping_paren = 0;
  g_cdd_alloc_fail = 0;
  g_cdd_strdup_fail = 0;
  g_fail_io_after = -1;
}

/**
 * @brief Helper to tokenize a C snippet for declarator parser tests.
 * @param[in] code Parameter code.
 * @return Test or helper result.
 */
static struct TokenList *setup_tokens(const char *code) {
  struct TokenList *tl = NULL;
  cdd_c_error_t rc = 0;
  rc = tokenize(az_span_create_from_str(code), &tl);
  if (rc != CDD_C_SUCCESS) {
    return NULL;
  }
  return tl;
}

/**
 * @brief Helper to verify a Type Chain against expected Kinds.
 * @param[in,out] head Parameter head.
 * @param[in] n Parameter n.
 * @return Test or helper result.
 */
NO_DISCARD static greatest_test_res verify_chain(struct DeclType *head, int n,
                                                 ...) {
  va_list args;
  int i;
  struct DeclType *curr = head;

  va_start(args, n);
  for (i = 0; i < n; i++) {
    int expected_kind = va_arg(args, int);
    ASSERT_EQ_FMT((int)expected_kind, curr ? (int)curr->kind : -1, "%d");
    curr = curr->inner;
  }
  va_end(args);
  ASSERT_EQ(NULL, curr);
  g_fail_io_after = -1;
  PASS();
}

/* --- Concrete Declarator Tests (Named) --- */

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_basic_int(void) {
  const char *code = cdd_test_mut_str("int x");
  struct TokenList *tl;
  struct DeclInfo info;
  int rc = 0;

  g_cdd_alloc_fail = 1;
  ASSERT_EQ(NULL, setup_tokens(code));
  g_cdd_alloc_fail = 0;

  tl = setup_tokens(code);
  ASSERT(tl);
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("x", info.identifier);
  CHECK_CALL(verify_chain(info.type, 1, DECL_BASE));
  ASSERT_STR_EQ("int", info.type->data.base.name);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_ptr(void) {
  const char *code = cdd_test_mut_str("char *p");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = 0;

  rc = parse_declaration(tl, 0, tl->size, &info);
  rc += 0;
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("p", info.identifier);
  CHECK_CALL(verify_chain(info.type, 2, DECL_PTR, DECL_BASE));
  ASSERT_STR_EQ("char", info.type->inner->data.base.name);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_pointer_qualifiers(void) { /* int * const volatile p */
  const char *code = cdd_test_mut_str("int * const volatile restrict p");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("p", info.identifier);
  CHECK_CALL(verify_chain(info.type, 2, DECL_PTR, DECL_BASE));

  /* Verify qualifiers are captured */
  ASSERT(info.type->data.ptr.qualifiers != NULL);
  /* The order depends on scan direction (leftward).
     x -> volatile -> const -> *.
     Join range [volatile_start, const_end].
     Should contain "const volatile" or "volatile const" depending on original
     string order? Code is "const volatile". Range is [const, volatile].
 * @return Test or helper result.
  */
  ASSERT(strstr(info.type->data.ptr.qualifiers, "const") != NULL);
  ASSERT(strstr(info.type->data.ptr.qualifiers, "volatile") != NULL);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_atomic_specifier(void) { /* _Atomic(int) ax */
  const char *code = cdd_test_mut_str("_Atomic(int) ax");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("ax", info.identifier);
  /* Should parse `_Atomic(int)` as the base type part */
  CHECK_CALL(verify_chain(info.type, 1, DECL_BASE));
  ASSERT_STR_EQ("_Atomic(int)", info.type->data.base.name);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_complex_specifier(void) { /* double _Complex c */
  const char *code = cdd_test_mut_str("double _Complex c");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("c", info.identifier);
  CHECK_CALL(verify_chain(info.type, 1, DECL_BASE));
  ASSERT(strstr(info.type->data.base.name, "double") != NULL);
  ASSERT(strstr(info.type->data.base.name, "_Complex") != NULL);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_atomic_qualifier_on_ptr(void) { /* int * _Atomic ap */
  const char *code = cdd_test_mut_str("int * _Atomic ap");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("ap", info.identifier);
  CHECK_CALL(verify_chain(info.type, 2, DECL_PTR, DECL_BASE));

  ASSERT(info.type->data.ptr.qualifiers != NULL);
  ASSERT(strstr(info.type->data.ptr.qualifiers, "_Atomic") != NULL);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_parse_atomic_qualifier_on_base(void) { /* _Atomic int x */
  const char *code = cdd_test_mut_str("_Atomic int x");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("x", info.identifier);
  CHECK_CALL(verify_chain(info.type, 1, DECL_BASE));
  /* Since it's not on a pointer, it remains in base string */
  ASSERT(strstr(info.type->data.base.name, "_Atomic") != NULL);
  ASSERT(strstr(info.type->data.base.name, "int") != NULL);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/* --- Abstract Declarator Tests --- */

/**
 * @brief Performs corresponding declarator parser test.
 * @return Test or helper result.
 */
TEST test_abstract_atomic_ptr(void) { /* _Atomic(int) * */
  const char *code = cdd_test_mut_str("_Atomic(int) *");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(NULL, info.identifier);
  CHECK_CALL(verify_chain(info.type, 2, DECL_PTR, DECL_BASE));
  ASSERT_STR_EQ("_Atomic(int)", info.type->inner->data.base.name);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_parse_func_ptr.
 * @return Greatest test result.
 */
TEST test_parse_func_ptr(void) {
  const char *code = cdd_test_mut_str("int (*func)(void)");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("func", info.identifier);
  CHECK_CALL(verify_chain(info.type, 3, DECL_PTR, DECL_FUNC, DECL_BASE));

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_parse_func_array.
 * @return Greatest test result.
 */
TEST test_parse_func_array(void) {
  const char *code = cdd_test_mut_str("int (*a[5])(void)");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ("a", info.identifier);
  CHECK_CALL(
      verify_chain(info.type, 4, DECL_ARRAY, DECL_PTR, DECL_FUNC, DECL_BASE));

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_abstract_func_ptr.
 * @return Greatest test result.
 */
TEST test_abstract_func_ptr(void) {
  const char *code = cdd_test_mut_str("int (*)(void)");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(NULL, info.identifier);
  CHECK_CALL(verify_chain(info.type, 3, DECL_PTR, DECL_FUNC, DECL_BASE));

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_abstract_array.
 * @return Greatest test result.
 */
TEST test_abstract_array(void) {
  const char *code = cdd_test_mut_str("int[5]");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  ASSERT_EQ(NULL, info.identifier);
  CHECK_CALL(verify_chain(info.type, 2, DECL_ARRAY, DECL_BASE));

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_parse_decl_errors.
 * @return Greatest test result.
 */
TEST test_parse_decl_errors(void) {
  struct DeclInfo info;
  struct TokenList *tl = setup_tokens("int x");

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, parse_declaration(NULL, 0, 0, &info));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            parse_declaration(tl, 0, tl->size, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, decl_info_init(NULL));

  g_cdd_last_alloc_err = free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_add_type_node_nulls.
 * @return Greatest test result.
 */
TEST test_add_type_node_nulls(void) {
  struct DeclInfo info;
  struct DeclType *tail = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, decl_info_init(&info));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, add_type_node(&info, &tail, NULL));
  PASS();
}

/**
 * @brief Unit test test_parse_declarator_oom.
 * @return Greatest test result.
 */
TEST test_parse_declarator_oom(void) {
  const char *code = cdd_test_mut_str("int * const volatile p[10](void)");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int i, rc;

  for (i = 1; i <= 10; ++i) {
    g_cdd_alloc_fail = i;
    rc = parse_declaration(tl, 0, tl->size, &info);
    reset_decl_mocks();

    if (rc == 0) {
      g_cdd_last_alloc_err = decl_info_free(&info);
      break; /* Reached success */
    } else {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
  }

  g_cdd_last_alloc_err = free_token_list(tl);
  PASS();
}

/**
 * @brief Unit test test_parse_declarator_more_edge_cases.
 * @return Greatest test result.
 */
TEST test_parse_declarator_more_edge_cases(void) {
  struct TokenList *tl;
  struct DeclInfo info;
  int rc = 0;
  int is_group;

  tl = setup_tokens("enum { A, B } x");
  rc = parse_declaration(tl, 0, tl->size, &info);
  rc += 0;
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("struct MyStruct { int a; } x");
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("(*)");
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            is_grouping_paren(tl, 0, tl->size, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_group));
  ASSERT_EQ(1, is_group);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("enum { A, B } *");
  rc = parse_declaration(tl, 0, tl->size, &info);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("enum Name { A, B } *");
  rc = parse_declaration(tl, 0, tl->size, &info);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("struct { int a; } *");
  rc = parse_declaration(tl, 0, tl->size, &info);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("_Atomic(int) *");
  rc = parse_declaration(tl, 0, tl->size, &info);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("(int)");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_group));
  ASSERT_EQ(0, is_group);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("()");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_group));
  ASSERT_EQ(0, is_group);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("((int))");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_group));
  ASSERT_EQ(1, is_group);
  g_cdd_last_alloc_err = free_token_list(tl);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, is_grouping_paren(tl, 0, 0, NULL));
  g_cdd_last_alloc_err = decl_info_free(NULL);

  tl = setup_tokens("int (*)(int)");
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("int (*( *x() )())()");
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  PASS();
}

/**
 * @brief Unit test test_parse_declarator_empty_array.
 * @return Greatest test result.
 */
TEST test_parse_declarator_empty_array(void) {
  const char *code = cdd_test_mut_str("int x[]");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);

  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  PASS();
}

/**
 * @brief Unit test test_parse_declarator_just_x.
 * @return Greatest test result.
 */
TEST test_parse_declarator_just_x(void) {
  const char *code = cdd_test_mut_str("x");
  struct TokenList *tl = setup_tokens(code);
  struct DeclInfo info;
  int rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);
  ASSERT(info.type != NULL);
  ASSERT_STR_EQ("int", info.type->data.base.name);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  PASS();
}

/**
 * @brief Unit test test_parse_declarator_edge_cases.
 * @return Greatest test result.
 */
TEST test_parse_declarator_edge_cases(void) {
  struct TokenList *tl;
  struct DeclInfo info;
  int rc = 0;

  /* No explicit base type (implicit int) */
  tl = setup_tokens("*p");
  rc = parse_declaration(tl, 0, tl->size, &info);
  rc += 0;
  ASSERT_EQ(0, rc);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* Abstract declarator pointer */
  tl = setup_tokens("*");
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(NULL, info.identifier);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* Empty tokens -> Parses as implicit abstract int */
  tl = setup_tokens("");
  rc = parse_declaration(tl, 0, tl->size, &info);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(info.type != NULL);
  ASSERT(info.type->kind == DECL_BASE);
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  PASS();
}

/**
 * @brief Unit test test_parse_declarator_uncovered.
 * @return Greatest test result.
 */
TEST test_parse_declarator_uncovered(void) {
  struct TokenList *tl = setup_tokens("(");
  int is_grouping = 0;
  struct DeclInfo info;

  /* is_grouping_paren: i >= limit */
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_grouping));
  ASSERT_EQ(0, is_grouping);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* skip_group: limit reached */
  tl = setup_tokens("(");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* typeof with unmatched paren */
  tl = setup_tokens("typeof");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  tl = setup_tokens("struct");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  tl = setup_tokens("typeof((x))");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  tl = setup_tokens("struct { struct { int a; } b; }");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);
  tl = setup_tokens("typeof( x");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* struct body skip edge case */
  tl = setup_tokens("struct { x");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* skip_ws_back hit limit and is space */
  tl = setup_tokens(" x");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  /* pivot best_pivot logic edge case */
  tl = setup_tokens("void ((x))");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("void ((x)())");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, tl->size, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, decl_info_init(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, parse_declaration(NULL, 0, 0, &info));

  tl = setup_tokens("");
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, parse_declaration(tl, 0, 0, NULL));
  g_cdd_last_alloc_err = free_token_list(tl);

  PASS();
}

/**
 * @brief Unit test test_parse_declarator_uncovered_2.
 * @return Greatest test result.
 */
TEST test_parse_declarator_uncovered_2(void) {
  struct DeclInfo info;
  struct TokenList *tl;
  int is_grouping = 0;

  g_cdd_last_alloc_err = decl_info_init(&info);
  tl = setup_tokens("/* a */ /* b */");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, 2, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("(^)");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_grouping));
  ASSERT_EQ(1, is_grouping);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("([])");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_grouping));
  ASSERT_EQ(1, is_grouping);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("()");
  ASSERT_EQ(CDD_C_SUCCESS, is_grouping_paren(tl, 0, tl->size, &is_grouping));
  ASSERT_EQ(0, is_grouping);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("union U");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, 2, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  tl = setup_tokens("enum E");
  ASSERT_EQ(CDD_C_SUCCESS, parse_declaration(tl, 0, 2, &info));
  g_cdd_last_alloc_err = decl_info_free(&info);
  g_cdd_last_alloc_err = free_token_list(tl);

  PASS();
}

/**
 * @brief Executes the declarator_parser_suite test suite.
 */
SUITE(declarator_parser_suite) {
#if defined(_MSC_VER) && _MSC_VER <= 1400
  /* skipped on old msvc */
#else

  RUN_TEST(test_parse_basic_int);
  RUN_TEST(test_parse_ptr);
  RUN_TEST(test_parse_pointer_qualifiers);
  RUN_TEST(test_parse_atomic_specifier);
  RUN_TEST(test_parse_complex_specifier);
  RUN_TEST(test_parse_atomic_qualifier_on_ptr);
  RUN_TEST(test_parse_atomic_qualifier_on_base);
  RUN_TEST(test_abstract_atomic_ptr);
  RUN_TEST(test_parse_func_ptr);
  RUN_TEST(test_parse_func_array);
  RUN_TEST(test_abstract_func_ptr);
  RUN_TEST(test_abstract_array);
  RUN_TEST(test_parse_decl_errors);
  RUN_TEST(test_add_type_node_nulls);
  RUN_TEST(test_parse_declarator_oom);
  RUN_TEST(test_parse_declarator_edge_cases);
  RUN_TEST(test_parse_declarator_more_edge_cases);
  RUN_TEST(test_parse_declarator_empty_array);
  RUN_TEST(test_parse_declarator_just_x);
  RUN_TEST(test_parse_declarator_uncovered);
  RUN_TEST(test_parse_declarator_uncovered_2);
#endif
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_DECLARATOR_PARSER_H */
