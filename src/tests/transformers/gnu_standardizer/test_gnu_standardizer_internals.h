/**
 * @file test_gnu_standardizer_internals.h
 * @brief Tests for gnu_standardizer helper functions.
 */

#ifndef TEST_GNU_STANDARDIZER_INTERNALS_H
#define TEST_GNU_STANDARDIZER_INTERNALS_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_parser.h"
#include "../../../transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <greatest.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Test definition g_gnu_alloc_fail. */
extern C_CDD_EXPORT volatile int g_gnu_alloc_fail;
/** @brief Test definition g_gnu_replace_fail. */
extern C_CDD_EXPORT volatile int g_gnu_replace_fail;
/** @brief Test definition g_gnu_bld_fail. */
extern C_CDD_EXPORT volatile int g_gnu_bld_fail;
/** @brief Test definition g_gnu_malloc_fail. */
extern C_CDD_EXPORT volatile int g_gnu_malloc_fail;
/** @brief Test definition g_gnu_find_fail. */
extern C_CDD_EXPORT volatile int g_gnu_find_fail;
/** @brief Fault-injection countdown for general allocations. */
extern C_CDD_EXPORT int g_cdd_alloc_fail;
/** @brief Fault-injection countdown for CST reallocations. */
extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
/** @brief Fault-injection countdown for CST token allocations. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_token_fail;

/**
 * @brief Unit test test_gnu_pool_string_safe.
 * @return Greatest test result.
 */
TEST test_gnu_pool_string_safe(void) {
  cdd_cst_tree_t tree;
  const char *pooled = NULL;
  cdd_c_error_t rc = 0;
  size_t i;
  char buf[32];

  memset(&tree, 0, sizeof(tree));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe(NULL, "test", &pooled));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe(&tree, NULL, &pooled));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe(&tree, "test", NULL));

  /* Test fail mocks */
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_pool_string_safe(&tree, "fail1", &pooled));
  g_cdd_alloc_fail = 0;
  g_cdd_cst_realloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_pool_string_safe(&tree, "fail4", &pooled));
  g_cdd_cst_realloc_fail = 0;

  rc = cdd_pool_string_safe(&tree, "first", &pooled);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_STR_EQ("first", pooled);
  ASSERT_EQ(1, tree.num_strings);

  /* Force pool expansion */
  for (i = 0; i < 40; i++) {
    buf[0] = 'a';
    buf[1] = (char)('0' + (i % 10));
    buf[2] = '\0';
    rc = cdd_pool_string_safe(&tree, buf, &pooled);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
  }
  ASSERT(tree.string_capacity >= 41);

  for (i = 0; i < tree.num_strings; i++) {
    free(tree.string_pool[i]);
  }
  free(tree.string_pool);
  PASS();
}

/**
 * @brief Unit test test_gnu_pool_string_safe_len.
 * @return Greatest test result.
 */
TEST test_gnu_pool_string_safe_len(void) {
  cdd_cst_tree_t tree;
  const char *pooled = NULL;
  cdd_c_error_t rc = 0;
  size_t i;
  char buf[32];

  memset(&tree, 0, sizeof(tree));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe_len(NULL, "test", 4, &pooled));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe_len(&tree, NULL, 4, &pooled));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_pool_string_safe_len(&tree, "test", 4, NULL));

  /* Test fail mocks */
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_pool_string_safe_len(&tree, "fail2", 5, &pooled));
  g_cdd_alloc_fail = 0;
  g_cdd_cst_realloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_pool_string_safe_len(&tree, "fail5", 5, &pooled));
  g_cdd_cst_realloc_fail = 0;

  rc = cdd_pool_string_safe_len(&tree, "hello world", 5, &pooled);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_STR_EQ("hello", pooled);
  ASSERT_EQ(1, tree.num_strings);

  /* Force pool expansion */
  for (i = 0; i < 40; i++) {
    buf[0] = 'b';
    buf[1] = (char)('0' + (i % 10));
    buf[2] = '\0';
    rc = cdd_pool_string_safe_len(&tree, buf, 2, &pooled);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
  }
  ASSERT(tree.string_capacity >= 41);

  for (i = 0; i < tree.num_strings; i++) {
    free(tree.string_pool[i]);
  }
  free(tree.string_pool);
  PASS();
}

/**
 * @brief Unit test test_gnu_append_int.
 * @return Greatest test result.
 */
TEST test_gnu_append_int(void) {
  char buf[64];
  char *out_p = NULL;
  cdd_c_error_t rc = 0;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_append_int(NULL, 0, &out_p));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_append_int(buf, 0, NULL));

  rc = cdd_append_int(buf, 0, &out_p);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_STR_EQ("0", buf);
  ASSERT_EQ(buf + 1, out_p);

  rc = cdd_append_int(buf, 42, &out_p);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_STR_EQ("42", buf);
  ASSERT_EQ(buf + 2, out_p);

  rc = cdd_append_int(buf, -999, &out_p);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_STR_EQ("-999", buf);
  ASSERT_EQ(buf + 4, out_p);
  PASS();
}

/**
 * @brief Unit test test_gnu_parse_128_literal.
 * @return Greatest test result.
 */
TEST test_gnu_parse_128_literal(void) {
  uint64_t high = 0;
  uint64_t low = 0;
  cdd_c_error_t rc = 0;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_128_literal(NULL, 5, &high, &low));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_128_literal("123", 3, NULL, &low));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_128_literal("123", 3, &high, NULL));

  rc = cdd_parse_128_literal("12345ULL", 8, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, high);
  ASSERT_EQ(12345, low);

  /* Digit < '0' suffix */
  rc = cdd_parse_128_literal("123+4", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(123, low);

  /* Digit > '9' suffix */
  rc = cdd_parse_128_literal("123:4", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(123, low);

  /* Very large number exceeding 64 bits */
  rc = cdd_parse_128_literal("18446744073709551616", 20, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, high);
  ASSERT_EQ(0, low);
  PASS();
}

/**
 * @brief Unit test test_gnu_parse_hex_128_literal.
 * @return Greatest test result.
 */
TEST test_gnu_parse_hex_128_literal(void) {
  uint64_t high = 0;
  uint64_t low = 0;
  cdd_c_error_t rc = 0;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_hex_128_literal(NULL, 5, &high, &low));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_hex_128_literal("0x123", 5, NULL, &low));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_parse_hex_128_literal("0x123", 5, &high, NULL));

  rc = cdd_parse_hex_128_literal("0xaA09z", 7, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, high);
  ASSERT_EQ(0xAA09, low);

  rc = cdd_parse_hex_128_literal("0x123u", 6, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, high);
  ASSERT_EQ(0x123, low);

  rc = cdd_parse_hex_128_literal("0xABCDEFabcdef", 14, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ((((uint64_t)0xABCDEF) << 24) | (uint64_t)0xABCDEF, low);

  /* Branch tests: char < '0' */
  rc = cdd_parse_hex_128_literal("0x1/2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Branch tests: char > '9' and < 'A' */
  rc = cdd_parse_hex_128_literal("0x1:2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Branch tests: char == '@' */
  rc = cdd_parse_hex_128_literal("0x1@2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Branch tests: char > 'F' and < 'a' */
  rc = cdd_parse_hex_128_literal("0x1G2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Branch tests: char == '`' */
  rc = cdd_parse_hex_128_literal("0x1`2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Branch tests: char > 'f' */
  rc = cdd_parse_hex_128_literal("0x1g2", 5, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, low);

  /* Hex exceeding 64-bit */
  rc = cdd_parse_hex_128_literal("0x10000000000000000", 19, &high, &low);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(1, high);
  ASSERT_EQ(0, low);
  PASS();
}

/**
 * @brief Unit test test_gnu_infer_type.
 * @return Greatest test result.
 */
TEST test_gnu_infer_type(void) {
  const char *out_type = NULL;
  cdd_token_t tokens[4];

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_infer_type(NULL, 0, NULL));

  /* Empty token list defaults to int */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(NULL, 0, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Int keyword is already a type */
  memset(tokens, 0, sizeof(tokens));
  tokens[0].kind = CDD_TOKEN_KEYWORD_INT;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  /* Primitive identifier: char, float, double, void, union, enum, unsigned,
   * signed, long, short */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[0].start = (const uint8_t *)"char";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"float";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"double";
  tokens[0].length = 6;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"void";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"union";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"enum";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"unsigned";
  tokens[0].length = 8;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"signed";
  tokens[0].length = 6;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"long";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  tokens[0].start = (const uint8_t *)"short";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  /* Bitfield inference: obj.flag */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[0].start = (const uint8_t *)"obj";
  tokens[0].length = 3;
  tokens[1].kind = CDD_TOKEN_DOT;
  tokens[1].start = (const uint8_t *)".";
  tokens[1].length = 1;
  tokens[2].kind = CDD_TOKEN_IDENTIFIER;
  tokens[2].start = (const uint8_t *)"flag";
  tokens[2].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 3, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Bitfield inference: ptr->is_valid */
  tokens[1].kind = CDD_TOKEN_ARROW;
  tokens[2].start = (const uint8_t *)"is_valid";
  tokens[2].length = 8;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 3, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Bitfield inference: ptr->has_data */
  tokens[2].start = (const uint8_t *)"has_data";
  tokens[2].length = 8;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 3, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* String literal */
  tokens[0].kind = CDD_TOKEN_STRING;
  tokens[0].start = (const uint8_t *)"\"hello\"";
  tokens[0].length = 7;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("const char *", out_type);

  /* Number literal float */
  tokens[0].kind = CDD_TOKEN_NUMBER;
  tokens[0].start = (const uint8_t *)"1.5f";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("float", out_type);

  tokens[0].start = (const uint8_t *)"1.5F";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("float", out_type);

  /* Number literal double with p, P, e, E, L */
  tokens[0].start = (const uint8_t *)"2.5";
  tokens[0].length = 3;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  tokens[0].start = (const uint8_t *)"0x1p5";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  tokens[0].start = (const uint8_t *)"0x1P5";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  tokens[0].start = (const uint8_t *)"1e5";
  tokens[0].length = 3;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  tokens[0].start = (const uint8_t *)"1E5";
  tokens[0].length = 3;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  tokens[0].start = (const uint8_t *)"1.5L";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("double", out_type);

  /* Number literal unsigned long */
  tokens[0].start = (const uint8_t *)"123ul";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned long", out_type);

  tokens[0].start = (const uint8_t *)"123UL";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned long", out_type);

  tokens[0].start = (const uint8_t *)"123uL";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned long", out_type);

  tokens[0].start = (const uint8_t *)"123Ul";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned long", out_type);

  /* Number literal unsigned int */
  tokens[0].start = (const uint8_t *)"123u";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned int", out_type);

  tokens[0].start = (const uint8_t *)"123U";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("unsigned int", out_type);

  /* Number literal long */
  tokens[0].start = (const uint8_t *)"123l";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("long", out_type);

  tokens[0].start = (const uint8_t *)"123L";
  tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("long", out_type);

  /* Number literal int */
  tokens[0].start = (const uint8_t *)"123";
  tokens[0].length = 3;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Char literal */
  tokens[0].kind = CDD_TOKEN_CHAR;
  tokens[0].start = (const uint8_t *)"'a'";
  tokens[0].length = 3;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Fallback */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[0].start = (const uint8_t *)"some_var";
  tokens[0].length = 8;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Extra branch coverage: num_tokens == 0 with non-null tokens */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 0, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Struct keyword */
  tokens[0].kind = CDD_TOKEN_KEYWORD_STRUCT;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_EQ(NULL, out_type);

  /* Length 6 identifier not 'signed' or 'double' */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[0].start = (const uint8_t *)"foobar";
  tokens[0].length = 6;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Length 5 identifier not 'short', 'float', 'union' */
  tokens[0].start = (const uint8_t *)"dummy";
  tokens[0].length = 5;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 1, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* Arrow bitfield with non-matching identifier */
  tokens[0].start = (const uint8_t *)"ptr";
  tokens[0].length = 3;
  tokens[1].kind = CDD_TOKEN_ARROW;
  tokens[2].kind = CDD_TOKEN_IDENTIFIER;
  tokens[2].start = (const uint8_t *)"other_field";
  tokens[2].length = 11;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 3, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* 3 tokens where middle is PLUS (so DOT is false and ARROW is false) */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[1].kind = CDD_TOKEN_PLUS;
  tokens[2].kind = CDD_TOKEN_IDENTIFIER;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 3, &out_type));
  ASSERT_STR_EQ("int", out_type);

  /* 2 tokens so num_tokens == 1 is false for string and number */
  tokens[0].kind = CDD_TOKEN_IDENTIFIER;
  tokens[1].kind = CDD_TOKEN_IDENTIFIER;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tokens, 2, &out_type));
  ASSERT_STR_EQ("int", out_type);

  PASS();
}

/**
 * @brief Macro tok1.
 */
#define tok1 toks_arr[0]
/**
 * @brief Macro tok2.
 */
#define tok2 toks_arr[1]

/**
 * @brief Unit test test_gnu_asm_and_visitors.
 * @return Greatest test result.
 */
TEST test_gnu_asm_and_visitors(void) {
  struct tramp_ctx tctx;
  cdd_cst_node_t node;
  cdd_cst_child_t children[2];
  cdd_token_t toks_arr[5];
  memset(toks_arr, 0, sizeof(toks_arr));

  /* Test cdd_asm_visitor */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_asm_visitor(NULL, NULL));

  /* Test cdd_magic_visitor with length 19 dummy identifier */
  {
    struct magic_ctx mctx;
    cdd_cst_tree_t mtree;
    cdd_cst_node_t mnode;
    cdd_cst_child_t mch;
    cdd_token_t mtok;
    memset(&mctx, 0, sizeof(mctx));
    memset(&mtree, 0, sizeof(mtree));
    memset(&mnode, 0, sizeof(mnode));
    memset(&mch, 0, sizeof(mch));
    memset(&mtok, 0, sizeof(mtok));
    mtok.kind = CDD_TOKEN_IDENTIFIER;
    mtok.start = (const uint8_t *)"dummy_identifier_19";
    mtok.length = 19;
    mch.kind = CDD_CST_CHILD_TOKEN;
    mch.val.token = &mtok;
    mnode.num_children = 1;
    mnode.children = &mch;
    mctx.tree = &mtree;
    mctx.func_name = (const uint8_t *)"f";
    mctx.func_len = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_magic_visitor(&mnode, &mctx));

    /* Test cdd_magic_visitor failure with g_gnu_malloc_fail */
    mtok.start = (const uint8_t *)"__FUNCTION__";
    mtok.length = 12;
    g_gnu_malloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_magic_visitor(&mnode, &mctx));
    g_gnu_malloc_fail = 0;

    g_cdd_cst_alloc_token_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_magic_visitor(&mnode, &mctx));
    g_cdd_cst_alloc_token_fail = 0;
    {
      size_t mi;
      for (mi = 0; mi < mtree.num_strings; mi++) {
        free(mtree.string_pool[mi]);
      }
      free(mtree.string_pool);
      for (mi = 0; mi < mtree.num_synthesized; mi++) {
        free(mtree.synthesized_tokens[mi]);
      }
      free(mtree.synthesized_tokens);
    }
  }

  memset(&node, 0, sizeof(node));
  node.kind = CDD_CST_ASM_STATEMENT;
  node.num_children = 2;
  node.children = children;

  memset(&tok1, 0, sizeof(tok1));
  tok1.kind = CDD_TOKEN_STRING;
  tok1.start = (const uint8_t *)"\"r\"";
  tok1.length = 3;

  memset(&tok2, 0, sizeof(tok2));
  tok2.kind = CDD_TOKEN_IDENTIFIER;
  tok2.start = (const uint8_t *)"my_sym";
  tok2.length = 6;

  children[0].kind = CDD_CST_CHILD_TOKEN;
  children[0].val.token = &tok1;
  children[1].kind = CDD_CST_CHILD_TOKEN;
  children[1].val.token = &tok2;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_asm_visitor(&node, NULL));

  /* Test cdd_tramp_visitor */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_tramp_visitor(NULL, NULL));
  memset(&tctx, 0, sizeof(tctx));
  tctx.is_tramp = 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_tramp_visitor(NULL, &tctx));
  tctx.is_tramp = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_tramp_visitor(NULL, &tctx));

  /* Trampoline visitor matching name without LPAREN */
  tctx.name = (const uint8_t *)"my_sym";
  tctx.length = 6;
  tok2.length = 6;
  toks_arr[2].length = 1;
  toks_arr[2].kind = CDD_TOKEN_IDENTIFIER;
  ASSERT_EQ(CDD_C_ERROR_UNKNOWN, cdd_tramp_visitor(&node, &tctx));
  ASSERT_EQ(1, tctx.is_tramp);

  /* Trampoline visitor matching name when node == tctx.func_node */
  tctx.is_tramp = 0;
  tctx.func_node = &node;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_tramp_visitor(&node, &tctx));
  ASSERT_EQ(0, tctx.is_tramp);
  tctx.func_node = NULL;

  /* Trampoline visitor when followed by empty token and LPAREN */
  {
    cdd_token_t toks[3];
    cdd_cst_child_t ch_call[3];
    cdd_cst_node_t node_call;

    memset(toks, 0, sizeof(toks));
    toks[0].kind = CDD_TOKEN_IDENTIFIER;
    toks[0].start = (const uint8_t *)"my_sym";
    toks[0].length = 6;

    toks[1].length = 0;

    toks[2].kind = CDD_TOKEN_LPAREN;
    toks[2].length = 1;
    toks[2].start = (const uint8_t *)"(";

    memset(&node_call, 0, sizeof(node_call));
    node_call.num_children = 3;
    node_call.children = ch_call;
    ch_call[0].kind = CDD_CST_CHILD_TOKEN;
    ch_call[0].val.token = &toks[0];
    ch_call[1].kind = CDD_CST_CHILD_TOKEN;
    ch_call[1].val.token = &toks[1];
    ch_call[2].kind = CDD_CST_CHILD_TOKEN;
    ch_call[2].val.token = &toks[2];

    tctx.is_tramp = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_tramp_visitor(&node_call, &tctx));
    ASSERT_EQ(0, tctx.is_tramp);
  }

  /* Magic visitor NULL checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_magic_visitor(NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_magic_visitor(&node, NULL));

  /* Magic visitor full transformation */
  {
    struct magic_ctx mctx;
    cdd_cst_tree_t mtree;
    cdd_token_t tok_func, tok_pretty, tok_c99;
    cdd_cst_child_t ch_magic[3];
    cdd_cst_node_t node_magic;

    memset(&mtree, 0, sizeof(mtree));
    memset(&mctx, 0, sizeof(mctx));
    mctx.tree = &mtree;
    mctx.func_name = (const uint8_t *)"test_fn";
    mctx.func_len = 7;

    memset(&tok_func, 0, sizeof(tok_func));
    tok_func.kind = CDD_TOKEN_IDENTIFIER;
    tok_func.start = (const uint8_t *)"__FUNCTION__";
    tok_func.length = 12;

    memset(&tok_pretty, 0, sizeof(tok_pretty));
    tok_pretty.kind = CDD_TOKEN_IDENTIFIER;
    tok_pretty.start = (const uint8_t *)"__PRETTY_FUNCTION__";
    tok_pretty.length = 19;

    memset(&tok_c99, 0, sizeof(tok_c99));
    tok_c99.kind = CDD_TOKEN_IDENTIFIER;
    tok_c99.start = (const uint8_t *)"__func__";
    tok_c99.length = 8;

    memset(&node_magic, 0, sizeof(node_magic));
    node_magic.num_children = 3;
    node_magic.children = ch_magic;
    ch_magic[0].kind = CDD_CST_CHILD_TOKEN;
    ch_magic[0].val.token = &tok_func;
    ch_magic[1].kind = CDD_CST_CHILD_TOKEN;
    ch_magic[1].val.token = &tok_pretty;
    ch_magic[2].kind = CDD_CST_CHILD_TOKEN;
    ch_magic[2].val.token = &tok_c99;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_magic_visitor(&node_magic, &mctx));

    {
      size_t mi;
      for (mi = 0; mi < mtree.num_strings; mi++) {
        free(mtree.string_pool[mi]);
      }
      free(mtree.string_pool);
      mtree.string_pool = NULL;
      mtree.num_strings = 0;
      mtree.string_capacity = 0;
      for (mi = 0; mi < mtree.num_synthesized; mi++) {
        free(mtree.synthesized_tokens[mi]);
      }
      free(mtree.synthesized_tokens);
      mtree.synthesized_tokens = NULL;
      mtree.num_synthesized = 0;
      mtree.synthesized_capacity = 0;
    }

    /* Magic visitor fail mock (pooled == NULL) */
    {
      cdd_cst_node_t node_err;
      cdd_cst_child_t ch_err;
      cdd_token_t tok_err;

      memset(&tok_err, 0, sizeof(tok_err));
      tok_err.kind = CDD_TOKEN_IDENTIFIER;
      tok_err.start = (const uint8_t *)"__func__";
      tok_err.length = 8;

      memset(&node_err, 0, sizeof(node_err));
      node_err.num_children = 1;
      node_err.children = &ch_err;
      ch_err.kind = CDD_CST_CHILD_TOKEN;
      ch_err.val.token = &tok_err;

      g_cdd_alloc_fail = 2;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_magic_visitor(&node_err, &mctx));
      g_cdd_alloc_fail = 0;
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_ranges_complete_coverage.
 * @return Greatest test result.
 */
TEST test_gnu_ranges_complete_coverage(void) {
  static const char *const k_range_srcs[] = {
      "int f(int x) {\n"
      "  switch (x) {\n"
      "  case '\\f' ... '\\r': return 1;\n"
      "  case '\\e' ... '\\E': return 2;\n"
      "  case '\\'' ... '\\\\': return 3;\n"
      "  case '\\\"' ... '\\?': return 4;\n"
      "  case '\\a' ... '\\b': return 5;\n"
      "  case '\\v' ... '\\v': return 6;\n"
      "  case '\\0' ... '\\t': return 7;\n"
      "  case '\\n' ... '\\n': return 8;\n"
      "  default: return 0;\n"
      "  }\n"
      "}\n",
      "int f2(int x) {\n"
      "  switch (x) {\n"
      "  case '\\x0a' ... '\\x0F': return 1;\n"
      "  case '\\x1A' ... '\\x1f': return 2;\n"
      "  case '\\xz' ... 'z': return 3;\n"
      "  case '\\q' ... 'r': return 4;\n"
      "  case '\\007' ... '\\012': return 5;\n"
      "  case L'a' ... L'c': return 6;\n"
      "  case '' ... 'a': return 7;\n"
      "  case '\\x01' ... '\\x03': return 8;\n"
      "  }\n"
      "  return 0;\n"
      "}\n",
      "enum ER { ER_A = 1, ER_B = 3 };\n"
      "int f3(int x) {\n"
      "  int arr1[16] = { [ER_A ... ER_B] = (1 + 2), [0 ... 1] = {1} };\n"
      "  int arr2[16] = { ['a' - 95 ... 'c' - 95] = arr1[0], [0 ... 5000] = 1 "
      "};\n"
      "  int arr3[4] = { [0 ... 1] = , };\n"
      "  return arr1[0] + arr2[0] + arr3[0] + x;\n"
      "}\n",
      "enum ER2 { ER2_A = 1, ER2_B = 3 };\n"
      "int f4(int x) {\n"
      "  switch (x) {\n"
      "  case 0b001 ... 0B100: return 0;\n"
      "  case 0b12 ... 5: return 1;\n"
      "  case 010 ... 012: return 2;\n"
      "  case 0x20 ... 0X22: return 3;\n"
      "  case 1'0 ... 1'2: return 4;\n"
      "  case -'b' ... -'a': return 5;\n"
      "  case +100 ... +102: return 6;\n"
      "  case 0 ... 5000: return 7;\n"
      "  case ER2_A ... ER2_B: return 8;\n"
      "  case -ER2_B ... -ER2_A: return 9;\n"
      "  case NO_SUCH_ENUM ... 2: return 10;\n"
      "  }\n"
      "  return 0;\n"
      "}\n"};
  size_t si;
  int fi;
  cdd_transform_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));

  for (si = 0; si < sizeof(k_range_srcs) / sizeof(k_range_srcs[0]); si++) {
    cdd_cst_tree_t *tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  for (si = 2; si < 4; si++) {
    for (fi = 1; fi <= 20; fi++) {
      cdd_cst_tree_t *tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_gnu_malloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_malloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_gnu_replace_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_replace_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_cdd_alloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_cdd_cst_alloc_token_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_cdd_cst_realloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_realloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_range_srcs[si]), &tree));
      g_cdd_cst_alloc_node_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_alloc_node_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    }
  }
  {
    cdd_cst_tree_t *tree = NULL;
    size_t ti;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "int fb(int x) { switch(x) { case 'a' ... 'b': "
                                "return 1; } return 0; }\n"),
                            &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_CHAR) {
        tree->base_tokens->tokens[ti].start = (const uint8_t *)"'\\'";
        tree->base_tokens->tokens[ti].length = 3;
        break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  PASS();
}

/**
 * @brief Tests error percolation branches in gnu_standardizer_helpers.c.
 * @return Greatest test result.
 */
TEST test_gnu_helpers_error_percolation(void) {
#ifdef CDD_BUILD_TESTS
  /* 1. cdd_magic_visitor -> cdd_cst_replace_token_child failure */
  {
    cdd_cst_tree_t *tree = NULL;
    struct magic_ctx mctx;
    cdd_cst_node_t mnode;
    cdd_cst_child_t mch;
    cdd_token_t mtok;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
    memset(&mctx, 0, sizeof(mctx));
    memset(&mnode, 0, sizeof(mnode));
    memset(&mch, 0, sizeof(mch));
    memset(&mtok, 0, sizeof(mtok));
    mtok.kind = CDD_TOKEN_IDENTIFIER;
    mtok.start = (const uint8_t *)"__func__";
    mtok.length = 8;
    mch.kind = CDD_CST_CHILD_TOKEN;
    mch.val.token = &mtok;
    mnode.num_children = 1;
    mnode.children = &mch;
    mctx.tree = tree;
    mctx.func_name = (const uint8_t *)"fn";
    mctx.func_len = 2;
    CDD_STEP_FAIL_BEGIN(1);
    ASSERT_EQ(CDD_C_ERROR_UNKNOWN, cdd_magic_visitor(&mnode, &mctx));
    CDD_STEP_FAIL_BEGIN(0);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* 2. cdd_infer_type -> cdd_cst_eval_tokens_type OOM (>64 tokens) */
  {
    cdd_token_t big_toks[65];
    const char *inferred = NULL;
    size_t i;
    memset(big_toks, 0, sizeof(big_toks));
    for (i = 0; i < 65; i++) {
      big_toks[i].kind = CDD_TOKEN_PLUS;
      big_toks[i].start = (const uint8_t *)"+";
      big_toks[i].length = 1;
    }
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_infer_type(big_toks, 65, &inferred));
    g_cdd_alloc_fail = 0;
    ASSERT_STR_EQ("int", inferred);
  }

  /* 3. cdd_eval_expr_type_scoped -> cdd_cst_scope_find_for_node failure */
  {
    struct gnu_standardizer_ctx_t gctx;
    cdd_cst_scope_env_t *env = NULL;
    cdd_cst_node_t dummy_node;
    cdd_token_t tok;
    char eval_buf[32];
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_init(&env));
    memset(&gctx, 0, sizeof(gctx));
    memset(&dummy_node, 0, sizeof(dummy_node));
    memset(&tok, 0, sizeof(tok));
    tok.kind = CDD_TOKEN_NUMBER;
    tok.start = (const uint8_t *)"1";
    tok.length = 1;
    gctx.sem_env = env;
    CDD_STEP_FAIL_BEGIN(1);
    ASSERT_EQ(CDD_C_ERROR_UNKNOWN,
              cdd_eval_expr_type_scoped(&gctx, &dummy_node, &tok, 1, 0,
                                        eval_buf, sizeof(eval_buf), NULL));
    CDD_STEP_FAIL_BEGIN(0);
    g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
  }

  /* 4. gnu_standardizer_ranges.c step fail sweep */
  {
    const char *rsrc =
        "enum E { A = 1, B = 2 }; int fr(int x) { switch(x) { case A ... B: "
        "case 'a' ... 'b': case 1 ... 2: case 0b01 ... 0b10: return 1; } "
        "{ int a[4] = { [0 ... 1] = 5 }; return a[0]; } }\n";
    int step;
    for (step = 1; step <= 200; ++step) {
      cdd_cst_tree_t *tree = NULL;
      struct gnu_standardizer_ctx_t gctx;
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(rsrc), &tree));
      memset(&gctx, 0, sizeof(gctx));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info(tree, &gctx.sem_env));
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = gnu_standardize_ranges_ctx(tree, &gctx);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      g_cdd_last_alloc_err = cdd_cst_scope_env_free(gctx.sem_env);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Executes the transformer_gnu_standardizer_internals_suite test suite.
 */
SUITE(transformer_gnu_standardizer_internals_suite) {
  RUN_TEST(test_gnu_pool_string_safe);
  RUN_TEST(test_gnu_pool_string_safe_len);
  RUN_TEST(test_gnu_append_int);
  RUN_TEST(test_gnu_parse_128_literal);
  RUN_TEST(test_gnu_parse_hex_128_literal);
  RUN_TEST(test_gnu_infer_type);
  RUN_TEST(test_gnu_asm_and_visitors);
  RUN_TEST(test_gnu_ranges_complete_coverage);
  RUN_TEST(test_gnu_helpers_error_percolation);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNU_STANDARDIZER_INTERNALS_H */
#undef tok1
#undef tok2
