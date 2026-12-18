/**
 * @file test_cdd_cst_semantic_branches.h
 * @brief Branch and error path unit tests for CST semantic analysis.
 *
 * @author Samuel Marks
 */

#ifndef TEST_CDD_CST_SEMANTIC_BRANCHES_H
#define TEST_CDD_CST_SEMANTIC_BRANCHES_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <stdlib.h>
#include <string.h>

#include "../../classes/parse/cdd_cst_builder.h"
#include "../../classes/parse/cdd_cst_factory.h"
#include "../../classes/parse/cdd_cst_parser.h"
#include "../../classes/parse/cdd_cst_scope.h"
#include "../../classes/parse/cdd_cst_semantic.h"
#include "c_cdd/memory.h"
/* clang-format on */

/** @brief Test definition g_cdd_semantic_oom_scope2. */
extern C_CDD_EXPORT int g_cdd_semantic_oom_scope2;
/** @brief Test definition g_cdd_semantic_oom_scope. */
extern C_CDD_EXPORT int g_cdd_semantic_oom_scope;

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches(void) {
  cdd_c_error_t rc;
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL, *decl2 = NULL;
  cdd_cst_node_t *id_node1 = NULL, *id_node2 = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  /* Missing branch 17 (out_name == NULL) */
  /* Actually extract_identifier is static, we just need to hit it naturally */

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  /* no child tokens, so extract_identifier fails but NOT_FOUND percolates */
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &decl2);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl2);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl2, id_node2);

  rc = cdd_cst_build_semantic_info(tree, &env);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
  env = NULL;

#ifdef CDD_BUILD_TESTS
  /* Force OOM during scope_add_symbol inside TYPE_SPECIFIER to hit branch 93/2
   */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    cdd_cst_node_t *ts = NULL, *id = NULL;
    cdd_token_t *tok = calloc(1, sizeof(cdd_token_t));
    tok->kind = CDD_TOKEN_IDENTIFIER;
    tok->start = (const uint8_t *)"Struct1";
    tok->length = 7;

    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &r2);
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &ts);
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id);

    g_cdd_last_alloc_err = cdd_cst_append_child_token(id, tok);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(ts, id);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(r2, ts);
    t2->root = r2;

    g_cdd_alloc_fail = 4;
    rc = cdd_cst_build_semantic_info(t2, &env);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_alloc_fail = 0;

    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
    free(tok);
  }
#endif

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_2.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_2(void) {
  cdd_c_error_t rc;
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL, *decl2 = NULL;
  cdd_cst_node_t *id_node1 = NULL, *id_node2 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));
  cdd_token_t *tok2 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  /* Missing branch 17 (out_name == NULL) */
  /* Actually extract_identifier returns CDD_C_ERROR_MEMORY if malloc fails */

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  tok1->kind = CDD_TOKEN_IDENTIFIER;
  tok1->start = (const uint8_t *)"Var1";
  tok1->length = 4;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &decl2);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl2);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
  tok2->kind = CDD_TOKEN_IDENTIFIER;
  tok2->start = (const uint8_t *)"Type1";
  tok2->length = 5;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node2, tok2);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl2, id_node2);

  /* g_cdd_alloc_fail = 1 will fail malloc in extract_identifier for
   * CDD_CST_DECLARATION */
  g_cdd_alloc_fail = 1;
  rc = cdd_cst_build_semantic_info(tree, &env);
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

  /* fail malloc in extract_identifier for CDD_CST_TYPE_SPECIFIER */
  g_cdd_alloc_fail = 2;
  rc = cdd_cst_build_semantic_info(tree, &env);
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  g_cdd_alloc_fail = 0;

  /* Also test the loop exhaustion with a child node that returns NOT_FOUND */
  /* This hits branch 35 */
  {
    cdd_cst_node_t *decl3 = NULL, *id_node3 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl3);
    g_cdd_last_alloc_err =
        cdd_cst_alloc_node(CDD_CST_UNKNOWN, &id_node3); /* NOT identifier */
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl3, id_node3);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl3);
    rc = cdd_cst_build_semantic_info(tree, &env);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
    env = NULL;
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  free(tok1);
  free(tok2);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_3.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_3(void) {
  cdd_c_error_t rc;
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL, *decl2 = NULL;
  cdd_cst_node_t *id_node1 = NULL, *id_node2 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));
  cdd_token_t *tok2 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  /* Missing branch 17 (out_name == NULL) */
  /* Actually line 17 is: if (node->children[i].kind == CDD_CST_CHILD_TOKEN) */
  /* We need an IDENTIFIER node that has a CHILD_NODE to fail the if */

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  /* Append a node instead of token */
  {
    cdd_cst_node_t *dummy_node = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &dummy_node);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(id_node1, dummy_node);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

    /* For TYPE_SPECIFIER, to hit branch 93/2 (if rc != CDD_C_SUCCESS inside
     * type specifier) */
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &decl2);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl2);
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
    tok2->kind = CDD_TOKEN_IDENTIFIER;
    tok2->start = (const uint8_t *)"Type1";
    tok2->length = 5;
    g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node2, tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl2, id_node2);

    /* Fail cdd_cst_scope_add_symbol inside TYPE_SPECIFIER */
    g_cdd_alloc_fail = 3;
    rc = cdd_cst_build_semantic_info(tree, &env);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_alloc_fail = 0;

    /* Line 35: if (rc != CDD_C_ERROR_NOT_FOUND) inside extract_identifier
     * recursion */
    /* Need extract_identifier to fail with CDD_C_ERROR_MEMORY deep inside */
    /* Add another decl */
    {
      cdd_cst_node_t *decl3 = NULL, *id_node3 = NULL;
      g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl3);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl3);
      g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node3);
      tok1->kind = CDD_TOKEN_IDENTIFIER;
      tok1->start = (const uint8_t *)"Var2";
      tok1->length = 4;
      g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node3, tok1);
      /* Make a wrapper node so we recurse */
      {
        cdd_cst_node_t *wrap = NULL;
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &wrap);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(wrap, id_node3);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(decl3, wrap);

        /* Now g_cdd_alloc_fail = 1 will fail inside extract_identifier of
         * id_node3 */
        /* We want to fail the exact malloc, which might be later */
        /* Actually, let's just loop and check coverage */
        {
          int i;
          for (i = 1; i < 6; ++i) {
            g_cdd_alloc_fail = i;
            rc = cdd_cst_build_semantic_info(tree, &env);
            ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
          }
          g_cdd_alloc_fail = 0;

          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          free(tok1);
          free(tok2);
          PASS();
        }
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_4.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_4(void) {
  cdd_c_error_t rc;
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL;
  cdd_cst_node_t *id_node1 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  tok1->kind = CDD_TOKEN_IDENTIFIER;
  tok1->start = (const uint8_t *)"Var3";
  tok1->length = 4;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

  g_cdd_alloc_fail =
      3; /* to hit the exact malloc inside cdd_cst_scope_add_symbol */
  rc = cdd_cst_build_semantic_info(tree, &env);
  /* The branch missing is branch 2 which means rc != CDD_C_SUCCESS inside
   * cdd_cst_scope_add_symbol for CDD_CST_DECLARATION */
  /* If g_cdd_alloc_fail = 3 fails something else, loop it */
  g_cdd_alloc_fail = 0;

  {
    int i;
    for (i = 1; i < 6; ++i) {
      g_cdd_alloc_fail = i;
      rc = cdd_cst_build_semantic_info(tree, &env);
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    g_cdd_alloc_fail = 0;

    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    free(tok1);
    PASS();
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_5.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_5(void) {
  cdd_c_error_t rc;
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL, *decl2 = NULL;
  cdd_cst_node_t *id_node1 = NULL, *id_node2 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  tok1->kind = CDD_TOKEN_IDENTIFIER;
  tok1->start = (const uint8_t *)"Var3";
  tok1->length = 4;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);

  {
    cdd_cst_node_t *wrap = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &wrap);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(wrap, id_node1);

    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, wrap);

    g_cdd_alloc_fail = 1;
    rc = cdd_cst_build_semantic_info(tree, &env);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_alloc_fail = 0;

    {
      int i;
      for (i = 1; i < 6; ++i) {
        g_cdd_alloc_fail = i;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
      }
      g_cdd_alloc_fail = 0;

      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = calloc(1, sizeof(cdd_cst_tree_t));
      g_cdd_last_alloc_err =
          cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
      tree->root = root;

      g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &decl2);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl2);
      g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
      g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node2, tok1);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(decl2, id_node2);

      for (i = 1; i < 6; ++i) {
        g_cdd_alloc_fail = i;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
      }
      g_cdd_alloc_fail = 0;

      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      free(tok1);
      PASS();
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_6.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_6(void) {
  cdd_c_error_t rc;
  cdd_cst_node_t *decl1 = NULL, *id_node1 = NULL;

  /* Missing branch 35: extract_identifier recursion failure bubble up */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);

  /* Make child node fail extract_identifier with an error other than NOT_FOUND
   */
  /* e.g., MEMORY error */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  {
    cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));
    tok1->kind = CDD_TOKEN_IDENTIFIER;
    tok1->start = (const uint8_t *)"V";
    tok1->length = 1;
    g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

    g_cdd_alloc_fail = 1;
    rc = cdd_cst_build_semantic_info(
        NULL, NULL); /* dummy call to show we can use extract_identifier
                        manually? No it's static. */
    g_cdd_alloc_fail = 0;

    {
      cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
      cdd_cst_node_t *root = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
      tree->root = root;
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

      {
        cdd_cst_scope_env_t *env = NULL;
        g_cdd_alloc_fail = 1;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
        g_cdd_alloc_fail = 0;

        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        free(tok1);
        PASS();
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_7.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_7(void) {
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));

  cdd_cst_node_t *root = NULL;
  cdd_cst_node_t *decl1 = NULL;
  cdd_cst_node_t *id_node1 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  tok1->kind = CDD_TOKEN_IDENTIFIER;
  tok1->start = (const uint8_t *)"V7";
  tok1->length = 2;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, id_node1);

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  free(tok1);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_8.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_8(void) {
  cdd_c_error_t rc;

  cdd_cst_node_t *decl1 = NULL, *child1 = NULL, *child2 = NULL,
                 *id_node1 = NULL;
  cdd_token_t *tok1 = calloc(1, sizeof(cdd_token_t));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);

  /* Child 1 is unknown, has no identifier -> returns NOT_FOUND */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child1);

  /* Child 2 is unknown, but contains an identifier -> returns SUCCESS */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child2);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node1);
  tok1->kind = CDD_TOKEN_IDENTIFIER;
  tok1->start = (const uint8_t *)"V8";
  tok1->length = 2;
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node1, tok1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(child2, id_node1);

  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child2);

  {
    cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *root = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
    tree->root = root;
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

    {
      cdd_cst_scope_env_t *env = NULL;
      rc = cdd_cst_build_semantic_info(tree, &env);
      ASSERT_EQ(CDD_C_SUCCESS, rc);

      g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      free(tok1);
      PASS();
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_9.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_9(void) {
  cdd_c_error_t rc;
  cdd_cst_node_t *decl1 = NULL, *child1 = NULL, *child2 = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child2);
  {
    cdd_cst_node_t *id_node = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
    {
      cdd_token_t *tok = calloc(1, sizeof(cdd_token_t));
      tok->kind = CDD_TOKEN_IDENTIFIER;
      tok->start = (const uint8_t *)"V9";
      tok->length = 2;
      g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node, tok);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(child2, id_node);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child2);

      {
        cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
        cdd_cst_node_t *root = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
        tree->root = root;
        g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

        {
          cdd_cst_scope_env_t *env = NULL;
          rc = cdd_cst_build_semantic_info(tree, &env);
          ASSERT_EQ(CDD_C_SUCCESS, rc);

          /* also test when child2 fails with something other than NOT_FOUND and
           * NOT SUCCESS */
          /* e.g., if child2 is IDENTIFIER but malloc fails, that returns
           * CDD_C_ERROR_MEMORY */
          g_cdd_alloc_fail = 1;
          rc = cdd_cst_build_semantic_info(tree, &env);
          ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
          g_cdd_alloc_fail = 0;

          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
          free(tok);
          PASS();
        }
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_10.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_10(void) {
  cdd_c_error_t rc;
  cdd_cst_node_t *decl1 = NULL, *child1 = NULL, *child2 = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child2);
  {
    cdd_cst_node_t *id_node = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
    /* no child tokens, so id_node returns NOT_FOUND */
    g_cdd_last_alloc_err = cdd_cst_append_child_node(child2, id_node);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child2);

    {
      cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
      cdd_cst_node_t *root = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
      tree->root = root;
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

      {
        cdd_cst_scope_env_t *env = NULL;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_SUCCESS, rc);

        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
        PASS();
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_11.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_11(void) {
  cdd_c_error_t rc;
  cdd_cst_node_t *decl1 = NULL, *child1 = NULL, *child2 = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child1);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child1);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &child2);
  {
    cdd_cst_node_t *id_node = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
    /* no child tokens, so id_node returns NOT_FOUND */
    g_cdd_last_alloc_err = cdd_cst_append_child_node(child2, id_node);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(decl1, child2);

    {
      cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
      cdd_cst_node_t *root = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
      tree->root = root;
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

      {
        cdd_cst_scope_env_t *env = NULL;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_SUCCESS, rc);

        /* also test when child2 fails with something other than NOT_FOUND and
         * NOT SUCCESS */
        /* e.g., if child2 is IDENTIFIER but malloc fails, that returns
         * CDD_C_ERROR_MEMORY */
        g_cdd_alloc_fail = 1;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
        g_cdd_alloc_fail = 0;

        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
        PASS();
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_semantic_missing_branches_13.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_missing_branches_13(void) {
  cdd_c_error_t rc;
  cdd_cst_node_t *decl1 = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl1);
  {
    cdd_token_t *tok = calloc(1, sizeof(cdd_token_t));
    tok->kind = CDD_TOKEN_OTHER;
    tok->start = (const uint8_t *)"V13";
    tok->length = 3;
    g_cdd_last_alloc_err = cdd_cst_append_child_token(decl1, tok);

    {
      cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
      cdd_cst_node_t *root = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
      tree->root = root;
      g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl1);

      {
        cdd_cst_scope_env_t *env = NULL;
        rc = cdd_cst_build_semantic_info(tree, &env);
        ASSERT_EQ(CDD_C_SUCCESS, rc);

        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
        free(tok);
        PASS();
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_cst_parser_oom_new.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_oom_new(void) {
  int i;
  for (i = 1; i < 50; i++) {
    cdd_cst_tree_t *tree = NULL;
    const char code[] = {
        110, 97,  109, 101, 115, 112, 97,  99,  101, 32,  78,  32,  123, 10,
        32,  32,  99,  108, 97,  115, 115, 32,  67,  32,  58,  32,  112, 117,
        98,  108, 105, 99,  32,  66,  32,  123, 10,  32,  32,  112, 117, 98,
        108, 105, 99,  58,  10,  32,  32,  32,  32,  67,  40,  41,  32,  110,
        111, 101, 120, 99,  101, 112, 116, 40,  116, 114, 117, 101, 41,  32,
        123, 125, 10,  32,  32,  32,  32,  126, 67,  40,  41,  32,  123, 125,
        10,  32,  32,  32,  32,  118, 111, 105, 100, 32,  111, 112, 101, 114,
        97,  116, 111, 114, 43,  40,  41,  32,  123, 125, 10,  32,  32,  125,
        59,  10,  32,  32,  116, 101, 109, 112, 108, 97,  116, 101, 60,  116,
        121, 112, 101, 110, 97,  109, 101, 32,  84,  62,  32,  99,  108, 97,
        115, 115, 32,  84,  109, 112, 108, 32,  123, 125, 59,  10,  32,  32,
        118, 111, 105, 100, 32,  102, 40,  41,  32,  123, 10,  32,  32,  32,
        32,  116, 114, 121, 32,  123, 32,  116, 104, 114, 111, 119, 32,  49,
        59,  32,  125, 32,  99,  97,  116, 99,  104, 32,  40,  46,  46,  46,
        41,  32,  123, 125, 10,  32,  32,  125, 10,  125, 10,  117, 115, 105,
        110, 103, 32,  110, 97,  109, 101, 115, 112, 97,  99,  101, 32,  78,
        59,  10,  0};

    g_cdd_alloc_fail = i;
    {
      int rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      } else {
        ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
      }
    }
  }
  PASS();
}

/**
 * @brief Covers Wave 02 split-`#ifdef` function headers and semantic
 * parent_preproc_ctx / const-pointer / __cdd_anon_tag_ branches.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_and_semantic_wave02_branches(void) {
  static const char k_split_fn[] = "void split_if_fn(int x) {\n"
                                   "  if (x\n"
                                   "#ifdef COND_A\n"
                                   "      ) {\n"
                                   "#else\n"
                                   "      ) {\n"
                                   "#endif\n"
                                   "    return;\n"
                                   "  }\n"
                                   "  if (x > 0\n"
                                   "#ifdef COND_A\n"
                                   "      ) { int q = 0; (void)q; } if (x) {\n"
                                   "#elif defined(COND_B)\n"
                                   "      ) {\n"
                                   "#else\n"
                                   "      ) {\n"
                                   "#endif\n"
                                   "    return;\n"
                                   "  }\n"
                                   "  if (x\n"
                                   "#ifdef COND_C\n"
                                   "      ) {}\n"
                                   "#else\n"
                                   "      ) return;\n"
                                   "#endif\n"
                                   "  if (x\n"
                                   "#ifdef COND_D\n"
                                   "      && x < 2\n"
                                   "#else\n"
                                   "      ) { return; }\n"
                                   "#endif\n"
                                   "  ) return;\n"
                                   "  if (x\n"
                                   "#ifdef OUTER_P\n"
                                   "#ifdef INNER_P\n"
                                   "#endif\n"
                                   "#endif\n"
                                   "  ) return;\n"
                                   "}\n";
  static const char k_sem_agg[] =
      "struct WaveAgg {\n"
      "  int *const cp;\n"
      "  int const ic;\n"
      "  int *cp_after const;\n"
      "  int *volatile vp;\n"
      "  struct __cdd_anon_tag_9 { int inner_a; };\n"
      "  struct { };\n"
      "  struct LastNoSemi { int ln; };\n"
      "};\n";
  int i;
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_split_fn), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  for (i = 1; i <= 100; i++) {
    cdd_c_error_t prc;
    tree = NULL;
    g_cdd_alloc_fail = i;
    prc = cdd_cst_parse(az_span_create_from_str(k_split_fn), &tree);
    g_cdd_alloc_fail = 0;
    if (tree)
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    if (prc == CDD_C_SUCCESS)
      break;
  }
  for (i = 1; i <= 100; i++) {
    cdd_c_error_t prc;
    tree = NULL;
    g_cdd_cst_alloc_token_fail = i;
    prc = cdd_cst_parse(az_span_create_from_str(k_split_fn), &tree);
    g_cdd_cst_alloc_token_fail = 0;
    if (tree)
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    if (prc == CDD_C_SUCCESS)
      break;
  }
  for (i = 1; i <= 100; i++) {
    cdd_c_error_t prc;
    tree = NULL;
    g_cdd_cst_realloc_fail = i;
    prc = cdd_cst_parse(az_span_create_from_str(k_split_fn), &tree);
    g_cdd_cst_realloc_fail = 0;
    if (tree)
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    if (prc == CDD_C_SUCCESS)
      break;
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_sem_agg), &tree));
  /*Temporarily hide trailing ';' child of WaveAgg record block so nested
    LastNoSemi hits `i + 1 == body_block->num_children`*/
  {
    cdd_cst_node_t *top_d = tree->root->children[0].val.node;
    size_t ci;
    cdd_cst_node_t *bblk = NULL;
    int trimmed = 0;
    for (ci = 0; ci < top_d->num_children; ci++) {
      if (top_d->children[ci].kind == CDD_CST_CHILD_NODE &&
          top_d->children[ci].val.node->kind == CDD_CST_BLOCK) {
        bblk = top_d->children[ci].val.node;
      }
    }
    if (bblk && bblk->num_children > 0 &&
        bblk->children[bblk->num_children - 1].kind == CDD_CST_CHILD_TOKEN) {
      bblk->num_children--;
      trimmed = 1;
    }
    {
      const char *many_dirs[70];
      size_t di;
      for (di = 0; di < 70; di++)
        many_dirs[di] = ".";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, many_dirs, 70, &env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
      env = NULL;
    }
    if (trimmed)
      bblk->num_children++;
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    FILE *hf = fopen("test_sem_vis_tmp.h", "wb");
    ASSERT(hf != NULL);
    fputs("typedef int sem_vis_t;\n", hf);
    fclose(hf);

    for (i = 1; i <= 40; i++) {
      cdd_c_error_t src;
      tree = NULL;
      env = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("sem_vis_t gv;\n"), &tree));
      tree->parent_preproc_ctx =
          "#include \"test_sem_vis_tmp.h\"\nint ext_after_inc;\n";
      tree->parent_preproc_dir = ".";
      g_cdd_sem_fail_step = i;
      src = cdd_cst_build_semantic_info(tree, &env);
      g_cdd_sem_fail_step = 0;
      if (env)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (src == CDD_C_SUCCESS)
        break;
    }
    for (i = 1; i <= 40; i++) {
      cdd_c_error_t src;
      tree = NULL;
      env = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("sem_vis_t gv;\n"), &tree));
      tree->parent_preproc_ctx =
          "#include \"test_sem_vis_tmp.h\"\nint ext_after_inc;\n";
      tree->parent_preproc_dir = ".";
      g_cdd_alloc_fail = i;
      src = cdd_cst_build_semantic_info(tree, &env);
      g_cdd_alloc_fail = 0;
      if (env)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (src == CDD_C_SUCCESS)
        break;
    }
    remove("test_sem_vis_tmp.h");
  }
#endif
  {
    static const char k_elif_sem[] =
        "struct QualTail { int *volatile q; int *p const; int x const; };\n"
        "void f_elif_min(int x) {\n"
        "  if (x\n"
        "#ifdef A\n"
        "  ) {\n"
        "#elif defined(B)\n"
        "  ) { {\n"
        "#elif defined(C)\n"
        "  )\n"
        "#else\n"
        "  ) {\n"
        "#endif\n"
        "  return;\n"
        "}\n";
    cdd_cst_tree_t *t2 = NULL;
    cdd_cst_scope_env_t *e2 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_elif_sem), &t2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(t2, &e2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(e2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t2));
  }
  {
    static const char k_pp_fn_sem[] =
        "#ifdef USE_PP_FN\n"
        "int pp_fn_empty() { return 0; }\n"
        "int pp_fn_par(long long *val) { return val != 0; }\n"
        "#endif\n";
    cdd_cst_tree_t *t3 = NULL;
    cdd_cst_scope_env_t *e3 = NULL;
#ifdef CDD_BUILD_TESTS
    int fi;
#endif
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_pp_fn_sem), &t3));
    t3->parent_preproc_ctx = k_pp_fn_sem;
    t3->parent_preproc_dir = ".";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(t3, &e3));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(e3));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t3));
#ifdef CDD_BUILD_TESTS
    for (fi = 1; fi <= 50; fi++) {
      cdd_c_error_t src;
      t3 = NULL;
      e3 = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_pp_fn_sem), &t3));
      g_cdd_sem_fail_step = fi;
      src = cdd_cst_build_semantic_info(t3, &e3);
      g_cdd_sem_fail_step = 0;
      if (e3)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(e3);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t3));
      if (src == CDD_C_SUCCESS)
        break;
    }
    for (fi = 1; fi <= 50; fi++) {
      cdd_c_error_t src;
      t3 = NULL;
      e3 = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_pp_fn_sem), &t3));
      g_cdd_alloc_fail = fi;
      src = cdd_cst_build_semantic_info(t3, &e3);
      g_cdd_alloc_fail = 0;
      if (e3)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(e3);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t3));
      if (src == CDD_C_SUCCESS)
        break;
    }
#endif
  }
  PASS();
}

/**
 * @brief Executes the cdd_cst_semantic_branches_suite test suite.
 */
SUITE(cdd_cst_semantic_branches_suite) {
  RUN_TEST(test_cdd_cst_semantic_missing_branches);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_2);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_3);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_4);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_5);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_6);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_7);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_8);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_9);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_10);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_11);
  RUN_TEST(test_cdd_cst_semantic_missing_branches_13);
  RUN_TEST(test_cdd_cst_parser_oom_new);
  RUN_TEST(test_cdd_cst_parser_and_semantic_wave02_branches);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !TEST_CDD_CST_SEMANTIC_BRANCHES_H */
