/**
 * @file test_cdd_cst.h
 * @brief Unit tests for CST parsing and emitting roundtrips.
 */

#ifndef TEST_CDD_CST_PARSER_H
#define TEST_CDD_CST_PARSER_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <string.h>
#include <stdlib.h>
#include "classes/parse/cdd_cst_mutate.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "classes/parse/cdd_lexer.h"
#include "classes/emit/cdd_cst_emit.h"
/* clang-format on */

/* Moved extern declarations for C89 compliance */

/**
 * @brief Tests basic roundtrip of CST parsing and emitting.
 *
 * @return The result of the test.
 */
TEST test_cdd_cst_roundtrip_basic(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#include <stdio.h>\n"
                     "/* Comment */\n"
                     "int main() {\n"
                     "  #ifdef _WIN32\n"
                     "    return 1;\n"
                     "  #else\n"
                     "    return 0;\n"
                     "  #endif\n"
                     "}\n"
                     "// end";
  char *out = NULL;
  int rc = cdd_cst_parse(az_span_create_from_str(code), &tree);

  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);
  ASSERT(tree->root != NULL);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);
  ASSERT(out != NULL);

  ASSERT_STR_EQ(code, out);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests roundtrip of macros with CST.
 *
 * @return The result of the test.
 */
TEST test_cdd_cst_roundtrip_macros(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#define MACRO(x) (x + 1)\n"
                     "int var = MACRO(5);";
  char *out = NULL;
  int rc = cdd_cst_parse(az_span_create_from_str(code), &tree);

  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  ASSERT_STR_EQ(code, out);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests CST parsing of asm statements.
 *
 * @return The result of the test.
 */
TEST test_cdd_cst_asm_statement(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void func() {\n"
                     "  __asm__ volatile (\"nop\" : : : \"memory\");\n"
                     "}";
  char *out = NULL;
  int rc = cdd_cst_parse(az_span_create_from_str(code), &tree);

  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);
  ASSERT(tree->root != NULL);

  /* Validate that CDD_CST_ASM_STATEMENT is present */
  {
    cdd_cst_node_t *func = tree->root->children[0].val.node;
    cdd_cst_node_t *block = func->children[func->num_children - 1].val.node;
    cdd_cst_node_t *asm_stmt = NULL;
    size_t i;
    for (i = 0; i < block->num_children; i++) {
      if (block->children[i].kind == CDD_CST_CHILD_NODE &&
          block->children[i].val.node->kind == CDD_CST_ASM_STATEMENT) {
        asm_stmt = block->children[i].val.node;
        break;
      }
    }
    ASSERT(asm_stmt != NULL);
  }

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);
  ASSERT(out != NULL);

  ASSERT_STR_EQ(code, out);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief CST test suite.
 */
/**
 * @brief test_cdd_cst_cpp_class
 * @return TEST
 */
TEST test_cdd_cst_cpp_class(void) {
  cdd_cst_tree_t *tree = NULL;
  int rc = cdd_cst_parse(az_span_create_from_str("class MyClass { public: int "
                                                 "x; private: int y; };"),
                         &tree);
  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_CST_TRANSLATION_UNIT, tree->root->kind);
  ASSERT_EQ(1, tree->root->num_children); /* Class */
  ASSERT_EQ(CDD_CST_CHILD_NODE, tree->root->children[0].kind);
  ASSERT_EQ(CDD_CST_CLASS_DECLARATION, tree->root->children[0].val.node->kind);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief test_cdd_cst_cpp_methods
 * @return TEST
 */
TEST test_cdd_cst_cpp_methods(void) {
  cdd_cst_tree_t *tree = NULL;
  int rc = cdd_cst_parse(
      az_span_create_from_str("class MyClass { \n"
                              "  MyClass() {} \n"
                              "  ~MyClass() {} \n"
                              "  MyClass& operator=(const MyClass& o) {} \n"
                              "};"),
      &tree);
  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_CST_TRANSLATION_UNIT, tree->root->kind);
  ASSERT_EQ(1, tree->root->num_children); /* Class */
  {
    cdd_cst_node_t *cls = tree->root->children[0].val.node;
    cdd_cst_node_t *blk = NULL;
    int has_ctor = 0, has_dtor = 0, has_op = 0;
    size_t i;
    for (i = 0; i < cls->num_children; i++) {
      if (cls->children[i].kind == CDD_CST_CHILD_NODE &&
          cls->children[i].val.node->kind == CDD_CST_BLOCK) {
        blk = cls->children[i].val.node;
        break;
      }
    }
    ASSERT(blk != NULL);
    for (i = 0; i < blk->num_children; i++) {
      if (blk->children[i].kind == CDD_CST_CHILD_NODE) {
        enum cdd_cst_node_kind_t k = blk->children[i].val.node->kind;
        printf("Found node kind %d in block\n", k);
        if (k == CDD_CST_CONSTRUCTOR)
          has_ctor = 1;
        if (k == CDD_CST_DESTRUCTOR)
          has_dtor = 1;
        if (k == CDD_CST_OPERATOR_OVERLOAD)
          has_op = 1;
      }
    }
    ASSERT(has_ctor);
    ASSERT(has_dtor);
    ASSERT(has_op);
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_cpp_exceptions.
 * @return Greatest test result.
 */
TEST test_cdd_cst_cpp_exceptions(void) {
  const char *code = "void func() noexcept {\n"
                     "  try {\n"
                     "    throw 1;\n"
                     "  } catch (int e) {\n"
                     "    throw;\n"
                     "  }\n"
                     "}\n";
  cdd_cst_tree_t *tree = NULL;
  int rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_CST_TRANSLATION_UNIT, tree->root->kind);
  ASSERT_EQ(1, tree->root->num_children); /* Function definition */

  {
    cdd_cst_node_t *func = tree->root->children[0].val.node;
    int has_noexcept = 0;
    int has_try = 0;
    size_t i, j, k;

    for (i = 0; i < func->num_children; i++) {
      if (func->children[i].kind == CDD_CST_CHILD_NODE) {
        cdd_cst_node_t *child = func->children[i].val.node;
        if (child->kind == CDD_CST_NOEXCEPT_SPECIFIER)
          has_noexcept = 1;
        if (child->kind == CDD_CST_BLOCK) {
          for (j = 0; j < child->num_children; j++) {
            if (child->children[j].kind == CDD_CST_CHILD_NODE) {
              cdd_cst_node_t *stmt = child->children[j].val.node;
              if (stmt->kind == CDD_CST_TRY_BLOCK) {
                int has_throw = 0;
                int has_catch = 0;
                has_try = 1;
                for (k = 0; k < stmt->num_children; k++) {
                  if (stmt->children[k].kind == CDD_CST_CHILD_NODE) {
                    cdd_cst_node_t *try_child = stmt->children[k].val.node;
                    if (try_child->kind == CDD_CST_BLOCK) {
                      /* Inside try block, there should be a throw */
                      size_t m;
                      for (m = 0; m < try_child->num_children; m++) {
                        if (try_child->children[m].kind == CDD_CST_CHILD_NODE &&
                            try_child->children[m].val.node->kind ==
                                CDD_CST_THROW_EXPRESSION) {
                          has_throw = 1;
                        }
                      }
                    } else if (try_child->kind == CDD_CST_CATCH_BLOCK) {
                      has_catch = 1;
                    }
                  }
                }
                ASSERT(has_throw);
                ASSERT(has_catch);
              }
            }
          }
        }
      }
    }
    ASSERT(has_noexcept);
    ASSERT(has_try);
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_cdd_cst_cpp_namespace.
 * @return Greatest test result.
 */
TEST test_cdd_cst_cpp_namespace(void) {
  const char *code = "using namespace std;\n"
                     "namespace MyLib {\n"
                     "  class A {};\n"
                     "}\n";
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT(tree != NULL);
  ASSERT(tree->root != NULL);

  /* Check root children: USING_DIRECTIVE then NAMESPACE_DECLARATION */
  {
    cdd_cst_node_t *root = tree->root;
    size_t i;
    int using_found = 0;
    int ns_found = 0;
    for (i = 0; i < root->num_children; i++) {
      if (root->children[i].kind == CDD_CST_CHILD_NODE) {
        if (root->children[i].val.node->kind == CDD_CST_USING_DIRECTIVE) {
          using_found = 1;
        } else if (root->children[i].val.node->kind ==
                   CDD_CST_NAMESPACE_DECLARATION) {
          ns_found = 1;
        }
      }
    }
    ASSERT(using_found);
    ASSERT(ns_found);
  }

  {
    ASSERT_EQ(0, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT_STR_EQ(code, out);
    free(out);
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_cpp_template.
 * @return Greatest test result.
 */
TEST test_cdd_cst_cpp_template(void) {
  const char *code = "template <typename T, class U>\n"
                     "class Pair {\n"
                     "  T first;\n"
                     "  U second;\n"
                     "};\n";
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT(tree != NULL);
  ASSERT(tree->root != NULL);

  /* Check root children: TEMPLATE_DECLARATION */
  {
    cdd_cst_node_t *root = tree->root;
    size_t i;
    int template_found = 0;
    for (i = 0; i < root->num_children; i++) {
      if (root->children[i].kind == CDD_CST_CHILD_NODE) {
        if (root->children[i].val.node->kind == CDD_CST_TEMPLATE_DECLARATION) {
          template_found = 1;
        }
      }
    }
    ASSERT(template_found);
  }

  {
    ASSERT_EQ(0, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT_STR_EQ(code, out);
    free(out);
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_cpp_inheritance.
 * @return Greatest test result.
 */
TEST test_cdd_cst_cpp_inheritance(void) {
  const char *code = "class C : public A, virtual private B {\n"
                     "};\n";
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT(tree != NULL);
  ASSERT(tree->root != NULL);

  /* Check root children: CLASS_DECLARATION */
  {
    cdd_cst_node_t *root = tree->root;
    cdd_cst_node_t *class_node = NULL;
    size_t i;
    for (i = 0; i < root->num_children; i++) {
      if (root->children[i].kind == CDD_CST_CHILD_NODE &&
          root->children[i].val.node->kind == CDD_CST_CLASS_DECLARATION &&
          class_node == NULL) {
        class_node = root->children[i].val.node;
      }
    }
    ASSERT(class_node != NULL);

    {
      cdd_cst_node_t *base_list = NULL;
      for (i = 0; i < class_node->num_children; i++) {
        if (class_node->children[i].kind == CDD_CST_CHILD_NODE &&
            class_node->children[i].val.node->kind == CDD_CST_BASE_CLASS_LIST) {
          base_list = class_node->children[i].val.node;
          break;
        }
      }
      ASSERT(base_list != NULL);
      /* list should contain 2 base class specifiers */
      {
        int count = 0;
        for (i = 0; i < base_list->num_children; i++) {
          if (base_list->children[i].kind == CDD_CST_CHILD_NODE &&
              base_list->children[i].val.node->kind ==
                  CDD_CST_BASE_CLASS_SPECIFIER) {
            count++;
          }
        }
        ASSERT_EQ(2, count);
      }
    }
  }

  {
    ASSERT_EQ(0, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT_STR_EQ(code, out);
    free(out);
  }

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_parser_oom.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_oom(void) {
#ifdef CDD_BUILD_TESTS
  cdd_cst_tree_t *tree = NULL;
  /*  (moved to global) */
  /*  (moved to global) */
  int i;
  const char code[] = {
      116, 101, 109, 112, 108, 97,  116, 101, 32,  60,  116, 121, 112, 101, 110,
      97,  109, 101, 32,  84,  44,  32,  99,  108, 97,  115, 115, 32,  85,  62,
      32,  99,  108, 97,  115, 115, 32,  80,  97,  105, 114, 32,  58,  32,  112,
      117, 98,  108, 105, 99,  32,  65,  32,  123, 32,  84,  32,  120, 59,  32,
      125, 59,  32,  110, 97,  109, 101, 115, 112, 97,  99,  101, 32,  78,  32,
      123, 32,  117, 115, 105, 110, 103, 32,  110, 97,  109, 101, 115, 112, 97,
      99,  101, 32,  115, 116, 100, 59,  32,  116, 114, 121, 32,  123, 32,  116,
      104, 114, 111, 119, 32,  49,  59,  32,  125, 32,  99,  97,  116, 99,  104,
      40,  46,  46,  46,  41,  32,  123, 125, 32,  125, 32,  95,  95,  97,  115,
      109, 95,  95,  40,  34,  110, 111, 112, 34,  41,  59,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  70,  79,  79,  10,  35,  105, 102, 32,  100, 101,
      102, 105, 110, 101, 100, 40,  70,  79,  79,  41,  10,  105, 110, 116, 32,
      97,  59,  10,  123, 10,  105, 110, 116, 32,  120, 59,  10,  125, 10,  35,
      101, 108, 105, 102, 32,  100, 101, 102, 105, 110, 101, 100, 32,  66,  65,
      82,  10,  105, 110, 116, 32,  98,  59,  10,  35,  101, 108, 105, 102, 32,
      48,  10,  105, 110, 116, 32,  99,  59,  10,  35,  101, 108, 105, 102, 32,
      49,  10,  105, 110, 116, 32,  99,  99,  59,  10,  35,  101, 108, 105, 102,
      32,  70,  79,  79,  10,  105, 110, 116, 32,  100, 59,  10,  35,  101, 108,
      115, 101, 10,  105, 110, 116, 32,  101, 59,  10,  35,  101, 110, 100, 105,
      102, 10,  35,  105, 102, 110, 100, 101, 102, 32,  66,  65,  90,  10,  105,
      110, 116, 32,  102, 59,  10,  35,  101, 110, 100, 105, 102, 10,  35,  101,
      108, 105, 102, 32,  48,  10,  35,  101, 108, 105, 102, 32,  49,  10,  35,
      101, 108, 105, 102, 32,  70,  79,  79,  10,  35,  101, 108, 105, 102, 32,
      100, 101, 102, 105, 110, 101, 100, 40,  70,  79,  79,  41,  10,  35,  101,
      108, 105, 102, 32,  100, 101, 102, 105, 110, 101, 100, 32,  70,  79,  79,
      10,  35,  101, 108, 105, 102, 32,  100, 101, 102, 105, 110, 101, 100, 40,
      66,  65,  82,  41,  10,  35,  101, 108, 105, 102, 32,  100, 101, 102, 105,
      110, 101, 100, 32,  66,  65,  82,  10,  35,  105, 102, 10,  35,  101, 110,
      100, 105, 102, 10,  118, 111, 105, 100, 32,  98,  105, 103, 40,  41,  32,
      123, 32,  105, 110, 116, 32,  97,  59,  32,  105, 110, 116, 32,  98,  59,
      32,  105, 110, 116, 32,  99,  59,  32,  105, 110, 116, 32,  100, 59,  32,
      105, 110, 116, 32,  101, 59,  32,  105, 110, 116, 32,  102, 59,  32,  105,
      110, 116, 32,  103, 59,  32,  105, 110, 116, 32,  104, 59,  32,  105, 110,
      116, 32,  105, 59,  32,  105, 110, 116, 32,  106, 59,  32,  125, 0};

  for (i = 1; i < 120; i++) {
    tree = NULL;
    g_cdd_alloc_fail = (int)i;
    if (cdd_cst_parse(az_span_create_from_str(code), &tree) != CDD_C_SUCCESS) {
    }
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  g_cdd_alloc_fail = 0;

  for (i = 1; i < 150; i++) {
    tree = NULL;
    g_cdd_cst_realloc_fail = (int)i;
    if (cdd_cst_parse(az_span_create_from_str(code), &tree) != CDD_C_SUCCESS) {
    }
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  g_cdd_cst_realloc_fail = 0;

  {
    static const char *oom_snippets[] = {
        "class X : public virtual Base { };",
        "void f() noexcept(true) { }",
        "template <int N, class T> class A : public B, private C { };",
        "try { throw 1; } catch (int e) { } catch (...) { }",
        "using namespace std;",
        "using my_type = int;",
        "class C { C(); ~C(); bool operator==(const C&); };",
        "public: int a; private: int b; protected: int c;",
        "__asm__ (\"nop\");",
        "void foo() { __asm__ (\"nop\") }",
        "int x = (1 + 2);",
        ""};
    size_t s_idx;
    for (s_idx = 0; s_idx < sizeof(oom_snippets) / sizeof(oom_snippets[0]);
         s_idx++) {
      for (i = 1; i <= 35; i++) {
        tree = NULL;
        g_cdd_alloc_fail = (int)i;
        if (cdd_cst_parse(az_span_create_from_str(oom_snippets[s_idx]),
                          &tree) != CDD_C_SUCCESS) {
        }
        if (tree)
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      }
      g_cdd_alloc_fail = 0;

      for (i = 1; i <= 35; i++) {
        tree = NULL;
        g_cdd_cst_realloc_fail = (int)i;
        if (cdd_cst_parse(az_span_create_from_str(oom_snippets[s_idx]),
                          &tree) != CDD_C_SUCCESS) {
        }
        if (tree)
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      }
      g_cdd_cst_realloc_fail = 0;
    }

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, get_class_name(NULL, NULL));
    {
      cdd_token_t *cls_tok = NULL;
      g_cdd_step_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_UNKNOWN, get_class_name(NULL, &cls_tok));
      g_cdd_step_fail = 2;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, get_class_name(NULL, &cls_tok));
      g_cdd_step_fail = 1;
      tree = NULL;
      ASSERT_EQ(CDD_C_ERROR_UNKNOWN,
                cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
      g_cdd_step_fail = 0;
    }

    g_cdd_cst_realloc_fail = 1;
    tree = NULL;
    if (cdd_cst_parse(az_span_create_from_str("/* eof */"), &tree) !=
        CDD_C_SUCCESS) {
    }
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    g_cdd_cst_realloc_fail = 0;
  }
#endif
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_parser_macros_full.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_macros_full(void) {
  cdd_cst_tree_t *tree = NULL;
  const char code[] = {
      35,  100, 101, 102, 105, 110, 101, 32,  70,  79,  79,  10,  35,  105, 102,
      32,  100, 101, 102, 105, 110, 101, 100, 40,  70,  79,  79,  41,  10,  105,
      110, 116, 32,  97,  59,  10,  123, 10,  105, 110, 116, 32,  120, 59,  10,
      125, 10,  35,  101, 108, 105, 102, 32,  100, 101, 102, 105, 110, 101, 100,
      32,  66,  65,  82,  10,  105, 110, 116, 32,  98,  59,  10,  35,  101, 108,
      105, 102, 32,  48,  10,  105, 110, 116, 32,  99,  59,  10,  35,  101, 108,
      105, 102, 32,  49,  10,  105, 110, 116, 32,  99,  99,  59,  10,  35,  101,
      108, 105, 102, 32,  70,  79,  79,  10,  105, 110, 116, 32,  100, 59,  10,
      35,  101, 108, 115, 101, 10,  105, 110, 116, 32,  101, 59,  10,  35,  101,
      110, 100, 105, 102, 10,  35,  105, 102, 110, 100, 101, 102, 32,  66,  65,
      90,  10,  105, 110, 116, 32,  102, 59,  10,  35,  101, 110, 100, 105, 102,
      10,  35,  101, 108, 105, 102, 32,  48,  10,  35,  101, 108, 105, 102, 32,
      49,  10,  35,  101, 108, 105, 102, 32,  70,  79,  79,  10,  35,  101, 108,
      105, 102, 32,  100, 101, 102, 105, 110, 101, 100, 40,  70,  79,  79,  41,
      10,  35,  101, 108, 105, 102, 32,  100, 101, 102, 105, 110, 101, 100, 32,
      70,  79,  79,  10,  35,  101, 108, 105, 102, 32,  100, 101, 102, 105, 110,
      101, 100, 40,  66,  65,  82,  41,  10,  35,  101, 108, 105, 102, 32,  100,
      101, 102, 105, 110, 101, 100, 32,  66,  65,  82,  10,  35,  105, 102, 10,
      35,  101, 110, 100, 105, 102, 10,  118, 111, 105, 100, 32,  98,  105, 103,
      40,  41,  32,  123, 32,  105, 110, 116, 32,  97,  59,  32,  105, 110, 116,
      32,  98,  59,  32,  105, 110, 116, 32,  99,  59,  32,  105, 110, 116, 32,
      100, 59,  32,  105, 110, 116, 32,  101, 59,  32,  105, 110, 116, 32,  102,
      59,  32,  105, 110, 116, 32,  103, 59,  32,  105, 110, 116, 32,  104, 59,
      32,  105, 110, 116, 32,  105, 59,  32,  105, 110, 116, 32,  106, 59,  32,
      125, 0};
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/** @brief Macro table state for test parser_state_t. */
struct test_parser_macros_t {
  /** @brief Test definition defs. */
  void *defs;
  /** @brief Test definition count. */
  size_t count;
  /** @brief Test definition capacity. */
  size_t capacity;
};

/** @brief Test definition parser_state_t. */
typedef struct parser_state_t {
  /** @brief Token list pointer. */
  cdd_token_list_t *list;
  /** @brief Current token index. */
  size_t pos;
  /** @brief Error flag. */
  int err;
  /** @brief Macro table state. */
  struct test_parser_macros_t macros;
} parser_state_t;

extern C_CDD_EXPORT cdd_c_error_t peek(parser_state_t *s,
                                       cdd_token_t **out_tok);
extern C_CDD_EXPORT cdd_c_error_t advance(parser_state_t *s,
                                          cdd_token_t **out_tok);

/**
 * @brief Unit test test_cdd_cst_peek_advance_eof.
 * @return Greatest test result.
 */
TEST test_cdd_cst_peek_advance_eof(void) {
  parser_state_t s = {0};
  cdd_token_t *tok = NULL;
  cdd_token_list_t *tl = NULL;
  g_cdd_last_alloc_err =
      cdd_lexer_tokenize(az_span_create_from_str("int x;"), &tl);
  s.list = tl;
  s.pos = tl->size; /* Move past end */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, peek(NULL, &tok));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, peek(&s, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, advance(NULL, &tok));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, advance(&s, NULL));
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, peek(&s, &tok));
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, advance(&s, &tok));
  g_cdd_last_alloc_err = cdd_lexer_free_token_list(tl);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_parser_complex_syntax.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_complex_syntax(void) {
  cdd_cst_tree_t *tree = NULL;
  const char code[] = {
      35,  100, 101, 102, 105, 110, 101, 32,  77,  49,  32,  49,  10,  35,  100,
      101, 102, 105, 110, 101, 32,  77,  50,  32,  50,  10,  35,  100, 101, 102,
      105, 110, 101, 32,  77,  51,  32,  51,  10,  35,  100, 101, 102, 105, 110,
      101, 32,  77,  52,  32,  52,  10,  35,  100, 101, 102, 105, 110, 101, 32,
      77,  53,  32,  53,  10,  35,  100, 101, 102, 105, 110, 101, 32,  77,  54,
      32,  54,  10,  35,  100, 101, 102, 105, 110, 101, 32,  77,  55,  32,  55,
      10,  35,  100, 101, 102, 105, 110, 101, 32,  77,  56,  32,  56,  10,  35,
      100, 101, 102, 105, 110, 101, 32,  77,  57,  32,  57,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  48,  32,  49,  48,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  49,  32,  49,  49,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  50,  32,  49,  50,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  51,  32,  49,  51,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  52,  32,  49,  52,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  53,  32,  49,  53,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  54,  32,  49,  54,  10,  35,  100, 101,
      102, 105, 110, 101, 32,  77,  49,  55,  32,  49,  55,  10,  99,  108, 97,
      115, 115, 32,  77,  121, 67,  108, 97,  115, 115, 32,  58,  32,  112, 117,
      98,  108, 105, 99,  32,  66,  97,  115, 101, 49,  44,  32,  112, 114, 105,
      118, 97,  116, 101, 32,  66,  97,  115, 101, 50,  32,  123, 32,  112, 117,
      98,  108, 105, 99,  58,  32,  118, 111, 105, 100, 32,  102, 111, 111, 40,
      41,  32,  110, 111, 101, 120, 99,  101, 112, 116, 59,  32,  118, 111, 105,
      100, 32,  98,  97,  114, 40,  41,  32,  110, 111, 101, 120, 99,  101, 112,
      116, 40,  116, 114, 117, 101, 41,  59,  32,  125, 59,  118, 111, 105, 100,
      32,  102, 117, 110, 99,  40,  41,  32,  123, 32,  116, 104, 114, 111, 119,
      32,  77,  121, 69,  120, 99,  101, 112, 116, 105, 111, 110, 40,  49,  44,
      32,  50,  41,  59,  32,  125, 110, 97,  109, 101, 115, 112, 97,  99,  101,
      32,  65,  32,  123, 32,  110, 97,  109, 101, 115, 112, 97,  99,  101, 32,
      66,  32,  123, 32,  99,  108, 97,  115, 115, 32,  67,  32,  123, 125, 59,
      32,  125, 32,  125, 116, 101, 109, 112, 108, 97,  116, 101, 32,  60,  99,
      108, 97,  115, 115, 32,  84,  44,  32,  105, 110, 116, 32,  78,  62,  32,
      99,  108, 97,  115, 115, 32,  65,  114, 114, 32,  123, 125, 59,  118, 111,
      105, 100, 32,  98,  105, 103, 95,  102, 117, 110, 99,  40,  41,  32,  123,
      32,  105, 110, 116, 32,  97,  59,  32,  105, 110, 116, 32,  98,  59,  32,
      105, 110, 116, 32,  99,  59,  32,  105, 110, 116, 32,  100, 59,  32,  105,
      110, 116, 32,  101, 59,  32,  105, 110, 116, 32,  102, 59,  32,  105, 110,
      116, 32,  103, 59,  32,  105, 110, 116, 32,  104, 59,  32,  105, 110, 116,
      32,  105, 59,  32,  105, 110, 116, 32,  106, 59,  32,  125, 0};
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_parser_errors.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_errors(void) {
  cdd_cst_tree_t *tree = NULL;
  /* Unmatched brace */
  g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str("{"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Missing namespace name */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("namespace {"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Missing catch */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("try { }"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Class without semicolon or body */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("class X : public Y"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Not a function due to rbrace */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("} func() {"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Not a function: expression with parens and then semicolon */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x = (1);"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int arr[] = {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("x = {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("return {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x = (1) {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x(1) {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x(1) : 1 {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x, {1};"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Not a function: unmatched parens */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("int x = (1;"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Not a function: function call */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("func();"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Template without params */
  g_cdd_last_alloc_err =
      cdd_cst_parse(az_span_create_from_str("template < > class X;"), &tree);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_cst_parser_exhaustive_coverage.
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_exhaustive_coverage(void) {
  static const char *snippets[] = {
      "{",
      "namespace",
      "namespace N",
      "using",
      "using namespace",
      "try",
      "try {",
      "try { } catch",
      "try { } catch (",
      "try { } catch ()",
      "throw",
      "template",
      "template <",
      "template < typename",
      "template < typename T",
      "template < typename T,",
      "template < typename T, typename U",
      "template < >",
      "class",
      "class X",
      "class X :",
      "class X : public",
      "class X : public A,",
      "class X : public A, private",
      "class X : public A, private B",
      "public",
      "private",
      "protected",
      "__asm__",
      "__asm__ (",
      "asm",
      "asm (",
      "#ifdef",
      "#ifndef",
      "#elif",
      "#ifdef FOO",
      "#ifndef FOO",
      "#elif FOO",
      "class C { C() { } };",
      "class C { C(); };",
      "class C { ~C() { } };",
      "class C { ~C(); };",
      "class C { bool operator==(const C&); };",
      "class C { bool operator==(const C&) { return true; } };",
      "void f() noexcept;",
      "void f() noexcept(true);",
      "void f() noexcept(",
      "void f() noexcept(true",
      "void f() noexcept(true)",
      "x = (1 + 2);",
      "x = ((1 + 2);",
      "x = 1",
      "class X : public A, private B { };",
      "template <class T, typename U> class Pair : public Base { };",
      "try { throw 1; } catch (int e) { }",
      "try { throw; } catch (...) { }",
      "public: int a; private: int b; protected: int c;",
      "__asm__ (\"nop\"); asm (\"nop\");",
      "using namespace std; using std::cout;",
      "try 1;",
      "try { } catch { }",
      "try { } catch (int e) ;",
      "class X : protected virtual Base { };",
      "class Y : virtual protected Base { };",
      "class Z : private virtual Base { };",
      "class W : virtual private Base { };",
      "class X : public { };",
      "public int x;",
      "class C { { int x; } };",
      "class C { (1); };",
      "class C { 1(2); };",
      "int x = ({ 1; });",
      "void f() noexcept(true",
      "class X : Base { };",
      "class X : virtual public Base { };",
      "class C { x",
      "class C { static int x = 1; };",
      "void f()",
      "(}",
      "class C { enum { A, B }; };",
      "class C { C()",
      "class C { C() noexcept(true",
      "#ifdef C\nextern \"C\" {\n#endif\nint x;\n#ifdef C\n}\n#endif\n",
      "#ifdef FOO\n{ { }\n#endif\n"};
  size_t i;
  cdd_cst_tree_t *tree = NULL;

  /* Invalid argument: out_tree is NULL */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cst_parse(az_span_create_from_str("int x;"), NULL));

  /* cdd_cst_tree_free with NULL */
  g_cdd_last_alloc_err = cdd_cst_tree_free(NULL);

  /* Test cdd_cst_tree_free with synthesized tokens and string pool */
  {
    cdd_cst_tree_t *free_tree =
        (cdd_cst_tree_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_tree_t));
    cdd_token_t *syn_tok = (cdd_token_t *)C_CDD_CALLOC(1, sizeof(cdd_token_t));
    cdd_trivia_t *lead = (cdd_trivia_t *)C_CDD_CALLOC(1, sizeof(cdd_trivia_t));
    cdd_trivia_t *trail = (cdd_trivia_t *)C_CDD_CALLOC(1, sizeof(cdd_trivia_t));
    char *pooled_str = (char *)C_CDD_STRDUP("pool_test");
    syn_tok->leading_trivia = lead;
    syn_tok->trailing_trivia = trail;
    free_tree->num_synthesized = 2;
    free_tree->synthesized_tokens =
        (cdd_token_t **)C_CDD_CALLOC(2, sizeof(cdd_token_t *));
    free_tree->synthesized_tokens[0] = syn_tok;
    free_tree->synthesized_tokens[1] = NULL;
    free_tree->num_strings = 1;
    free_tree->string_pool = (char **)C_CDD_CALLOC(1, sizeof(char *));
    free_tree->string_pool[0] = pooled_str;
    g_cdd_last_alloc_err = cdd_cst_tree_free(free_tree);
  }

  for (i = 0; i < sizeof(snippets) / sizeof(snippets[0]); ++i) {
    cdd_c_error_t rc_snip;
    tree = NULL;
    rc_snip = cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree);
    ASSERT(rc_snip == CDD_C_SUCCESS || rc_snip == CDD_C_ERROR_NOT_FOUND);
    if (tree) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  /* Empty string snippet -> hits CDD_TOKEN_EOF */
  {
    cdd_c_error_t rc_snip;
    tree = NULL;
    rc_snip = cdd_cst_parse(az_span_create_from_str(""), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc_snip);
    if (tree) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    rc_snip =
        cdd_cst_parse(az_span_create_from_str("void f() noexcept(1"), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc_snip);
    if (tree) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    rc_snip =
        cdd_cst_parse(az_span_create_from_str("void f() noexcept"), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc_snip);
    if (tree) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Covers nested `#ifdef` and `#else` brace-balance lookahead branches
 * inside `parse_declaration_or_statement_internal`.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_preproc_nested_brace_lookahead(void) {
  static const char k_nested[] = "#ifdef OUTER\n"
                                 "{\n"
                                 "#ifndef INNER\n"
                                 "  int a = 1;\n"
                                 "#endif\n"
                                 "}\n"
                                 "#endif\n"
                                 "#ifdef ELIF_UNBAL\n"
                                 "{\n"
                                 "#elif OTHER_BR\n"
                                 "}\n"
                                 "#endif\n"
                                 "#ifdef CLOSE_IN_PP\n"
                                 "{\n"
                                 "#ifdef SUB_PP\n"
                                 "}\n"
                                 "#endif\n"
                                 "#endif\n"
                                 "#ifdef UNBAL\n"
                                 "{\n"
                                 "#else\n"
                                 "{\n"
                                 "#endif\n"
                                 "  int b = 2;\n"
                                 "#ifdef UNBAL\n"
                                 "}\n"
                                 "#endif\n";
  static const char k_split_hdr[] = "void split_fn(int c) {\n"
                                    "#ifdef A\n"
                                    "  if (c) {\n"
                                    "#elif B\n"
                                    "  while (c) {\n"
                                    "#else\n"
                                    "  {\n"
                                    "#endif\n"
                                    "    int shared_tail = 1;\n"
                                    "    (void)shared_tail;\n"
                                    "  }\n"
                                    "#ifdef OUTER_P\n"
                                    "  {\n"
                                    "#ifdef INNER_P\n"
                                    "    {\n"
                                    "#else\n"
                                    "    {\n"
                                    "#endif\n"
                                    "  }\n"
                                    "#endif\n"
                                    "#ifdef unbalanced_min\n"
                                    "  int no_br = 0;\n"
                                    "#elif has_br\n"
                                    "  {\n"
                                    "#else\n"
                                    "  {\n"
                                    "#endif\n"
                                    "#ifdef drop_min\n"
                                    "  {\n"
                                    "#elif zero_br\n"
                                    "  int z = 0;\n"
                                    "#else\n"
                                    "  {\n"
                                    "#endif\n"
                                    "}\n";
  static const char k_eof_unclosed[] = "#ifdef UNCLOSED_EOF\n{\nint x = 1;\n";
  static const char k_sem_edges[] = "struct SemRecEdges {\n"
                                    "  ;\n"
                                    "  int;\n"
                                    "  struct FwdInnerTag;\n"
                                    "  union { int a; double number; } u;\n"
                                    "  union { int b; };\n"
                                    "  union { int c; } union { int d; } u2;\n"
                                    "  union { int e; } int f;\n"
                                    "  union { int g; }\n"
                                    "};\n"
                                    "struct SemBareEnd { int };\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_nested), &tree));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  tree = NULL;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_split_hdr), &tree));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
#ifdef CDD_BUILD_TESTS
  {
    int psf;
    for (psf = 1; psf <= 80; psf++) {
      cdd_c_error_t prc;
      tree = NULL;
      g_cdd_step_fail = psf;
      prc = cdd_cst_parse(az_span_create_from_str(k_split_hdr), &tree);
      g_cdd_step_fail = 0;
      if (tree)
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (prc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  tree = NULL;
  {
    cdd_c_error_t prc =
        cdd_cst_parse(az_span_create_from_str(k_eof_unclosed), &tree);
    ASSERT_NEQ(CDD_C_ERROR_MEMORY, prc);
  }
  if (tree)
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  tree = NULL;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_sem_edges), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(tree, &env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Verifies CST parser fixes for bitwise `~` in `enum`, statement macros
 * without `;` before `}`, operator macro arguments, split `#ifdef` braces,
 * `;;` normalization inside `struct`/`union`, `extern "C++"` blocks, and
 * preprocessor-newline splicing.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_parser_reproducers_and_splice_newline(void) {
  static const char *const k_repros[] = {
      "enum { A = ~0x40, B = ~1 };\n",
      "#define BRET(b) do_push(b); return 1;\n"
      "static int bit_bnot(int x) { BRET(~x) }\n"
      "static int bit_bswap(int x) { x = x >> 8; BRET(x) }\n",
      "int f(int a, int b) { if (timespeccmp(&a, &b, !=)) return 1; "
      "return ~0x40; }\n",
      "void g1(void) {\n#ifdef __FreeBSD__\n{\n#endif\nint x = 1;\n"
      "#ifdef __FreeBSD__\n}\n#endif\n}\n",
      "void g2(int a) {\nif (a)\n#ifdef __FreeBSD__\n{\n#endif\nint x = 1;\n"
      "#ifdef __FreeBSD__\n}\n#endif\n}\n",
      "void g3(int a) {\nif (a) {\nint x = 1;\n#ifdef __FreeBSD__\n}\n"
      "#else\n}\n#endif\n}\n",
      "void g4(int a) {\nif (a)\n#ifndef __FreeBSD__\n{\n#endif\nint x = 1;\n"
      "#endif\n{\nx = 2;\n}\n}\n",
      "void g4b(int a) {\nif (a)\n#endif\n{\nint x = 1;\n}\n}\n"
      "#ifdef OUTER\n{\n#ifdef INNER\n{\n#else\nint x;\n#endif\n}\n#endif\n"
      "#ifdef OUTER2\n{\n#ifdef INNER2\nint y;\n#else\nint x;\n#endif\n}\n"
      "#endif\n"
      "template struct TS {};\nnamespace ns2;\n",
      "void g5(void) { {\n#ifdef A\n{\n#else\nint x;\n#endif\n}\n"
      "{\n#ifdef A\nint y;\n#else\n}\n#endif\n#ifdef A\n#ifndef B\nint z;\n"
      "#endif\n#endif\n} }\n",
      "extern \"C++\" { template <typename T> struct K : B<K<T>> { ~K() {} }; "
      "}\nextern \"C++\" void cpp_single(int);\nextern \"C89\" int ec89;\n"
      "void wrap_ecpp(void) { extern \"C++\" int no_semi }\n",
      "class CNoSemi { CNoSemi(); ~CNoSemi() };\n"
      "int operator = 1;\nstruct operator { int x; };\n"
      "operator { }\nvoid op_rb2(void) { operator }\n"
      "void op_rbrace(int operator) { BRET(operator) }\n"
      "void tilde_edges(int x) { ~0x40; ~x; }\n"};
  static const char k_dbl_semi[] =
      "struct S { int x;; };\n"
      "union U { int y;;; };\n"
      "struct __attribute__((packed)) SAttr { int a;; };\n"
      "struct __declspec(align(8)) SDecl { int b;; };\n"
      "struct SIf {\n#ifdef FOO\n int c;;\n#else\n;\n#pragma pack()\n;\n@\n"
      "#endif\n};\n";
  size_t ri;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;

  for (ri = 0; ri < sizeof(k_repros) / sizeof(k_repros[0]); ri++) {
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_repros[ri]), &tree));
    ASSERT(tree != NULL);
    if (ri == 0 && tree->root->num_children > 0) {
      cdd_cst_query_result_t dtors;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_find_nodes_by_type(
                                   tree->root, CDD_CST_DESTRUCTOR, &dtors));
      ASSERT_EQ(0u, dtors.size);
      free(dtors.nodes);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }

  /* Edge snippets: trailing `~`, `operator`, `extern`, `template`, `namespace`
   */
  {
    static const char *const k_tail_edges[] = {
        "~",        "operator",    "){}", "extern", "extern \"C++\"",
        "template", "namespace ns"};
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cst_reparse_in_place(NULL));
    for (ri = 0; ri < sizeof(k_tail_edges) / sizeof(k_tail_edges[0]); ri++) {
      cdd_c_error_t prc;
      tree = NULL;
      prc = cdd_cst_parse(az_span_create_from_str(k_tail_edges[ri]), &tree);
      ASSERT_NEQ(CDD_C_ERROR_MEMORY, prc);
      if (tree)
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

  /* Double semicolon `;;` stripped inside struct/union blocks */
  tree = NULL;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_dbl_semi), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, ";;") == NULL);
  ASSERT(strstr(out, "struct S { int x; };") != NULL);
  ASSERT(strstr(out, "union U { int y; };") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* Direct unit & fault-injection coverage of
   * `cst_ensure_newline_after_preproc`
   */
  {
    cdd_cst_tree_t *mt = NULL;
    cdd_cst_node_t *empty_n = NULL;
    cdd_token_t *pp_t = NULL;
    cdd_token_t *id_t = NULL;
    cdd_cst_child_t c_prev;
    cdd_cst_child_t c_cur;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("#endif\nx;\n"), &mt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &empty_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_OTHER, "#undef Z", &pp_t));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_IDENTIFIER, "stmt", &id_t));

    /* Empty prev node -> !prev_tok */
    c_prev.kind = CDD_CST_CHILD_NODE;
    c_prev.val.node = empty_n;
    c_cur.kind = CDD_CST_CHILD_TOKEN;
    c_cur.val.token = id_t;
    ASSERT_EQ(CDD_C_SUCCESS, cst_ensure_newline_after_preproc(&c_prev, &c_cur));

    /* Preproc token prev -> empty cur node (!cur_tok) */
    c_prev.kind = CDD_CST_CHILD_TOKEN;
    c_prev.val.token = pp_t;
    c_cur.kind = CDD_CST_CHILD_NODE;
    c_cur.val.node = empty_n;
    ASSERT_EQ(CDD_C_SUCCESS, cst_ensure_newline_after_preproc(&c_prev, &c_cur));

    /* Preproc token prev -> token cur (inserts TRIVIA_NEWLINE, 2nd call no-op)
     */
    c_cur.kind = CDD_CST_CHILD_TOKEN;
    c_cur.val.token = id_t;
    pp_t->length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cst_ensure_newline_after_preproc(&c_prev, &c_cur));
    pp_t->length = 8;
    ASSERT_EQ(CDD_C_SUCCESS, cst_ensure_newline_after_preproc(&c_prev, &c_cur));
    ASSERT(id_t->leading_trivia != NULL &&
           id_t->leading_trivia->kind == TRIVIA_NEWLINE);
    ASSERT_EQ(CDD_C_SUCCESS, cst_ensure_newline_after_preproc(&c_prev, &c_cur));

    /* Zero-insert splice + low-address token splice + recursive clone_tree */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_splice_children(mt, &mt->root, 1, 0, NULL, 0));
    {
      cdd_token_t pair[2];
      cdd_token_list_t fake_bt;
      cdd_token_list_t *orig_bt = mt->base_tokens;
      cdd_cst_node_t *orig_root = mt->root;
      cdd_cst_node_t *tmp_box = NULL;
      cdd_cst_node_t *cloned = NULL;
      memset(pair, 0, sizeof(pair));
      memset(&fake_bt, 0, sizeof(fake_bt));
      fake_bt.tokens = &pair[1];
      fake_bt.size = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &tmp_box));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(tmp_box, &pair[0]));
      mt->base_tokens = &fake_bt;
      mt->root = tmp_box;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_splice_children(mt, &mt->root, 0, 1, NULL, 0));
      tmp_box = mt->root;
      mt->root = orig_root;
      mt->base_tokens = orig_bt;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_free_node(tmp_box));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_clone_tree(mt, mt->root, &cloned));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_node_free(cloned));
    }

#ifdef CDD_BUILD_TESTS
    {
      int fi;
      cdd_cst_node_t *ins_parent = NULL;
      cdd_cst_node_t *ins_child = NULL;
      cdd_token_t *ins_tok = NULL;
      c_prev.kind = CDD_CST_CHILD_NODE;
      c_prev.val.node = empty_n;
      g_cdd_step_fail = 1;
      ASSERT_NEQ(CDD_C_SUCCESS,
                 cst_ensure_newline_after_preproc(&c_prev, &c_cur));
      g_cdd_step_fail = 0;

      c_prev.kind = CDD_CST_CHILD_TOKEN;
      c_prev.val.token = pp_t;
      c_cur.kind = CDD_CST_CHILD_NODE;
      c_cur.val.node = empty_n;
      g_cdd_step_fail = 1;
      ASSERT_NEQ(CDD_C_SUCCESS,
                 cst_ensure_newline_after_preproc(&c_prev, &c_cur));
      g_cdd_step_fail = 0;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_parent));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_parent, pp_t));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_child));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_create_token(mt, CDD_TOKEN_IDENTIFIER, "z", &ins_tok));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_child, ins_tok));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_cst_insert_child_node_at(ins_parent, 1, ins_child));
      g_cdd_alloc_fail = 2;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_cst_insert_child_node_at(ins_parent, 1, ins_child));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_node_free(ins_child));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_node_free(ins_parent));

      for (fi = 1; fi <= 25; fi++) {
        cdd_cst_node_t *cl = NULL;
        cdd_c_error_t crc;
        g_cdd_alloc_fail = fi;
        crc = cdd_cst_clone_tree(mt, mt->root, &cl);
        g_cdd_alloc_fail = 0;
        if (cl)
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_node_free(cl));
        if (crc == CDD_C_SUCCESS)
          break;
      }
    }
#endif

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_free_node(empty_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
  }

  /* Cover '#' OTHER preproc newline check, TRIVIA_NEWLINE, empty token, and
     non-'#' OTHER token inside statement block */
  {
    cdd_cst_tree_t *mt = NULL;
    cdd_cst_node_t *par = NULL;
    cdd_cst_node_t *par2 = NULL;
    cdd_cst_node_t *ins_nl = NULL;
    cdd_cst_node_t *ins_ws = NULL;
    cdd_cst_node_t *ins_at = NULL;
    cdd_cst_node_t *ins_empty = NULL;
    cdd_token_t *hash_tok = NULL;
    cdd_token_t *at_tok = NULL;
    cdd_token_t *nl_tok = NULL;
    cdd_token_t *ws_tok = NULL;
    cdd_token_t *at_ch_tok = NULL;
    cdd_token_t *empty_tok = NULL;
    cdd_trivia_t *nl_triv = NULL;
    cdd_trivia_t *ws_triv = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(void) { x @ y; a\n#undef F\n+ 1; }\n"),
                            &mt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &par));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(mt, CDD_TOKEN_OTHER,
                                                  "#pragma x", &hash_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(par, hash_tok));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_nl));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_IDENTIFIER, "a", &nl_tok));
    nl_triv = (cdd_trivia_t *)calloc(1, sizeof(cdd_trivia_t));
    ASSERT(nl_triv != NULL);
    nl_triv->kind = TRIVIA_NEWLINE;
    nl_triv->start = (const uint8_t *)"\n";
    nl_triv->length = 1;
    nl_tok->leading_trivia = nl_triv;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_nl, nl_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(par, 1, ins_nl));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_ws));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_IDENTIFIER, "b", &ws_tok));
    ws_triv = (cdd_trivia_t *)calloc(1, sizeof(cdd_trivia_t));
    ASSERT(ws_triv != NULL);
    ws_triv->kind = TRIVIA_WHITESPACE;
    ws_triv->start = (const uint8_t *)" ";
    ws_triv->length = 1;
    ws_tok->leading_trivia = ws_triv;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_ws, ws_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(par, 1, ins_ws));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_empty));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_OTHER, "", &empty_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_empty, empty_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(par, 1, ins_empty));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_BLOCK, &par2));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_OTHER, "@", &at_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(par2, at_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &ins_at));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(mt, CDD_TOKEN_IDENTIFIER, "c", &at_ch_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ins_at, at_ch_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(par2, 1, ins_at));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(mt->root, par));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(mt->root, par2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    static const char k_fault_src[] =
        "namespace ns { int n; }\n"
        "struct __attribute__((packed)) S { int x;; };\n"
        "extern \"C++\" { int a; }\n"
        "extern \"C++\" int b;\n"
        "void g(int c) { if (c) { int x = 1;\n#ifdef A\n}\n#else\n}\n#endif\n"
        "} }\n";
    for (sf = 1; sf <= 120; sf++) {
      cdd_c_error_t prc;
      tree = NULL;
      g_cdd_step_fail = sf;
      prc = cdd_cst_parse(az_span_create_from_str(k_fault_src), &tree);
      g_cdd_step_fail = 0;
      if (tree)
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (prc == CDD_C_SUCCESS)
        break;
    }
    for (sf = 1; sf <= 120; sf++) {
      cdd_c_error_t prc;
      tree = NULL;
      g_cdd_alloc_fail = sf;
      prc = cdd_cst_parse(az_span_create_from_str(k_fault_src), &tree);
      g_cdd_alloc_fail = 0;
      if (tree)
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (prc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Executes the cdd_cst_suite test suite.
 */
SUITE(cdd_cst_suite) {
  RUN_TEST(test_cdd_cst_peek_advance_eof);
  RUN_TEST(test_cdd_cst_parser_complex_syntax);
  RUN_TEST(test_cdd_cst_parser_errors);
  RUN_TEST(test_cdd_cst_parser_exhaustive_coverage);
  RUN_TEST(test_cdd_cst_parser_oom);
  RUN_TEST(test_cdd_cst_parser_macros_full);
  RUN_TEST(test_cdd_cst_roundtrip_basic);
  RUN_TEST(test_cdd_cst_roundtrip_macros);
  RUN_TEST(test_cdd_cst_asm_statement);
  RUN_TEST(test_cdd_cst_cpp_class);
  RUN_TEST(test_cdd_cst_cpp_methods);
  RUN_TEST(test_cdd_cst_cpp_exceptions);
  RUN_TEST(test_cdd_cst_cpp_namespace);
  RUN_TEST(test_cdd_cst_cpp_template);
  RUN_TEST(test_cdd_cst_cpp_inheritance);
  RUN_TEST(test_cdd_cst_preproc_nested_brace_lookahead);
  RUN_TEST(test_cdd_cst_parser_reproducers_and_splice_newline);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_CST_PARSER_H */
