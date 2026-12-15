/**
 * @file test_cdd_cst_semantic.h
 * @brief Unit tests for CST semantic analysis.
 */

/* clang-format off */
#include "c_cdd_export.h"
#ifndef TEST_CDD_CST_SEMANTIC_H
#define TEST_CDD_CST_SEMANTIC_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include <greatest.h>
#include "../../classes/parse/cdd_cst_semantic.h"
#include "../../classes/parse/cdd_cst_scope.h"
#include "../../classes/parse/cdd_cst_parser.h"
#include "c_cdd/memory.h"

#include "../../classes/parse/cdd_cst_factory.h"
#include "../../classes/parse/cdd_cst_builder.h"
/* clang-format on */

/* Moved extern declarations for C89 compliance */
/** @brief Test definition g_cdd_semantic_oom_scope2. */
extern C_CDD_EXPORT int g_cdd_semantic_oom_scope2;
/** @brief Test definition g_cdd_semantic_oom_scope. */
extern C_CDD_EXPORT int g_cdd_semantic_oom_scope;
/** @brief Deterministic fault-injection counter for CST semantic helpers. */
extern C_CDD_EXPORT int g_cdd_sem_fail_step;
/** @brief Deterministic fault-injection counter for CST type-eval helpers. */
extern C_CDD_EXPORT int g_cdd_te_fail_step;

#ifdef CDD_BUILD_TESTS
/* extern C_CDD_EXPORT int g_cdd_semantic_oom_scope; (moved to global) */
/* extern C_CDD_EXPORT int g_cdd_semantic_oom_scope2; (moved to global) */

#endif

/**
 * @brief Unit test test_cdd_cst_semantic_scope_basic.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_scope_basic(void) {
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_node_t *node = NULL;
  cdd_cst_symbol_t *sym;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cst_scope_env_init(NULL));
  ASSERT_EQ(0, cdd_cst_scope_env_init(&env));
  ASSERT_NEQ(NULL, env);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_scope_enter(NULL, CDD_CST_SCOPE_BLOCK));
  ASSERT_EQ(0, cdd_cst_scope_enter(env, CDD_CST_SCOPE_BLOCK));
  ASSERT_EQ(0, cdd_cst_scope_enter(env, CDD_CST_SCOPE_FUNCTION));

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &node);
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cst_scope_add_symbol(NULL, "foo", CDD_CST_SYMBOL_VARIABLE, node));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_scope_add_symbol(env, NULL, CDD_CST_SYMBOL_VARIABLE, node));
  ASSERT_EQ(
      0, cdd_cst_scope_add_symbol(env, "foo", CDD_CST_SYMBOL_VARIABLE, node));

  /* Test adding a tag to check namespace differentiation */
  ASSERT_EQ(0, cdd_cst_scope_add_symbol(env, "foo_tag",
                                        CDD_CST_SYMBOL_STRUCT_TAG, node));

  /* Force scope children capacity realloc (requires 5 blocks within one parent)
   */
  {
    int i;
    for (i = 0; i < 6; i++) {
      ASSERT_EQ(0, cdd_cst_scope_enter(env, CDD_CST_SCOPE_BLOCK));
      ASSERT_EQ(0, cdd_cst_scope_leave(env));
    }
  }

  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cst_scope_lookup_symbol(NULL, "foo", CDD_CST_SYMBOL_VARIABLE, &sym));
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cst_scope_lookup_symbol(env, NULL, CDD_CST_SYMBOL_VARIABLE, &sym));
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cst_scope_lookup_symbol(env, "foo", CDD_CST_SYMBOL_VARIABLE, NULL));

  /* Lookup the variable */
  ASSERT_EQ(0, cdd_cst_scope_lookup_symbol(env, "foo", CDD_CST_SYMBOL_VARIABLE,
                                           &sym));
  ASSERT_NEQ(NULL, sym);
  ASSERT_EQ(CDD_CST_SYMBOL_VARIABLE, sym->kind);
  ASSERT_STR_EQ("foo", sym->name);

  /* Lookup the tag */
  ASSERT_EQ(0, cdd_cst_scope_lookup_symbol(env, "foo_tag",
                                           CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT_NEQ(NULL, sym);
  ASSERT_EQ(CDD_CST_SYMBOL_STRUCT_TAG, sym->kind);
  ASSERT_STR_EQ("foo_tag", sym->name);

  /* Lookup missing */
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
            cdd_cst_scope_lookup_symbol(env, "missing", CDD_CST_SYMBOL_VARIABLE,
                                        &sym));

  ASSERT_EQ(0, cdd_cst_scope_leave(env)); /* pop function */
  ASSERT_EQ(0, cdd_cst_scope_leave(env)); /* pop block */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_scope_leave(env)); /* cannot pop file scope */

  g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
  env = NULL;
  g_cdd_last_alloc_err = cdd_cst_free_node(node);
  g_cdd_last_alloc_err = cdd_cst_scope_env_free(NULL); /* no-op */
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_basic.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_basic(void) {
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_build_semantic_info(NULL, &env));

  ASSERT_EQ(0, cdd_cst_build_semantic_info(tree, &env));
  ASSERT_NEQ(NULL, env);

  g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
  env = NULL;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_tree.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_tree(void) {
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_node_t *root = NULL, *func = NULL, *block = NULL, *decl = NULL,
                 *id_node = NULL, *type_decl = NULL, *id_node2 = NULL,
                 *ns_node = NULL;
  cdd_token_t *tok_var = NULL;
  cdd_token_t *tok_type = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &func);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, func);

  g_cdd_last_alloc_err =
      cdd_cst_alloc_node(CDD_CST_NAMESPACE_DECLARATION, &ns_node);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(func, ns_node);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &block);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(ns_node, block);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(block, decl);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
  g_cdd_last_alloc_err = cdd_cst_create_token_len(tree, CDD_TOKEN_IDENTIFIER,
                                                  "my_var", 6, &tok_var);
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node, tok_var);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl, id_node);

  /* TYPE_SPECIFIER */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &type_decl);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(block, type_decl);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
  g_cdd_last_alloc_err =
      cdd_cst_create_token_len(tree, CDD_TOKEN_IDENTIFIER, "X", 1, &tok_type);
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node2, tok_type);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(type_decl, id_node2);

  ASSERT_EQ(0, cdd_cst_build_semantic_info(tree, &env));
  ASSERT_NEQ(NULL, env);

  g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
  env = NULL;
  /* tree->base_tokens automatically tracks generated tokens, so freeing tree
   * frees them. */
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_errors.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_errors(void) {
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_node_t *root = NULL, *decl = NULL, *id_node = NULL,
                 *non_id_node = NULL;
  cdd_token_t *tok_other = NULL;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  /* Empty declaration to hit CDD_C_ERROR_NOT_FOUND in extract_identifier */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, decl);

  /* Node with child token that is NOT an identifier */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
  g_cdd_last_alloc_err = cdd_cst_create_token_len(tree, CDD_TOKEN_KEYWORD_INT,
                                                  "int", 3, &tok_other);
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node, tok_other);

  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl, id_node);

  /* Node with child node that fails extract_identifier */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_EXPRESSION, &non_id_node);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl, non_id_node);

  /* Add child node traversal test by adding a child to root that has a child */
  {
    cdd_cst_node_t *traverse_parent = NULL;
    cdd_cst_node_t *traverse_child = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &traverse_parent);
    g_cdd_last_alloc_err =
        cdd_cst_alloc_node(CDD_CST_EXPRESSION, &traverse_child);
    g_cdd_last_alloc_err =
        cdd_cst_append_child_node(traverse_parent, traverse_child);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(root, traverse_parent);

    ASSERT_EQ(0, cdd_cst_build_semantic_info(tree, &env));
    ASSERT_NEQ(NULL, env);

    g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
    env = NULL;
  }
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_oom.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_oom(void) {
#ifdef CDD_BUILD_TESTS
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_node_t *root = NULL, *func = NULL, *block = NULL, *decl = NULL,
                 *id_node = NULL, *type_decl = NULL, *id_node2 = NULL;
  cdd_token_t *tok_var = NULL;
  cdd_token_t *tok_type = NULL;
  cdd_c_error_t rc = 0;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &root);
  tree->root = root;

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &func);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(root, func);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &block);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(func, block);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(block, decl);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node);
  g_cdd_last_alloc_err = cdd_cst_create_token_len(tree, CDD_TOKEN_IDENTIFIER,
                                                  "my_var", 6, &tok_var);
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node, tok_var);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(decl, id_node);

  /* TYPE_SPECIFIER */
  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &type_decl);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(block, type_decl);

  g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_node2);
  g_cdd_last_alloc_err =
      cdd_cst_create_token_len(tree, CDD_TOKEN_IDENTIFIER, "X", 1, &tok_type);
  g_cdd_last_alloc_err = cdd_cst_append_child_token(id_node2, tok_type);
  g_cdd_last_alloc_err = cdd_cst_append_child_node(type_decl, id_node2);

#ifdef CDD_BUILD_TESTS
  {
    /*  (moved to global) */
    int i;
    for (i = 1; i < 30; i++) {
      g_cdd_alloc_fail = i;
      rc = cdd_cst_build_semantic_info(tree, &env);
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
        env = NULL;
        break;
      }
    }
  }
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &r2);
    t2->root = r2;

    {
      cdd_cst_node_t *id2 = NULL;
      cdd_token_t *tok2 = NULL;
      g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id2);
      g_cdd_last_alloc_err =
          cdd_cst_create_token_len(t2, CDD_TOKEN_IDENTIFIER, "var", 3, &tok2);
      g_cdd_last_alloc_err = cdd_cst_append_child_token(id2, tok2);
      g_cdd_last_alloc_err = cdd_cst_append_child_node(r2, id2);

      /*  (moved to global) */
      {
        int i;
        for (i = 1; i < 30; i++) {
          g_cdd_alloc_fail = i;
          rc = cdd_cst_build_semantic_info(t2, &env);
          g_cdd_alloc_fail = 0;
          if (rc == CDD_C_SUCCESS) {
            g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
            env = NULL;
            break;
          }
        }
        g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
      }
    }
  }

  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err =
        cdd_cst_alloc_node(CDD_CST_NAMESPACE_DECLARATION, &r2);
    t2->root = r2;

    /*  (moved to global) */
    {
      int i;
      for (i = 1; i < 20; i++) {
        g_cdd_alloc_fail = i;
        rc = cdd_cst_build_semantic_info(t2, &env);
        g_cdd_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
          env = NULL;
          break;
        }
      }
      g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
    }
  }
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &r2);
    t2->root = r2;

    /*  (moved to global) */
    {
      int i;
      /* test leave fail by doing a large index that fails scope leave */
      /* scope enter is 1 or 2 allocations, so we start i around 3 */
      for (i = 1; i < 20; i++) {
        g_cdd_alloc_fail = i;
        rc = cdd_cst_build_semantic_info(t2, &env);
        g_cdd_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
          env = NULL;
          break;
        }
      }
      g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
    }
  }

  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &r2);
    t2->root = r2;

    rc = cdd_cst_build_semantic_info(t2, &env);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
    env = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

#endif

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
#endif
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_extract_null.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_extract_null(void) {
  cdd_cst_tree_t *tree = calloc(1, sizeof(cdd_cst_tree_t));
  cdd_cst_scope_env_t *env = NULL;

  /* Test missing branches for cdd_cst_build_semantic_info */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_build_semantic_info(tree, NULL));

  /* CDD_CST_BLOCK failure */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &r2);
    t2->root = r2;
    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

  /* CDD_CST_NAMESPACE_DECLARATION failure */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL;
    g_cdd_last_alloc_err =
        cdd_cst_alloc_node(CDD_CST_NAMESPACE_DECLARATION, &r2);
    t2->root = r2;
    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

  /* TYPE_SPECIFIER OOM failure */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL, *ts = NULL, *id2 = NULL;
    cdd_token_t *tok2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &r2);
    t2->root = r2;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &ts);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(r2, ts);
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id2);
    g_cdd_last_alloc_err =
        cdd_cst_create_token_len(t2, CDD_TOKEN_IDENTIFIER, "T", 1, &tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(id2, tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(ts, id2);

    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_cst_build_semantic_info(t2, &env));
    g_cdd_alloc_fail = 0;

    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

  /* Test malloc failure in extract_identifier via g_fail_io_after */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL, *id2 = NULL;
    cdd_token_t *tok2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &r2);
    t2->root = r2;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id2);
    g_cdd_last_alloc_err =
        cdd_cst_create_token_len(t2, CDD_TOKEN_IDENTIFIER, "var", 3, &tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(id2, tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_node(r2, id2);

    /* Try to hit the malloc inside extract_identifier.
       We loop over different values of g_fail_io_after to ensure we hit it. */
    {
      int i;
      for (i = 0; i < 10; i++) {
        g_fail_io_after = i;
        g_cdd_last_alloc_err = cdd_cst_build_semantic_info(t2, &env);
        if (env) {
          g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
          env = NULL;
        }
      }
    }
    g_fail_io_after = -1;

    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

  /* Test identifier node with a child node to hit branch */
  {
    cdd_cst_tree_t *t2 = calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *r2 = NULL, *id2 = NULL, *dummy = NULL;
    cdd_token_t *tok2 = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &r2);
    t2->root = r2;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id2);
    g_cdd_last_alloc_err =
        cdd_cst_create_token_len(t2, CDD_TOKEN_IDENTIFIER, "var", 3, &tok2);
    g_cdd_last_alloc_err = cdd_cst_append_child_token(id2, tok2);
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_EXPRESSION, &dummy);
    g_cdd_last_alloc_err =
        cdd_cst_append_child_node(id2, dummy); /* Identifier with child node */
    g_cdd_last_alloc_err = cdd_cst_append_child_node(r2, id2);

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(t2, &env));
    g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
    env = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(t2);
  }

  /* Test cdd_cst_scope_env_init failing via g_cdd_scope_enter_fails for mock,
   * wait we can just do env_init=NULL check */
  {
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_cst_build_semantic_info(tree, NULL));
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Comprehensive test for C declaration/aggregate/enum/header semantic
 * analysis and OOM handling.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_c_declarations_and_headers(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  const char *inc_dirs[2];
  const char *hdr_a = "#include <sem_test_b.h>\n"
                      "typedef unsigned long sem_sz_t;\n"
                      "struct SemHdr { int h_field; };\n";
  const char *hdr_b =
      "#ifndef SEM_TEST_B_H\n"
      "#define SEM_TEST_B_H\n"
      "#include \"sem_test_a.h\"\n"
      "int sem_ext_guarded_fn(int x);\n"
      "#endif\n"
      "enum SemHdrEnum { SH_ZERO = '\\0', SH_NL = '\\n', SH_ESC = '\\t' };\n";
  const char *src1 =
      "#include \"sem_test_a.h\"\n"
      "#include \"sem_test_a.h\"\n"
      "#include \"sem_missing_hdr.h\"\n"
      "#include \"\"\n"
      "typedef int __attribute__((aligned(4))) sem_int_t, *sem_int_ptr_t;\n"
      "typedef int (*sem_fn_ptr_t)(int);\n"
      "__declspec(align(8)) struct SemRec {\n"
      "  const int * restrict ptr;\n"
      "  char buf[16];\n"
      "  char flex[];\n"
      "  unsigned int bf : 3;\n"
      "} g_rec;\n"
      "union SemUni { int u_i; double u_d; } g_uni;\n";
  const char *src2 =
      "enum SemEn {\n"
      "  SE_A, SE_BIN = 0b101, SE_NEG = -2, SE_POS = +(4), SE_PAR = (7),\n"
      "  SE_CH = 'A', SE_REF = SE_BIN, SE_DANGLING = -, SE_BLK = ({ 3; }), "
      "SE_EMPTY =\n"
      "};\n"
      "class CppOnly { int m; };\n"
      "typedef enum { ANON_E0 = 1 } anon_enum_t;\n"
      "typedef struct { __int128 big; } anon_struct_t;\n";
  const char *src3 =
      "const char *proto_fn(void);\n"
      "struct SemRec sv;\n"
      "int * __attribute__((unused)) attr_ptr;\n"
      "static inline int *compute(sem_int_t x, int arr[4]) {\n"
      "  struct LocalAgg { int lx; } loc_agg;\n"
      "  for (int i = 0; i < 4; i++) { if (i == 2) return &arr[0]; }\n"
      "  switch (x) { case 0: goto done; default: break; }\n"
      "done: return 0;\n"
      "}\n"
      "implicit_ret_fn(int a) { return a; }\n";
  char src[1280];
  const char *src_p = src;
  FILE *fa = fopen("sem_test_a.h", "wb");
  FILE *fb = fopen("sem_test_b.h", "wb");
  ASSERT(fa != NULL && fb != NULL);
  ASSERT_EQ(strlen(hdr_a), fwrite(hdr_a, 1, strlen(hdr_a), fa));
  fclose(fa);
  ASSERT_EQ(strlen(hdr_b), fwrite(hdr_b, 1, strlen(hdr_b), fb));
  fclose(fb);
  CDD_SNPRINTF(src, sizeof(src), "%s%s%s", src1, src2, src3);

  inc_dirs[0] = NULL;
  inc_dirs[1] = ".";
  g_cdd_alloc_fail = 0;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_build_semantic_info_ex(NULL, inc_dirs, 2, &env));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_p), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &env));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "sem_sz_t", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("unsigned long", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "SE_BIN",
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym));
  ASSERT_EQ(5, sym->enum_value);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "SE_NEG",
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym));
  ASSERT_EQ(-2, sym->enum_value);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "compute", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("int *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));

#ifdef CDD_BUILD_TESTS
  {
    int k;
    const char *oom_snippets[] = {
        "struct S { int x; int y; } s;\n", "#include \"sem_test_b.h\"\n",
        "void fn(void) { struct Inner { int x; }; }\n",
        "void fn2(void) { for (int i = 0; i < 2; i++) {} }\n"};
    size_t si;
    for (si = 0; si < sizeof(oom_snippets) / sizeof(oom_snippets[0]); si++) {
      cdd_cst_tree_t *otree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(oom_snippets[si]), &otree));
      for (k = 1; k <= 250; k++) {
        cdd_cst_scope_env_t *oom_env = NULL;
        cdd_c_error_t orc;
        g_cdd_alloc_fail = k;
        orc = cdd_cst_build_semantic_info_ex(otree, inc_dirs, 2, &oom_env);
        g_cdd_alloc_fail = 0;
        if (orc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(oom_env));
        }
      }
      for (k = 1; k <= 40; k++) {
        cdd_cst_scope_env_t *oom_env = NULL;
        cdd_c_error_t orc;
        g_cdd_strdup_fail = k;
        orc = cdd_cst_build_semantic_info_ex(otree, inc_dirs, 2, &oom_env);
        g_cdd_strdup_fail = 0;
        if (orc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(oom_env));
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(otree));
    }
  }
#endif

  /* Additional enum, declarator, synthetic token, and include-depth cases */
  {
    cdd_cst_tree_t *etree = NULL;
    cdd_cst_scope_env_t *eenv = NULL;
    cdd_token_t *etok = NULL;
    const char *extra_src =
        "enum EExtra {\n"
        "  EE_OPEN = (),\n"
        "  EE_BUP = 0B101,\n"
        "  EE_BBAD = 0b12,\n"
        "  EE_NCHAR = -'a',\n"
        "  EE_ESC = '\\n',\n"
        "  EE_UNK = NO_SUCH_ENUM,\n"
        "  EE_PLUS = ((+3)),\n"
        "  EE_MINUS_ONLY = -\n"
        "};\n"
        "int g_brace_init = { 1 };\n"
        "int g_chain = 1 = 2;\n"
        "struct SBit { int bf : 1 : 2; int arr[1234567890123456789012345]; };\n"
        "void f_anon_p(char) {}\n"
        "void f_loops(int i) {\n"
        "  for (; ; ) { break; }\n"
        "  for (i = 0; ; ) { break; }\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(extra_src), &etree));
    /* Append direct IDENTIFIER token to first enum block */
    if (etree->root->num_children > 0 &&
        etree->root->children[0].kind == CDD_CST_CHILD_NODE) {
      cdd_cst_node_t *enode = etree->root->children[0].val.node;
      size_t ci;
      for (ci = 0; ci < enode->num_children; ci++) {
        if (enode->children[ci].kind == CDD_CST_CHILD_NODE &&
            enode->children[ci].val.node->kind == CDD_CST_BLOCK) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_create_token(etree, CDD_TOKEN_IDENTIFIER,
                                         "EE_DIRECT", &etok));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(
                                       enode->children[ci].val.node, etok));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_create_token(etree, CDD_TOKEN_ASSIGN, "=", &etok));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(
                                       enode->children[ci].val.node, etok));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_create_token(etree, CDD_TOKEN_LPAREN, "(", &etok));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(
                                       enode->children[ci].val.node, etok));
          break;
        }
      }
    }
    /* Append synthetic CASE and DEFAULT unknown statement nodes */
    {
      cdd_cst_node_t *un1 = NULL;
      cdd_cst_node_t *un2 = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un1));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_create_token(etree, CDD_TOKEN_KEYWORD_CASE, "case", &etok));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un1, etok));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(etree->root, un1));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un2));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(etree, CDD_TOKEN_KEYWORD_DEFAULT,
                                     "default", &etok));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un2, etok));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(etree->root, un2));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(etree, NULL, 0, &eenv));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(eenv));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(etree));
  }

  /* Zero-length token inside struct declaration */
  {
    cdd_cst_tree_t *ztree = NULL;
    cdd_cst_scope_env_t *zenv = NULL;
    cdd_token_t *zt = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("struct Z { int a; } zv;"),
                            &ztree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(ztree, CDD_TOKEN_OTHER, "", &zt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_replace_token_child(
                                 ztree->root->children[0].val.node, 1, zt));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(ztree, NULL, 0, &zenv));
    zenv->bound_tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ztree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(zenv));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    cdd_cst_tree_t *st_rec = NULL;
    cdd_cst_node_t *tr_decl = NULL;
    cdd_cst_scope_env_t *e_edge = NULL;
    const char *edge_c = "void f(struct SemRec sv) {}\n"
                         "__attribute__ int g_attr_no_paren;\n"
                         "int proto0();\n"
                         "int arr_expr[2 + 1];\n"
                         "long struct LTag { int a; };\n"
                         "void unbal(int a { }\n"
                         "struct SNoSemi { int a; }";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(edge_c), &st_rec));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_DECLARATION, &tr_decl));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(st_rec->root, tr_decl));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(st_rec, &e_edge));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(e_edge));
    for (sf = 1; sf <= 120; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info(st_rec, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(st_rec));

    for (sf = 1; sf <= 1500; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  remove("sem_test_a.h");
  remove("sem_test_b.h");
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_semantic_remaining_edge_branches.
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_remaining_edge_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  const char *inc_dirs[1];
  int i;

  inc_dirs[0] = ".";

  /* 1. External header with function + for-init (hits is_external=1 &
     bind_ast=0) plus 9-deep include chain (hits depth >= MAX_INCLUDE_DEPTH)
        plus >64 unique headers (hits num_visited >= MAX_VISITED_HEADERS) */
  {
    char dname[32];
    char dbody[128];
    for (i = 0; i < 10; i++) {
      FILE *fd = NULL;
      CDD_SNPRINTF(dname, sizeof(dname), "sem_dep_%d.h", i);
      if (i < 9) {
        CDD_SNPRINTF(dbody, sizeof(dbody),
                     "#include \"sem_dep_%d.h\"\n"
                     "int ext_fn_%d(int a) { for (int j = 0; j < a; j++) {} "
                     "return a; }\n",
                     i + 1, i);
      } else {
        CDD_SNPRINTF(dbody, sizeof(dbody), "int ext_leaf;\n");
      }
#if defined(_MSC_VER)
      ASSERT_EQ(0, fopen_s(&fd, dname, "wb"));
#else
      fd = fopen(dname, "wb");
#endif
      ASSERT(fd != NULL);
      ASSERT_EQ(strlen(dbody), fwrite(dbody, 1, strlen(dbody), fd));
      fclose(fd);
    }

    {
      char many_inc[4096];
      size_t mpos = 0;
      char hname[32];
      mpos += (size_t)CDD_SNPRINTF(many_inc + mpos, sizeof(many_inc) - mpos,
                                   "#include \"sem_dep_0.h\"\n"
                                   "#include MACRO_INC\n"
                                   "#define SOME_MACRO 1\n");
      for (i = 0; i < 66; i++) {
        FILE *fh = NULL;
        CDD_SNPRINTF(hname, sizeof(hname), "sem_vh_%d.h", i);
#if defined(_MSC_VER)
        ASSERT_EQ(0, fopen_s(&fh, hname, "wb"));
#else
        fh = fopen(hname, "wb");
#endif
        ASSERT(fh != NULL);
        ASSERT_EQ(10, fwrite("int vh_x;\n", 1, 10, fh));
        fclose(fh);
        mpos += (size_t)CDD_SNPRINTF(many_inc + mpos, sizeof(many_inc) - mpos,
                                     "#include \"%s\"\n", hname);
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(many_inc), &tree));
      /* Also test num_include_dirs == 0 with non-NULL include_dirs */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, inc_dirs, 0, &env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
      env = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
      env = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      for (i = 0; i < 66; i++) {
        CDD_SNPRINTF(hname, sizeof(hname), "sem_vh_%d.h", i);
        remove(hname);
      }
    }
    for (i = 0; i < 10; i++) {
      CDD_SNPRINTF(dname, sizeof(dname), "sem_dep_%d.h", i);
      remove(dname);
    }
  }

  /* 1b. Synthetic tree with base_tokens == NULL and PREPROC_DIRECTIVE child */
  {
    cdd_cst_tree_t *ntree = (cdd_cst_tree_t *)calloc(1, sizeof(cdd_cst_tree_t));
    cdd_cst_node_t *nroot = NULL;
    cdd_cst_node_t *npd = NULL;
    ASSERT(ntree != NULL);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &nroot));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &npd));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(nroot, npd));
    ntree->root = nroot;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(ntree, &env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
    env = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ntree));
  }

  /* 2. Specifier buffer cap, trailing __attribute__, enum edges, unnamed fn
     ptr, unclosed bracket, large enum (>256 tokens), long identifiers, struct
        with >32 pre-tokens & >64 post-tokens, struct followed by function */
  {
    char big_src[16384];
    char long_inc[300];
    size_t p = 0;
    char id125[130];
    memset(id125, 'Q', 125);
    id125[125] = '\0';

    /* Long specifier > 128 bytes */
    for (i = 0; i < 20; i++) {
      p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p,
                                "const volatile ");
    }
    p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p, "int g_cv;\n");

    /* Unnamed fn-ptr declarator (top-level UNKNOWN), long leading id */
    p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p,
                              "int (*)(int);\n"
                              "void f_fp(int (*)(int)) {}\n"
                              "%s g_unknown_ty;\n",
                              id125);
    {
      char id132[136];
      memset(id132, 'Z', 132);
      id132[132] = '\0';
      p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p,
                                "int (*fp_%s)(int);\n"
                                "int var_%s;\n"
                                "struct tag_%s { int m; };\n",
                                id132, id132, id132);
    }

    /* Enum with hex 0x10, >256 tokens, long id, negative enum ref, >60-digit
     * num */
    p += (size_t)CDD_SNPRINTF(
        big_src + p, sizeof(big_src) - p,
        "enum EBig { EB0 = 3, EB_HX = 0x10, EB_NEG = -EB0, EB_DEC = 123, "
        "EB_BIG = "
        "12345678901234567890123456789012345678901234567890123456789012345, "
        "EB_R = %s, %s = 1",
        id125, id125);
    for (i = 0; i < 140; i++) {
      p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p, ", E_%d", i);
    }
    p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p, " };\n");

    /* Struct with >32 pre-tokens and >64 post-tokens, plus struct * non-id,
       plus struct without trailing unknown before function */
    for (i = 0; i < 35; i++) {
      p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p, "const ");
    }
    p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p,
                              "struct SMany { int a; } v0");
    for (i = 1; i < 40; i++) {
      p += (size_t)CDD_SNPRINTF(big_src + p, sizeof(big_src) - p, ", v%d", i);
    }
    p += (size_t)CDD_SNPRINTF(
        big_src + p, sizeof(big_src) - p,
        ";\n"
        "struct { int x; }\n"
        "void f_after_agg(void) { if (1) { } else { } }\n");

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_src), &tree));

    /* Synthetic node & token attachments for malformed lexer/AST edge cases */
    {
      cdd_token_t *tk = NULL;
      cdd_cst_node_t *un = NULL;
      cdd_cst_node_t *en = NULL;
      cdd_cst_node_t *eblk = NULL;
      cdd_cst_node_t *fn = NULL;
      cdd_cst_node_t *pd = NULL;
      cdd_cst_node_t *sn = NULL;
      cdd_cst_node_t *sblk1 = NULL;
      cdd_cst_node_t *sblk2 = NULL;

      /* 1) Declarator with trailing `__attribute__` in specifiers + non-BLOCK
       * child */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_KEYWORD_INT, "int", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                                    "__attribute__", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un, tk));
      {
        cdd_cst_node_t *uchild = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &uchild));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(un, uchild));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, un));

      /* 1b) Unclosed `[` in declarator */
      un = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_KEYWORD_INT, "int", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "x_tr", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_LBRACKET, "[", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(un, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, un));

      /* 2) Empty CDD_CST_UNKNOWN node (un == 0) */
      un = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, un));

      /* 3) Enum block with E_LP = ( , E_PL = + , '' , '\' , >256 direct tokens
       */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_CLASS_DECLARATION, &en));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(
                                   tree, CDD_TOKEN_KEYWORD_ENUM, "enum", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(en, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &eblk));
      /* Leading ',' and ')' */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ")", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      /* E_PL = + , E_MN = - , E_C2 = '' , E_C3 = '\' , then E_LP = ( last */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "E_PL", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_ASSIGN, "=", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_PLUS, "+", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "E_MN", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_ASSIGN, "=", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_MINUS, "-", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "E_C2", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_ASSIGN, "=", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token_len(tree, CDD_TOKEN_CHAR, "''", 2, &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "E_C3", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_ASSIGN, "=", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token_len(tree, CDD_TOKEN_CHAR, "'\\'", 3, &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));

      for (i = 0; i < 260; i++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(en, eblk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, en));

      /* 3b) Dedicated enum block with `E_LP = (` as final token (n == 1) */
      en = NULL;
      eblk = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_CLASS_DECLARATION, &en));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(
                                   tree, CDD_TOKEN_KEYWORD_ENUM, "enum", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(en, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &eblk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "E_LP2", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_ASSIGN, "=", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(eblk, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(en, eblk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, en));

      /* 4) Struct with >32 pre-tokens, non-BLOCK child, 2 BLOCKs, >64
       * post-tokens */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_CLASS_DECLARATION, &sn));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_create_token(tree, CDD_TOKEN_KEYWORD_STRUCT, "struct", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(sn, tk));
      for (i = 0; i < 35; i++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_STAR, "*", &tk));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(sn, tk));
      }
      {
        cdd_cst_node_t *s_unk = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &s_unk));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(sn, s_unk));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &sblk1));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &sblk2));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(sn, sblk1));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(sn, sblk2));
      for (i = 0; i < 66; i++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(sn, tk));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, sn));

      /* 5) Function with unmatched ']' inside param list and `for + ...` */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &fn));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_KEYWORD_INT, "int", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "f_ub", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_RBRACKET, "]", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ")", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, fn));

      fn = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &fn));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "for", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_PLUS, "+", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_NUMBER, "1", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_SEMICOLON, ";", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(fn, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, fn));

      /* 6) Preproc directive variants: empty, child node, non-include,
            unclosed quote, and >=256-byte header path */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &pd));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, pd));

      pd = NULL;
      un = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &pd));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &un));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(pd, un));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, pd));

      pd = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &pd));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(tree, CDD_TOKEN_OTHER,
                                                    "#pragma once", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(pd, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, pd));

      pd = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &pd));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(tree, CDD_TOKEN_PREPROC_INCLUDE,
                                     "#include \"unclosed", &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(pd, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, pd));

      memset(long_inc, 'h', sizeof(long_inc) - 1);
      memcpy(long_inc, "#include \"", 10);
      long_inc[sizeof(long_inc) - 2] = '"';
      long_inc[sizeof(long_inc) - 1] = '\0';
      pd = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_PREPROC_DIRECTIVE, &pd));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_create_token(tree, CDD_TOKEN_PREPROC_INCLUDE, long_inc, &tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(pd, tk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, pd));

      {
        cdd_cst_tree_t *cond_t = NULL;
        static const char k_cond_cov[] =
            "#ifndef SEM_COND_COV_H\n"
            "#define SEM_COND_COV_H\n"
            "#include \"sem_edge_sub.h\"\n"
            "#undef SEM_U\n"
            "@\n"
            "{ int b_only = 0; }\n"
            ";;\n"
            "return 0;\n"
            "unknown_sym = 1;\n"
            "int ;\n"
            "struct InCondBlk { int m; };\n"
            "typedef int sem_cond_td_t;\n"
            "int sem_cond_proto(sem_cond_td_t v);\n"
            "int unterm_before_undef\n"
            "#undef SEM_U2\n"
            "int sym_at @ 1;\n"
            "int unterm_before_pp\n"
            "#endif\n"
            "#ifdef SEM_UNCLOSED_COND\n"
            "int eof_no_semi\n";
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cond_cov), &cond_t));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info_ex(cond_t, inc_dirs, 1, &env));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
        env = NULL;
#ifdef CDD_BUILD_TESTS
        {
          int csf;
          for (csf = 1; csf <= 500; csf++) {
            cdd_cst_scope_env_t *c_env = NULL;
            cdd_c_error_t c_rc;
            g_cdd_sem_fail_step = csf;
            c_rc = cdd_cst_build_semantic_info_ex(cond_t, inc_dirs, 1, &c_env);
            g_cdd_sem_fail_step = 0;
            if (c_rc == CDD_C_SUCCESS) {
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(c_env));
              break;
            }
          }
        }
#endif
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(cond_t));
      }
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
    env = NULL;

    /* Also test tree->base_tokens != NULL with tree->root == NULL */
    {
      cdd_cst_node_t *saved_root = tree->root;
      tree->root = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
      env = NULL;
      tree->root = saved_root;
    }

#ifdef CDD_BUILD_TESTS
    {
      int sf;
      for (sf = 1; sf <= 2000; sf++) {
        cdd_cst_scope_env_t *s_env = NULL;
        cdd_c_error_t s_rc;
        g_cdd_sem_fail_step = sf;
        s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &s_env);
        g_cdd_sem_fail_step = 0;
        if (s_rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
          break;
        }
      }
      /* Synthetic DECLARATION + TYPE_SPECIFIER + BLOCK step-fail sweep */
      {
        cdd_cst_tree_t *st =
            (cdd_cst_tree_t *)calloc(1, sizeof(cdd_cst_tree_t));
        cdd_cst_node_t *sr = NULL, *sb = NULL, *sd = NULL, *sts = NULL,
                       *sid1 = NULL, *sid2 = NULL;
        cdd_token_t *st1 = NULL, *st2 = NULL;
        ASSERT(st != NULL);
        g_cdd_last_alloc_err =
            cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &sr);
        st->root = sr;
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_BLOCK, &sb);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(sr, sb);
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_DECLARATION, &sd);
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &sid1);
        g_cdd_last_alloc_err =
            cdd_cst_create_token_len(st, CDD_TOKEN_IDENTIFIER, "v1", 2, &st1);
        g_cdd_last_alloc_err = cdd_cst_append_child_token(sid1, st1);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(sd, sid1);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(sb, sd);
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &sts);
        g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &sid2);
        g_cdd_last_alloc_err =
            cdd_cst_create_token_len(st, CDD_TOKEN_IDENTIFIER, "S1", 2, &st2);
        g_cdd_last_alloc_err = cdd_cst_append_child_token(sid2, st2);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(sts, sid2);
        g_cdd_last_alloc_err = cdd_cst_append_child_node(sb, sts);
        {
          cdd_cst_node_t *spc = NULL;
          g_cdd_last_alloc_err =
              cdd_cst_alloc_node(CDD_CST_PREPROC_CONDITIONAL, &spc);
          g_cdd_last_alloc_err = cdd_cst_append_child_node(sr, spc);
        }
        for (sf = 1; sf <= 20; sf++) {
          cdd_cst_scope_env_t *s_env = NULL;
          cdd_c_error_t s_rc;
          g_cdd_sem_fail_step = sf;
          s_rc = cdd_cst_build_semantic_info(st, &s_env);
          g_cdd_sem_fail_step = 0;
          if (s_rc == CDD_C_SUCCESS) {
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
            break;
          }
        }
        g_cdd_last_alloc_err = cdd_cst_tree_free(st);
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies guarded header aggregate typedefs, nested anonymous unions,
 * multi-declarator flexible array fields, inline helper functions, `extern "C"`
 * blocks, and `~` enum expressions in `cdd_cst_semantic.c`.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_guarded_headers_and_nested_aggregates(void) {
  static const char *const k_guarded_lines[] = {
      "#ifndef GUARDED_H\n",
      "#define GUARDED_H\n",
      "#ifdef __cplusplus\n",
      "extern \"C\" {\n",
      "#endif\n",
      "typedef struct { int a; union { void *p; double number; } u; } jv;\n",
      "typedef struct inst { int op; } inst;\n",
      "typedef struct block { inst *first; inst *last; } block;\n",
      "struct dirtree { char again, name[]; };\n",
      "struct ext_blk { ext_unknown_t *first; ext_unknown_t second; };\n",
      "struct edge_mems { unk_single; *bad_m; mac_m(1); int; };\n",
      "enum TildeEn { TE_BASE = 2, TE_NOT = ~0x40, TE_CH = ~'A', ",
      "TE_REF = ~(TE_BASE) };\n",
      "static const int k_brace_arr[] = { 1, 2 };\n",
      "extern \"C\" { typedef int inner_ec_td_t; }\n",
      "extern \"C\" int ext_c_proto(void);\n",
      "static int helper(void) { return 0; }\n",
      "{ int naked_pp_blk_var = 1; }\n",
      "static x { int a; }\n",
      "extern x { int b; }\n",
      "struct TwoBlk { int m; } { int b; }\n",
      "struct UncOther { int m; } @;\n",
      "struct CapPost { int m; } p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,p10,p11,p12,",
      "p13,p14,p15,p16,p17,p18,p19,p20,p21,p22,p23,p24,p25,p26,p27,p28,p29,",
      "p30,p31,p32;\n",
      "int u0,u1,u2,u3,u4,u5,u6,u7,u8,u9,u10,u11,u12,u13,u14,u15,u16,u17,u18,",
      "u19,u20,u21,u22,u23,u24,u25,u26,u27,u28,u29,u30,u31,u32,u33,u34,u35,",
      "u36,u37,u38,u39,u40,u41,u42,u43,u44,u45,u46,u47,u48,u49,u50,u51,u52,",
      "u53,u54,u55,u56,u57,u58,u59,u60,u61,u62,u63,u64;\n",
      "typedef int stack_ptr;\n",
      "struct UnclosedBeforeEndif { int m; }\n",
      "#ifdef __cplusplus\n",
      "}\n",
      "#endif\n",
      "#endif\n"};
  char hdr_buf[2560];
  size_t pos = 0;
  size_t li;
  static const char *const k_tu_lines[] = {
      "#include \"sem_guarded_repro.h\"\n",
      "int **pp_dbl;\n",
      "extern fn_impl_int(void) { return 0; }\n",
      "int __cdecl fn_cc(void) { return 0; }\n",
      "int ",
      "f2345678901234567890123456789012345678901234567890123456789012345678",
      "90123456789012345678901234567890123456789012345678901234567890(void) ",
      "{ return 0; }\n",
      "extern \"C\" { typedef long top_ec_td_t; }\n",
      "extern non_str { int z; }\n",
      "extern;\nstruct;\n",
      "void for_edges(void) {\n",
      "  for (int x) { }\n",
      "  for (int; ;) { }\n",
      "}\n",
      "void use_jv(jv v, struct dirtree *dt) {\n",
      "  double d = v.u.number;\n",
      "  char *nm = dt->name;\n",
      "  (void)d; (void)nm;\n",
      "}\n"};
  char tu_src[1024];
  size_t tpos = 0;
  const char *inc_dirs[1];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  cdd_token_list_t *expr_toks = NULL;
  char eval_ty[128];

  for (li = 0; li < sizeof(k_guarded_lines) / sizeof(k_guarded_lines[0]);
       li++) {
    size_t l = strlen(k_guarded_lines[li]);
    memcpy(hdr_buf + pos, k_guarded_lines[li], l);
    pos += l;
  }
  hdr_buf[pos] = '\0';
  for (li = 0; li < sizeof(k_tu_lines) / sizeof(k_tu_lines[0]); li++) {
    size_t l = strlen(k_tu_lines[li]);
    memcpy(tu_src + tpos, k_tu_lines[li], l);
    tpos += l;
  }
  tu_src[tpos] = '\0';

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("sem_guarded_repro.h", hdr_buf));
  inc_dirs[0] = ".";

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(tu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &env));

  /* Verify `jv`, `stack_ptr`, `block`, `helper`, `top_ec_td_t`, `inner_ec_td_t`
   */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "jv", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "stack_ptr", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("int", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "block", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("struct block", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "helper", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("int", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "ext_c_proto",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "inner_ec_td_t",
                                        CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "top_ec_td_t",
                                        CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "TE_NOT",
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym));
  ASSERT_EQ((long)(~0x40), sym->enum_value);

  /* Verify `dirtree` has both `again` ("char") and `name` ("char *") */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "dirtree",
                                        CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL && sym->fields->next != NULL);
  ASSERT_STR_EQ("again", sym->fields->name);
  ASSERT_STR_EQ("char", sym->fields->type_str);
  ASSERT_STR_EQ("name", sym->fields->next->name);
  ASSERT_STR_EQ("char *", sym->fields->next->type_str);

  /* Verify `ext_blk` unknown-typedef fields */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "ext_blk",
                                        CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL && sym->fields->next != NULL);
  ASSERT_STR_EQ("ext_unknown_t *", sym->fields->type_str);
  ASSERT_STR_EQ("ext_unknown_t", sym->fields->next->type_str);

  /* Verify nested `.a` and `.u.number` on `jv` via type evaluator */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_add_symbol(
                               env, "g_jv_val", CDD_CST_SYMBOL_VARIABLE, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_symbol_set_type(env->current_scope->symbols, "jv"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_lexer_tokenize(az_span_create_from_str("g_jv_val.a"), &expr_toks));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_tokens_type(env, env->global_scope, expr_toks->tokens,
                                     expr_toks->size, 0, eval_ty,
                                     sizeof(eval_ty), NULL));
  ASSERT_STR_EQ("int", eval_ty);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(expr_toks));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_lexer_tokenize(az_span_create_from_str("g_jv_val.u.number"),
                               &expr_toks));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_tokens_type(env, env->global_scope, expr_toks->tokens,
                                     expr_toks->size, 0, eval_ty,
                                     sizeof(eval_ty), NULL));
  ASSERT_STR_EQ("double", eval_ty);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(expr_toks));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));

  /* Synthetic tree & unclosed-#ifdef edge branches */
  {
    cdd_cst_tree_t *syn_t = NULL;
    cdd_cst_node_t *id_n = NULL;
    cdd_cst_node_t *sub_n = NULL;
    cdd_cst_node_t *decl_n = NULL;
    cdd_cst_node_t *ts_n = NULL;
    cdd_cst_node_t *ec_fn = NULL;
    cdd_token_t *tk_ext = NULL;
    cdd_token_t *tk_str = NULL;
    cdd_cst_scope_env_t *u_env = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#ifdef U\nstruct SIf {\n#ifdef F\nint c;;\n"
                                "#endif\n};\nstruct Unc { int m; }"),
                            &syn_t));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(id_n, sub_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(syn_t, CDD_TOKEN_KEYWORD_EXTERN, "extern",
                                   &tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(syn_t, CDD_TOKEN_STRING, "\"C\"", &tk_str));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(decl_n, tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(decl_n, id_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &ts_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &ec_fn));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ec_fn, tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ec_fn, tk_str));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, decl_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, ts_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, ec_fn));
    {
      cdd_token_list_t *saved_bt = syn_t->base_tokens;
      syn_t->base_tokens = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(syn_t, &u_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
      u_env = NULL;
      syn_t->base_tokens = saved_bt;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(syn_t, NULL, 0, &u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(syn_t));

    /* Zero-length non-semicolon tokens before `;` and after `struct { }` inside
       #ifdef */
    syn_t = NULL;
    u_env = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include \"no_inc_dirs.h\"\n"
                                "#ifdef Z\nstruct ZAg { int m; } zpost;\n"
                                "only_one;\n#endif\n"),
                            &syn_t));
    {
      size_t bi;
      for (bi = 0; bi < syn_t->base_tokens->size; bi++) {
        cdd_token_t *bt = &syn_t->base_tokens->tokens[bi];
        if ((bt->length == 5 && memcmp(bt->start, "zpost", 5) == 0) ||
            (bt->kind == CDD_TOKEN_SEMICOLON &&
             bi + 2 >= syn_t->base_tokens->size)) {
          bt->length = 0;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(syn_t, NULL, 0, &u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(syn_t));
  }

  /* Zero-length wiped token child directly inside CDD_CST_PREPROC_CONDITIONAL
   */
  {
    cdd_cst_tree_t *pt = NULL;
    cdd_cst_scope_env_t *p_env = NULL;
    cdd_cst_node_t *cond = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#ifdef FOO\nint x;\n#endif\n"),
                                           &pt));
    ASSERT(pt->root->num_children > 0 &&
           pt->root->children[0].kind == CDD_CST_CHILD_NODE);
    cond = pt->root->children[0].val.node;
    ASSERT(cond->kind == CDD_CST_PREPROC_CONDITIONAL && cond->num_children > 0);
    ASSERT(cond->children[0].kind == CDD_CST_CHILD_TOKEN);
    cond->children[0].val.token->length = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(pt, NULL, 0, &p_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(p_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(pt));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 600; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
    for (sf = 1; sf <= 400; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_alloc_fail = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &s_env);
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  remove("sem_guarded_repro.h");
  PASS();
}

/**
 * @brief Verifies multi-token declaration-specifier lookahead, wrapper and
 * attribute macro unwrapping (`ALWAYS_INLINE`, `FAST_FUNC`, `ALIGNED(16)`,
 * `LZMA_API(type)`, `NCURSES_EXPORT(char *)`), post-pointer CVR qualifiers,
 * standard C/POSIX typedefs, and wide pointer built-in return types.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_spec_lookahead_and_builtins(void) {
  static const char *const k_s1 =
      "typedef int my_known_td_t;\n"
      "_Pragma(\"pack(1)\") _Alignas(16) __aligned(16) time_t g_tm;\n"
      "static ALWAYS_INLINE char *prefix(const char *s, const char *p) {\n"
      "  return (char *)s;\n"
      "}\n"
      "const char * FAST_FUNC bb_basename(const char *name) { return name; }\n"
      "char * const __attribute__((pure)) fn_post_cvr(void) { return 0; }\n";
  static const char *const k_s2 =
      "ALIGNED(16) char *fn_aligned_attr(void) { return 0; }\n"
      "LZMA_API(int) lzma_code(void) { return 0; }\n"
      "NCURSES_EXPORT(char *) tigetstr(const char *s) { return (char *)s; }\n"
      "CUSTOM_LEADING_MACRO const my_known_td_t *fn_custom_td(void) {\n"
      "  return 0;\n"
      "}\n";
  static const char *const k_s3 =
      "CUSTOM_LEADING_MACRO struct TagL *fn_custom_st(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO union UniL *fn_custom_un(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO unsigned long *fn_custom_ul(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO int *fn_custom_int(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO __int128 *fn_custom_i128(void) { return 0; }\n"
      "UNKNOWN_ONLY_MACRO *fn_unk_only(void) { return 0; }\n"
      "UNKNOWN_FN_MACRO(foo + bar) fn_bad_wrap(void) { return 0; }\n";
  static const char *const k_s4 =
      "CUSTOM_LEADING_MACRO "
      "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL"
      "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL "
      "*fn_over120(void) { return 0; }\n"
      "UNCLOSED_WRAP(int unclosed_x;\n";
  char k_src[2048];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  char eval_ty[128];
  int is_ty = 0;

  CDD_SNPRINTF(k_src, sizeof(k_src), "%s%s%s%s", k_s1, k_s2, k_s3, k_s4);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(tree, &env));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "prefix", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "bb_basename",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_post_cvr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *const", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_aligned_attr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "lzma_code",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("int", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "tigetstr", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_custom_td",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const my_known_td_t *", sym->type_str);

  /* Verify `wcschr(...)` evaluates to `wchar_t *` in `cdd_cst_type_eval` */
  {
    cdd_cst_tree_t *et = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("wcschr(ws, 0)"), &et));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_eval_tokens_type(
                  env, env->global_scope, et->base_tokens->tokens,
                  et->base_tokens->size, CDD_CST_TYPE_MODE_RVALUE, eval_ty,
                  sizeof(eval_ty), &is_ty));
    ASSERT_STR_EQ("wchar_t *", eval_ty);
    ASSERT_EQ(0, is_ty);
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 20; fk++) {
        cdd_c_error_t trc;
        g_cdd_te_fail_step = fk;
        trc = cdd_cst_eval_tokens_type(
            env, env->global_scope, et->base_tokens->tokens,
            et->base_tokens->size, CDD_CST_TYPE_MODE_RVALUE, eval_ty,
            sizeof(eval_ty), &is_ty);
        g_cdd_te_fail_step = 0;
        if (trc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 350; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info(tree, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Verifies `-I` header qualifier/attribute `#define` indexing (`3.3`)
 * and multi-hop (`>= 2` depth) transitive `#include` discovery with cycle
 * protection and including-header-directory priority (`3.4`).
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_header_qual_macros_and_multihop(void) {
  char hdr_q[2048];
  size_t qpos = 0;
  int qi;
  const char *inc_dirs[2];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  static const char *const k_tu_parts[] = {
      "#include \"sed_hop.h\"\n"
      "#include \"server_hop.h\"\n"
      "#include \"qual_defs.h\"\n"
      "#include \"cyc_a.h\"\n"
      "#ifdef LOCAL_QUAL_G\n"
      "#define my_local_cond_q __inline\n"
      "#endif\n"
      "const char * my_attr_qual bb_custom_base(const char *name) {\n"
      "  return name;\n"
      "}\n",
      "char * my_empty_qual fn_empty_q(void) { return 0; }\n"
      "idx_t * my_chained_qual fn_idx_ptr(void) { return 0; }\n"
      "void (* my_local_cond_q g_fp_qual)(int);\n"
      "int (**g_fp_dbl)(int);\n"
      "char * my_empty_qual * g_pp_emp;\n"
      "char * my_attr_qual g_p_qm;\n"
      "int * volatile g_p_vol;\n"
      "int my_empty_qual;\n"
      "int (*)(int);\n"
      "void f_for_fp(void) { for (int (**; 0; ) {} for (int (*f; 0; ) {} "
      "for (int (*; 0; ) {} }\n"
      "struct OuterTagA { struct __cdd_anon_tag_77 { int m; }; int b; };\n"};
  char k_tu_src[1024];
  CDD_SNPRINTF(k_tu_src, sizeof(k_tu_src), "%s%s", k_tu_parts[0],
               k_tu_parts[1]);

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_sem_mh/dir1/sub"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_sem_mh/dir2"));

  /* Build >18 qualifier macros in `qual_defs.h` to exercise table growth,
     duplicate re-indexing, empty object-like `#define`, chained `#define`,
     function-like `#define`, and non-qualifier `#define`. */
  qpos += (size_t)CDD_SNPRINTF(
      hdr_q + qpos, sizeof(hdr_q) - qpos,
      "#define\n"
      "#\tdefine\t123\n"
      "#define "
      "llllllllllllllllllllllllllllllllllllllllllllllllll"
      "lllllllllllllllllllllllllllllllllllllllllllllll const\n"
      "#define GUARD_ONE_H\n"
      "#define GUARD_TWO_H_\n"
      "#define GUARD_THREE_INCLUDED\n"
      "#define Q\n"
      "#define my_empty_qual\n"
      "#define my_empty_qual\n"
      "#define my_dup_e2c\n"
      "#define my_dup_e2c const\n"
      "#define my_dup_c2c const\n"
      "#define my_dup_c2c volatile\n");
  qpos += (size_t)CDD_SNPRINTF(
      hdr_q + qpos, sizeof(hdr_q) - qpos,
      "#define my_chained_emp my_empty_qual\n"
      "#define my_bs_lf \\\n  __inline /* a * b */ // trail\n"
      "#define my_bs_cr \\\r\n  const\r\n"
      "#define my_bs_sp const \\ x\n"
      "#define my_sl_q const / 2\n"
      "#define my_attr_sp __attribute__ \t ((pure))\n"
      "#define my_attr_id __attribute__ const\n"
      "#define my_attr_nop __attribute__\n");
  qpos +=
      (size_t)CDD_SNPRINTF(hdr_q + qpos, sizeof(hdr_q) - qpos,
                           "#define my_attr_unc __attribute__((pure)\n"
                           "#define my_attr_qual __attribute__((regparm(3)))\n"
                           "#define my_chained_qual my_attr_qual\n"
                           "#define my_non_qual 42\n"
                           "#define my_fn_like(x) __attribute__((aligned(x)))\n"
                           "#ifdef HDR_COND_Q\n"
                           "#define my_hdr_cond_q __restrict\n"
                           "#endif\n"
                           "#define my_eof_unterm const /* unterm");
  for (qi = 0; qi < 20; qi++) {
    qpos += (size_t)CDD_SNPRINTF(hdr_q + qpos, sizeof(hdr_q) - qpos,
                                 "#define my_q_extra_%d __inline\n", qi);
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir1/qual_defs.h", hdr_q));

  /* Multi-hop chain 1 (`sed.h -> sub/idx.h`, plus shadow test where `sub/idx.h`
     includes `"leaf_idx.h"` residing in `dir1/sub/` rather than `dir2/`). */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sed_hop.h",
                                         "#include \"sub/idx_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sub/idx_hop.h",
                                         "#include \"leaf_idx.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sub/leaf_idx.h",
                                         "typedef long idx_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/leaf_idx.h",
                                         "typedef char idx_t;\n"));

  /* Multi-hop chain 2 (`server_hop.h -> sds_hop.h -> robj_hop.h` with struct
     pointer fields `robj::ptr`, `listNode::value`, `Dl_info::dli_saddr`). */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/server_hop.h",
                                         "#include \"sds_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/sds_hop.h",
                                         "#include \"robj_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir2/robj_hop.h",
                          "struct robj { void *ptr; };\n"
                          "struct listNode { void *value; };\n"
                          "struct Dl_info { void *dli_saddr; };\n"));

  /* Mutual `#include` cycle (`cyc_a.h <-> cyc_b.h`) */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir1/cyc_a.h",
                          "#include \"cyc_b.h\"\ntypedef int cyc_a_t;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_sem_mh/dir1/cyc_b.h",
                    "#include \"../dir1/cyc_a.h\"\ntypedef int cyc_b_t;\n"));

  inc_dirs[0] = "test_sem_mh/dir1";
  inc_dirs[1] = "test_sem_mh/dir2";

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &env));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "bb_custom_base",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_empty_q",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_idx_ptr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("idx_t *", sym->type_str);

  /* `dir1/sub/leaf_idx.h` (`long`) must win over `dir2/leaf_idx.h` (`char`) */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "idx_t", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("long", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "robj", CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL);
  ASSERT_STR_EQ("void *", sym->fields->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "cyc_b_t", CDD_CST_SYMBOL_TYPEDEF, &sym));

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 650; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
    for (sf = 1; sf <= 450; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_alloc_fail = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &s_env);
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* EOF boundary `#define` tokens (`#define   ` and `#define x const \`) */
  {
    cdd_cst_tree_t *et1 = NULL;
    cdd_cst_scope_env_t *ee1 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("#define   "), &et1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(et1, &ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et1));
    et1 = NULL;
    ee1 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#define my_bs_eof const \\"), &et1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(et1, &ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et1));
  }

  remove("test_sem_mh/dir1/qual_defs.h");
  remove("test_sem_mh/dir1/sed_hop.h");
  remove("test_sem_mh/dir1/sub/idx_hop.h");
  remove("test_sem_mh/dir1/sub/leaf_idx.h");
  remove("test_sem_mh/dir1/cyc_a.h");
  remove("test_sem_mh/dir1/cyc_b.h");
  remove("test_sem_mh/dir2/leaf_idx.h");
  remove("test_sem_mh/dir2/server_hop.h");
  remove("test_sem_mh/dir2/sds_hop.h");
  remove("test_sem_mh/dir2/robj_hop.h");
#ifdef _WIN32
  _rmdir("test_sem_mh/dir1/sub");
  _rmdir("test_sem_mh/dir1");
  _rmdir("test_sem_mh/dir2");
  _rmdir("test_sem_mh");
#else
  rmdir("test_sem_mh/dir1/sub");
  rmdir("test_sem_mh/dir1");
  rmdir("test_sem_mh/dir2");
  rmdir("test_sem_mh");
#endif
  PASS();
}

/**
 * @brief Executes the cdd_cst_semantic_suite test suite.
 */
SUITE(cdd_cst_semantic_suite) {
  RUN_TEST(test_cdd_cst_semantic_extract_null);
  RUN_TEST(test_cdd_cst_semantic_scope_basic);
  RUN_TEST(test_cdd_cst_semantic_basic);
  RUN_TEST(test_cdd_cst_semantic_tree);
  RUN_TEST(test_cdd_cst_semantic_errors);
  RUN_TEST(test_cdd_cst_semantic_c_declarations_and_headers);
  RUN_TEST(test_cdd_cst_semantic_remaining_edge_branches);
  RUN_TEST(test_cdd_cst_semantic_guarded_headers_and_nested_aggregates);
  RUN_TEST(test_cdd_cst_semantic_spec_lookahead_and_builtins);
  RUN_TEST(test_cdd_cst_semantic_header_qual_macros_and_multihop);
#ifdef CDD_BUILD_TESTS
  RUN_TEST(test_cdd_cst_semantic_oom);
#endif
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !TEST_CDD_CST_SEMANTIC_H */
