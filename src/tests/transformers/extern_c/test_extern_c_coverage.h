/**
 * @file test_extern_c_coverage.h
 * @brief Extra branch and edge case unit tests for extern C transformer.
 *
 * @author Samuel Marks
 */

#ifndef TEST_CDD_TRANSFORM_EXTERN_C_COVERAGE_H
#define TEST_CDD_TRANSFORM_EXTERN_C_COVERAGE_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <string.h>
#include <stdlib.h>
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/emit/cdd_cst_emit.h"
#include "c_str_span.h"
/* clang-format on */

extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
extern C_CDD_EXPORT int g_cdd_cst_alloc_token_fail;
extern C_CDD_EXPORT int g_cdd_query_err_fail;
extern C_CDD_EXPORT cdd_c_error_t
cdd_check_node_is_cpp_guard(cdd_cst_node_t *dir, int *out_is_cpp);
extern C_CDD_EXPORT cdd_c_error_t cdd_tree_has_decl(cdd_cst_node_t *node,
                                                    int *out_has_decl);

/**
 * @brief Unit test test_extern_c_late_include.
 * @return Greatest test result.
 */
TEST test_extern_c_late_include(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void func();\n#include "
                                      "<late.h>\nvoid func2();\n");
  char *out = NULL;
  int rc = 0;
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};
  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);
  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(0, rc);
  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);
  /* Should insert extern C at top, close it before late.h, and reopen it after
   */
  {
    char *func_pos = strstr(out, "void func();");
    ASSERT(func_pos != NULL);
    {
      char *close_pos = strstr(func_pos, "}");
      ASSERT(close_pos != NULL);
      {
        char *include_pos = strstr(close_pos, "#include <late.h>");
        ASSERT(include_pos != NULL);
        {
          char *reopen_pos = strstr(include_pos, "extern \"C\" {");
          ASSERT(reopen_pos != NULL);
          {
            char *func2_pos = strstr(reopen_pos, "void func2();");
            ASSERT(func2_pos != NULL);
            free(out);
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            g_fail_io_after = -1;
            PASS();
          }
        }
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_transform_extern_c_builder_fails.
 * @return Greatest test result.
 */
TEST test_cdd_transform_extern_c_builder_fails(void) {
  cdd_cst_tree_t *tree = NULL;
  int rc = 0;
  int i;
  const char *code = cdd_test_mut_str("void func();");
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};

  for (i = 1; i <= 15; i++) {
    rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
    ASSERT_EQ(0, rc);
    g_cdd_cst_alloc_token_fail = i;
    g_cdd_last_alloc_err = cdd_transform_extern_c(tree, &config);
    g_cdd_cst_alloc_token_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_extern_c_bot_node_insert_oom.
 * @return Greatest test result.
 */
TEST test_extern_c_bot_node_insert_oom(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void func();"); /* This has EOF */
  int rc = 0;
  cdd_token_t *eof_tok = NULL;
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  if (tree && tree->root) {
    /* Manually append an EOF token so insert_child_node_at is used */
    eof_tok = calloc(1, sizeof(cdd_token_t));
    if (eof_tok) {
      eof_tok->kind = CDD_TOKEN_EOF;

      {
        cdd_cst_child_t ch;
        ch.kind = CDD_CST_CHILD_TOKEN;
        ch.val.token = eof_tok;

        if (tree->root->num_children >= tree->root->capacity) {
          cdd_cst_child_t *new_arr =
              realloc(tree->root->children,
                      (tree->root->capacity + 2) * sizeof(cdd_cst_child_t));
          if (new_arr) {
            tree->root->children = new_arr;
            tree->root->capacity += 2;
          }
        }
        if (tree->root->num_children < tree->root->capacity) {
          tree->root->children[tree->root->num_children++] = ch;
        }
      }
    }
  }

  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  if (eof_tok)
    free(eof_tok);
  PASS();
}

/**
 * @brief Unit test test_extern_c_bot_node_append_oom.
 * @return Greatest test result.
 */
TEST test_extern_c_bot_node_append_oom(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void func();");
  int rc = 0;
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_extern_c_helper_fails.
 * @return Greatest test result.
 */
TEST test_cdd_transform_extern_c_helper_fails(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#ifdef __cplusplus\n#endif\n#include <stdio.h>\nint "
                     "main() { return 0; }\n";
  int rc = 0;
  cdd_transform_config_t config = {0};

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_NEQ(NULL, tree);
  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  PASS();
}

/**
 * @brief Unit test test_extern_c_top_node_oom.
 * @return Greatest test result.
 */
TEST test_extern_c_top_node_oom(void) {
#ifdef CDD_BUILD_TESTS
  const char *code = cdd_test_mut_str("int main() { return 0; }\n");
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};
  int i;
  for (i = 1; i < 80; i++) {
    cdd_cst_tree_t *tree = NULL;
    int rc = 0;
    rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
    ASSERT_EQ(0, rc);

    g_cdd_alloc_fail = i;
    rc = cdd_transform_extern_c(tree, &config);
    g_cdd_alloc_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
#endif
  PASS();
}

/**
 * @brief Unit test test_extern_c_extra_coverage2.
 * @return Greatest test result.
 */
TEST test_extern_c_extra_coverage2(void) {
  const char *code = "class MyClass { \n#ifdef __cplusplus\n#endif\n };\n"
                     "int main() { \n#ifdef __cplusplus\n#endif\n"
                     " int x; \n#ifdef __cplusplus\n#endif\n x = 5; "
                     " { \n#ifdef __cplusplus\n#endif\n } return 0; }\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config = {0};
  int rc = 0;
  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_extern_c_extra_coverage3.
 * @return Greatest test result.
 */
TEST test_extern_c_extra_coverage3(void) {
  const char *code = "#if 1\n#endif\n"
                     "#ifdef OTHER\n#endif\n"
                     "#include <stdio.h>\n"
                     "/* test */\n"
                     "int z;\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config = {0};
  int rc = 0;
  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_extern_c(tree, &config);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  {
    const char *code2 = cdd_test_mut_str("int main() { return 0; }\n");
    rc = cdd_cst_parse(az_span_create_from_str(code2), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    PASS();
  }
}

/**
 * @brief Unit test test_extern_c_extra_coverage4.
 * @return Greatest test result.
 */
TEST test_extern_c_extra_coverage4(void) {
  cdd_transform_config_t config = {0};
  int rc = 0;

  /* 1. Empty directive (num_children == 0) and directive with CHILD_NODE */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *dir1 = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *dir2 = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *subnode = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));

    root->kind = CDD_CST_TRANSLATION_UNIT;
    dir1->kind = CDD_CST_PREPROC_DIRECTIVE; /* num_children == 0 */
    dir2->kind = CDD_CST_PREPROC_DIRECTIVE;
    subnode->kind = CDD_CST_UNKNOWN;
    g_cdd_last_alloc_err = cdd_cst_append_child_node(
        dir2, subnode); /* children[0] is CHILD_NODE */

    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, dir1);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, dir2);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* 2. Directive with child[1] being CHILD_NODE, or non-identifier, or length
   * != 11, or identifier != __cplusplus */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *dir = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *subnode = calloc(1, sizeof(cdd_cst_node_t));
    cdd_token_t *tok_ifdef = calloc(1, sizeof(cdd_token_t));
    cdd_token_t *tok_num = calloc(1, sizeof(cdd_token_t));
    cdd_token_t *tok_ident10 = calloc(1, sizeof(cdd_token_t));
    cdd_token_t *tok_ident11_mismatch = calloc(1, sizeof(cdd_token_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));

    tok_ifdef->kind = CDD_TOKEN_PREPROC_IFDEF;
    tok_ifdef->start = (const uint8_t *)"#ifdef";
    tok_ifdef->length = 6;

    tok_num->kind = CDD_TOKEN_NUMBER;
    tok_num->start = (const uint8_t *)"123";
    tok_num->length = 3;

    tok_ident10->kind = CDD_TOKEN_IDENTIFIER;
    tok_ident10->start = (const uint8_t *)"abcdefghij";
    tok_ident10->length = 10;

    tok_ident11_mismatch->kind = CDD_TOKEN_IDENTIFIER;
    tok_ident11_mismatch->start = (const uint8_t *)"abcdefghijk";
    tok_ident11_mismatch->length = 11;

    root->kind = CDD_CST_TRANSLATION_UNIT;
    dir->kind = CDD_CST_PREPROC_DIRECTIVE;
    subnode->kind = CDD_CST_UNKNOWN;

    g_cdd_last_alloc_err = cdd_cst_append_child_token(dir, tok_ifdef);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(dir, subnode);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(dir, tok_num);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(dir, tok_ident10);
    g_cdd_last_alloc_err =
        cdd_cst_append_child_token(dir, tok_ident11_mismatch);

    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, dir);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    free(tok_ifdef);
    free(tok_num);
    free(tok_ident10);
    free(tok_ident11_mismatch);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  PASS();
}

/**
 * @brief Unit test test_extern_c_extra_coverage5.
 * @return Greatest test result.
 */
TEST test_extern_c_extra_coverage5(void) {
  cdd_transform_config_t config = {0};
  int rc = 0;

  /* 1. Late include OOMs */
  {
    cdd_cst_tree_t *tree = NULL;
    const char *code = "void func();\n#include <late.h>\nvoid func2();\n";
    int i;
    for (i = 1; i <= 80; i++) {
      rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      g_cdd_alloc_fail = i;
      rc = cdd_transform_extern_c(tree, &config);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    for (i = 1; i <= 80; i++) {
      rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      g_cdd_cst_realloc_fail = i;
      rc = cdd_transform_extern_c(tree, &config);
      g_cdd_cst_realloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  /* 2. bot_node insert fail via g_cdd_cst_realloc_fail */
  {
    int r_i;
    for (r_i = 1; r_i <= 15; r_i++) {
      cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
      cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
      cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));

      root->kind = CDD_CST_TRANSLATION_UNIT;
      decl->kind = CDD_CST_DECLARATION;
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
      tree->root = root;

      g_cdd_cst_realloc_fail = r_i;
      rc = cdd_transform_extern_c(tree, &config);
      g_cdd_cst_realloc_fail = 0;

      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
  }

  /* 3. Unknown child node with non-comment token */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *unk = calloc(1, sizeof(cdd_cst_node_t));
    cdd_token_t *tok = calloc(1, sizeof(cdd_token_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));

    tok->kind = CDD_TOKEN_IDENTIFIER;
    tok->start = (const uint8_t *)"x";
    tok->length = 1;

    root->kind = CDD_CST_TRANSLATION_UNIT;
    unk->kind = CDD_CST_UNKNOWN;
    g_cdd_last_alloc_err = cdd_cst_append_child_token(unk, tok);

    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, unk);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    free(tok);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* 4. Target parent child is token other than ifdef/ifndef/define/pragma/eof
   */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_token_t *tok_semi = calloc(1, sizeof(cdd_token_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));

    tok_semi->kind = CDD_TOKEN_SEMICOLON;
    tok_semi->start = (const uint8_t *)";";
    tok_semi->length = 1;

    root->kind = CDD_CST_TRANSLATION_UNIT;
    g_cdd_last_alloc_err = cdd_cst_append_child_token(root, tok_semi);

    decl->kind = CDD_CST_DECLARATION;
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    free(tok_semi);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* 5. Last child is token with kind other than EOF/ENDIF to hit default: break
   * in line 444 */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));
    cdd_token_t *tok_semi = calloc(1, sizeof(cdd_token_t));

    tok_semi->kind = CDD_TOKEN_SEMICOLON;
    tok_semi->start = (const uint8_t *)";";
    tok_semi->length = 1;

    root->kind = CDD_CST_TRANSLATION_UNIT;
    decl->kind = CDD_CST_DECLARATION;
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(root, tok_semi);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    free(tok_semi);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* 6. g_cdd_query_err_fail tests for CONDITIONAL and DIRECTIVE */
  {
    cdd_cst_tree_t *tree = NULL;
    const char *code1 = "#ifdef FOO\n#endif\nvoid f();\n";
    const char *code2 = "#include <stdio.h>\nvoid f();\n";

    rc = cdd_cst_parse(az_span_create_from_str(code1), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_extern_c(tree, &config);
    g_cdd_query_err_fail = 0;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    rc = cdd_cst_parse(az_span_create_from_str(code2), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_extern_c(tree, &config);
    g_cdd_query_err_fail = 0;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    {
      const char *code_s1 =
          "#ifndef GUARD_H\n#define GUARD_H\nvoid f();\n#include <late.h>\n"
          "void g();\n#endif\n";
      const char *code_s2 =
          "#include <stdio.h>\n#ifdef FOO\n#endif\nvoid f();\n";
      int step;
      for (step = 1; step <= 500; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(code_s1), &tree));
        CDD_STEP_FAIL_BEGIN(step);
        rc = cdd_transform_extern_c(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
      for (step = 1; step <= 300; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(code_s2), &tree));
        CDD_STEP_FAIL_BEGIN(step);
        rc = cdd_transform_extern_c(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
    }
  }

  PASS();
}

/**
 * @brief Unit test test_extern_c_helpers_direct.
 * @return Greatest test result.
 */
TEST test_extern_c_helpers_direct(void) {
  int out_val = 0;
  cdd_cst_node_t node;
  cdd_cst_child_t ch;
  cdd_token_t tok;
  int rc = 0;

  memset(&node, 0, sizeof(node));
  memset(&ch, 0, sizeof(ch));
  memset(&tok, 0, sizeof(tok));

  /* cdd_check_node_is_cpp_guard NULL dir */
  rc = cdd_check_node_is_cpp_guard(NULL, &out_val);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out_val);

  /* cdd_tree_has_decl NULL node */
  rc = cdd_tree_has_decl(NULL, &out_val);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, out_val);

  /* cdd_tree_has_decl with child node whose children[0] is CHILD_NODE */
  {
    cdd_cst_node_t child_node;
    cdd_cst_node_t grandchild;
    cdd_cst_child_t gc_ch;

    memset(&child_node, 0, sizeof(child_node));
    memset(&grandchild, 0, sizeof(grandchild));
    memset(&gc_ch, 0, sizeof(gc_ch));

    node.num_children = 1;
    node.children = &ch;
    ch.kind = CDD_CST_CHILD_NODE;
    ch.val.node = &child_node;

    child_node.kind = CDD_CST_UNKNOWN;
    child_node.num_children = 1;
    child_node.children = &gc_ch;
    gc_ch.kind = CDD_CST_CHILD_NODE;
    gc_ch.val.node = &grandchild;

    rc = cdd_tree_has_decl(&node, &out_val);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT_EQ(0, out_val);

    /* Now make grandchild a token with CDD_TOKEN_OTHER */
    gc_ch.kind = CDD_CST_CHILD_TOKEN;
    gc_ch.val.token = &tok;
    tok.kind = CDD_TOKEN_OTHER;
    rc = cdd_tree_has_decl(&node, &out_val);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT_EQ(0, out_val);

    /* Now make grandchild a token with CDD_TOKEN_EOF */
    tok.kind = CDD_TOKEN_EOF;
    rc = cdd_tree_has_decl(&node, &out_val);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT_EQ(0, out_val);

    /* Now make grandchild a non-other token */
    tok.kind = CDD_TOKEN_IDENTIFIER;
    rc = cdd_tree_has_decl(&node, &out_val);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT_EQ(1, out_val);
  }

  /* Test directive inside function for CDD_CST_PREPROC_DIRECTIVE loop */
  {
    cdd_cst_tree_t *tree = NULL;
    const char *code = "int main() { #pragma once\n return 0; }\n";
    cdd_transform_config_t config = {0};
    rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* Test first_token_of_file when children[0] has num_children == 0 */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *empty_node = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));
    cdd_transform_config_t config = {0};

    root->kind = CDD_CST_TRANSLATION_UNIT;
    empty_node->kind = CDD_CST_UNKNOWN;
    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, empty_node);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* Test target_parent child token EOF */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_token_t *tok_eof = calloc(1, sizeof(cdd_token_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));
    cdd_transform_config_t config = {0};

    root->kind = CDD_CST_TRANSLATION_UNIT;
    tok_eof->kind = CDD_TOKEN_EOF;
    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_token(root, tok_eof);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    free(tok_eof);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  /* Test child in UNKNOWN whose children[0] is CHILD_NODE */
  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *unk = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *sub = calloc(1, sizeof(cdd_cst_node_t));
    cdd_cst_node_t *decl = calloc(1, sizeof(cdd_cst_node_t));
    cdd_transform_config_t config = {0};

    root->kind = CDD_CST_TRANSLATION_UNIT;
    unk->kind = CDD_CST_UNKNOWN;
    sub->kind = CDD_CST_UNKNOWN;
    decl->kind = CDD_CST_DECLARATION;

    g_cdd_last_alloc_err = cdd_cst_append_child_node(unk, sub);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, unk);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);
    tree->root = root;

    rc = cdd_transform_extern_c(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  PASS();
}

/**
 * @brief Executes the transformer_extern_c_coverage_suite test suite.
 */
SUITE(transformer_extern_c_coverage_suite) {
  RUN_TEST(test_extern_c_late_include);
  RUN_TEST(test_cdd_transform_extern_c_builder_fails);
  RUN_TEST(test_extern_c_bot_node_insert_oom);
  RUN_TEST(test_extern_c_bot_node_append_oom);
  RUN_TEST(test_cdd_transform_extern_c_helper_fails);
  RUN_TEST(test_extern_c_top_node_oom);
  RUN_TEST(test_extern_c_extra_coverage2);
  RUN_TEST(test_extern_c_extra_coverage3);
  RUN_TEST(test_extern_c_extra_coverage4);
  RUN_TEST(test_extern_c_extra_coverage5);
  RUN_TEST(test_extern_c_helpers_direct);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !TEST_CDD_TRANSFORM_EXTERN_C_COVERAGE_H */
