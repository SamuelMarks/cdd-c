/**
 * @file cdd_ffi_ir_extractor.c
 * @brief Core cdd ffi ir extractor definitions and implementation.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_ir_extractor.h"
#include "functions/ffi/cdd_ffi_ir_internal.h"
#include "../../classes/parse/cdd_cst_parser.h"
#include "../../classes/parse/cdd_cst_query.h"
#include "../../classes/parse/inspector.h"
#include "../../functions/parse/fs.h"
#include "../../functions/parse/macro_evaluator.h"
#include "../../functions/parse/preprocessor.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd_export.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Counter to simulate allocation failure in FFI IR extractor tests. */
C_CDD_EXPORT int g_ffi_extractor_alloc_fail = 0;

#ifdef CDD_BUILD_TESTS
/** @brief Flag to simulate class name lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_class_name = 0;
/** @brief Flag to simulate `is_visited` failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_is_visited = 0;
/** @brief Selector to simulate internal extractor step failures in tests. */
C_CDD_EXPORT int g_cdd_ffi_extractor_fail = 0;
/** @brief Flag to simulate CST node lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_cst_node = 0;
/** @brief Flag to simulate CST token lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_token = 0;
#endif

/**
 * @brief Converts a 64-bit signed integer to a string.
 *
 * @param[in] val Value to convert.
 * @param[in,out] buf Output buffer.
 * @param[in] buf_sz Size of output buffer.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t int64_to_str(int64_t val, char *buf, size_t buf_sz) {
  char temp[64];
  size_t i = 0;
  size_t j = 0;
  int neg = 0;
  uint64_t uval;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (buf == NULL || buf_sz == 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (val < 0) {
    neg = 1;
    uval = (uint64_t) - (val + 1) + 1;
  } else {
    uval = (uint64_t)val;
  }
  if (uval == 0) {
    temp[i++] = '0';
  } else {
    while (uval > 0) {
      temp[i++] = (char)('0' + (uval % 10));
      uval /= 10;
    }
  }
  if (neg) {
    temp[i++] = '-';
  }
  while (i > 0 && j < buf_sz - 1) {
    buf[j++] = temp[--i];
  }
  buf[j] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Adds a new node to the FFI IR.
 *
 * @param[in,out] ir Pointer to FFI IR structure.
 * @param[in] kind Kind of node to add.
 * @param[in] name Name of the node.
 * @param[out] out_node Optional pointer to receive the created node.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
C_CDD_EXPORT cdd_c_error_t ir_add_node(cdd_ffi_ir_t *ir,
                                       cdd_ffi_node_kind_t kind,
                                       const char *name,
                                       cdd_ffi_ir_node_t **out_node) {
  cdd_ffi_ir_node_t *node;

  if (!ir || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (ir->nodes_count >= ir->nodes_capacity) {
    size_t new_cap = ir->nodes_capacity == 0 ? 16 : ir->nodes_capacity * 2;
    cdd_ffi_ir_node_t *new_nodes = (cdd_ffi_ir_node_t *)CDD_REALLOC(
        ir->nodes, new_cap * sizeof(cdd_ffi_ir_node_t));
    if (!new_nodes)
      return CDD_C_ERROR_MEMORY;
    ir->nodes = new_nodes;
    ir->nodes_capacity = new_cap;
  }

  node = &ir->nodes[ir->nodes_count];
  memset(node, 0, sizeof(cdd_ffi_ir_node_t));
  node->kind = kind;
  node->name = CDD_STRDUP(name);
  if (!node->name)
    return CDD_C_ERROR_MEMORY;
  ir->nodes_count++;

  if (out_node) {
    *out_node = node;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Context for searching a CST node by name.
 */
struct find_node_ctx_t {
  const char *target_name;   /**< Target identifier name to match */
  cdd_cst_node_t **out_node; /**< Output pointer to receive the matched node */
};

/**
 * @brief Visitor to find a class declaration by name.
 * @param[in,out] node The current node.
 * @param[in,out] user_data Pointer to user data.
 * @return 1 to stop traversal, 0 otherwise.
 */
static cdd_c_error_t find_class_visitor(cdd_cst_node_t *node, void *user_data) {
  struct find_node_ctx_t *ctx = (struct find_node_ctx_t *)user_data;
  const char *target_name = ctx->target_name;
  cdd_cst_node_t **out_node = ctx->out_node;

  if (!*out_node && node->kind == CDD_CST_CLASS_DECLARATION) {
    size_t i;
    for (i = 0; i < node->num_children; i++) {
      if (node->children[i].val.token->kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *tok = node->children[i].val.token;
        if (tok->length == strlen(target_name) &&
            strncmp((const char *)tok->start, target_name, tok->length) == 0) {
          *out_node = node;
          break;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds a class declaration in a CST tree by its name.
 * @param[in] tree The CST tree.
 * @param[in] name The name to search for.
 * @param[out] out_node The matching node, or NULL.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t find_class_declaration_by_name(cdd_cst_tree_t *tree,
                                                    const char *name,
                                                    cdd_cst_node_t **out_node) {
  struct find_node_ctx_t ctx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_node = NULL;
  ctx.target_name = name;
  ctx.out_node = out_node;
  return cdd_cst_traverse_preorder(tree->root, find_class_visitor, &ctx);
}

/**
 * @brief Visitor to find a function definition by name.
 * @param[in,out] node The current node.
 * @param[in,out] user_data Pointer to user data.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t find_func_visitor(cdd_cst_node_t *node, void *user_data) {
  struct find_node_ctx_t *ctx = (struct find_node_ctx_t *)user_data;
  const char *target_name = ctx->target_name;
  cdd_cst_node_t **out_node = ctx->out_node;

  if (!*out_node && node->kind == CDD_CST_FUNCTION_DEFINITION) {
    size_t i;
    for (i = 0; i < node->num_children; i++) {
      if (node->children[i].val.token->kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *tok = node->children[i].val.token;
        if (tok->length == strlen(target_name) &&
            strncmp((const char *)tok->start, target_name, tok->length) == 0) {
          *out_node = node;
          break;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds a function definition in a CST tree by its name.
 * @param[in] tree The CST tree.
 * @param[in] name The name to search for.
 * @param[out] out_node The matching node, or NULL.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t find_func_definition_by_name(cdd_cst_tree_t *tree,
                                                  const char *name,
                                                  cdd_cst_node_t **out_node) {
  struct find_node_ctx_t ctx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_node = NULL;
  ctx.target_name = name;
  ctx.out_node = out_node;
  return cdd_cst_traverse_preorder(tree->root, find_func_visitor, &ctx);
}

/**
 * @brief Gets the first token of a node.
 * @param[in] node The node.
 * @param[out] out_tok The first token, or NULL.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t get_first_token(cdd_cst_node_t *node,
                                     cdd_token_t **out_tok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = node->children[0].val.token;
  return CDD_C_SUCCESS;
}

/**
 * @brief Gets the last token of a node.
 * @param[in] node The node.
 * @param[out] out_tok The last token, or NULL.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t get_last_token(cdd_cst_node_t *node,
                                    cdd_token_t **out_tok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (;;) {
    size_t last_idx = node->num_children - 1;
    if (node->children[last_idx].kind == CDD_CST_CHILD_TOKEN) {
      *out_tok = node->children[last_idx].val.token;
      return CDD_C_SUCCESS;
    }
    node = node->children[last_idx].val.node;
  }
}

/**
 * @brief Queries CST class declarations with test fault injection support.
 * @param[in] root Root CST node.
 * @param[out] out Query result structure.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t query_base_class_decls(cdd_cst_node_t *root,
                                            cdd_cst_query_result_t *out) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_ffi_extractor_fail == 1)
    return CDD_C_ERROR_MEMORY;
#endif
  return cdd_cst_find_nodes_by_type(root, CDD_CST_CLASS_DECLARATION, out);
}

/**
 * @brief Extracts a CST class identifier token with test fault injection
 * support.
 * @param[in] node Class CST node.
 * @param[out] out_tok Output class name token.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t query_class_name(cdd_cst_node_t *node,
                                      cdd_token_t **out_tok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_ffi_extractor_fail == 2)
    return CDD_C_ERROR_UNKNOWN;
#endif
  return get_class_name(node, out_tok);
}
/**
 * @brief Copies a CST trivia chain to an FFI trivia chain.
 * @param[in] in_trivia The input trivia chain.
 * @param[out] out_trivia Output parameter for the copied chain.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t copy_trivia_chain(const cdd_trivia_t *in_trivia,
                                       cdd_ffi_trivia_t **out_trivia) {
  cdd_ffi_trivia_t *head = NULL;
  cdd_ffi_trivia_t *tail = NULL;
  const cdd_trivia_t *curr = in_trivia;

  while (*out_trivia) {
    cdd_ffi_trivia_t *old_nxt = (*out_trivia)->next;
    C_CDD_FREE((*out_trivia)->text);
    C_CDD_FREE(*out_trivia);
    *out_trivia = old_nxt;
  }

  while (curr) {
    cdd_ffi_trivia_t *new_node =
        (cdd_ffi_trivia_t *)CDD_CALLOC(1, sizeof(cdd_ffi_trivia_t));
    if (!new_node) {
      cdd_ffi_trivia_t *tmp;
      tmp = head;
      while (tmp) {
        cdd_ffi_trivia_t *nxt = tmp->next;
        C_CDD_FREE(tmp->text);
        C_CDD_FREE(tmp);
        tmp = nxt;
      }
      return CDD_C_ERROR_MEMORY;
    }

    if (curr->kind == TRIVIA_WHITESPACE || curr->kind == TRIVIA_NEWLINE) {
      new_node->kind = CDD_FFI_TRIVIA_WHITESPACE;
    } else if (curr->kind == TRIVIA_LINE_COMMENT) {
      new_node->kind = CDD_FFI_TRIVIA_COMMENT_LINE;
    } else {
      new_node->kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
    }

    new_node->text = (char *)CDD_CALLOC(1, curr->length + 1);
    if (!new_node->text) {
      cdd_ffi_trivia_t *tmp;
      C_CDD_FREE(new_node);
      tmp = head;
      while (tmp) {
        cdd_ffi_trivia_t *nxt = tmp->next;
        C_CDD_FREE(tmp->text);
        C_CDD_FREE(tmp);
        tmp = nxt;
      }
      return CDD_C_ERROR_MEMORY;
    }
    memcpy(new_node->text, curr->start, curr->length);
    new_node->text[curr->length] = '\0';
    new_node->next = NULL;

    if (!head) {
      head = new_node;
      tail = new_node;
    } else {
      tail->next = new_node;
      tail = new_node;
    }
    curr = curr->next;
  }

  *out_trivia = head;
  return CDD_C_SUCCESS;
}

/**
 * @brief Deep-copies a `cdd_ffi_type_t` value for trampoline callback metadata.
 *
 * @param[in] src Source type descriptor.
 * @param[out] dst Destination type descriptor (zeroed on entry).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t
copy_ffi_type_shallow_sig(const cdd_ffi_type_t *src, cdd_ffi_type_t *dst) {
  memset(dst, 0, sizeof(*dst));
  dst->kind = src->kind;
  dst->is_const = src->is_const;
  dst->pointer_depth = src->pointer_depth;
  dst->array_size = src->array_size;
  if (src->ref_name) {
    dst->ref_name = CDD_STRDUP(src->ref_name);
    if (!dst->ref_name)
      return CDD_C_ERROR_MEMORY;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a simple C type slice (e.g., `const char *`, `struct Foo *`,
 * `int32_t`) into a `cdd_ffi_type_t`.
 *
 * @param[in] raw Start of C type text.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_type Destination FFI type structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t
parse_c_simple_type_str(const char *raw, size_t len, cdd_ffi_type_t *out_type) {
  char buf[256];
  char *p;
  size_t end;
  int ptr_depth;
  int is_const;
  int had_record_kw;
  cdd_c_error_t rc;

  memset(out_type, 0, sizeof(*out_type));
  if (len >= sizeof(buf))
    len = sizeof(buf) - 1;
  memcpy(buf, raw, len);
  buf[len] = '\0';

  p = buf;
  while (memchr(" \t\r\n", (unsigned char)*p, 4) != NULL)
    p++;
  end = strlen(p);
  while (end > 0 && memchr(" \t\r\n", (unsigned char)p[end - 1], 4) != NULL) {
    p[--end] = '\0';
  }

  is_const = 0;
  for (;;) {
    static const char *const k_prefixes[] = {"volatile ",
                                             "extern ",
                                             "NO_DISCARD_FN_PTR ",
                                             "NO_DISCARD ",
                                             "C_ABSTRACT_HTTP_API ",
                                             "C_CDD_EXPORT ",
                                             "C_ORM_EXPORT ",
                                             "C_ORM_NO_DISCARD ",
                                             "OCAML_ORM_EXPORT ",
                                             "OCAML_ORM_NO_DISCARD ",
                                             "OCAML_SERDE_EXPORT ",
                                             "OCAML_SERDE_NO_DISCARD ",
                                             "_Check_return_ ",
                                             "_Out_ ",
                                             "_In_ ",
                                             "_Inout_ ",
                                             "__inline__ ",
                                             "__inline ",
                                             "inline "};
    size_t pi;
    int matched_pfx = 0;
    if (strncmp(p, "const ", 6) == 0) {
      is_const = 1;
      p += 6;
      matched_pfx = 1;
    } else {
      for (pi = 0; pi < sizeof(k_prefixes) / sizeof(k_prefixes[0]); pi++) {
        size_t plen = strlen(k_prefixes[pi]);
        if (strncmp(p, k_prefixes[pi], plen) == 0) {
          p += plen;
          matched_pfx = 1;
          break;
        }
      }
    }
    if (!matched_pfx)
      break;
    while (memchr(" \t\r\n", (unsigned char)*p, 4) != NULL)
      p++;
  }

  end = strlen(p);
  ptr_depth = 0;
  for (;;) {
    while (end > 0 &&
           memchr("* \t\r\n", (unsigned char)p[end - 1], 5) != NULL) {
      if (p[end - 1] == '*')
        ptr_depth++;
      p[--end] = '\0';
    }
    if (end >= 5 && strcmp(p + end - 5, "const") == 0 &&
        (end == 5 ||
         (!isalnum((unsigned char)p[end - 6]) && p[end - 6] != '_'))) {
      is_const = 1;
      end -= 5;
      p[end] = '\0';
    } else if (end >= 8 && strcmp(p + end - 8, "volatile") == 0 &&
               (end == 8 ||
                (!isalnum((unsigned char)p[end - 9]) && p[end - 9] != '_'))) {
      end -= 8;
      p[end] = '\0';
    } else {
      break;
    }
  }

  had_record_kw = 0;
  if (strncmp(p, "struct ", 7) == 0) {
    p += 7;
    had_record_kw = 1;
  } else if (strncmp(p, "union ", 6) == 0) {
    p += 6;
    had_record_kw = 1;
  } else if (strncmp(p, "enum ", 5) == 0) {
    p += 5;
    while (memchr(" \t", (unsigned char)*p, 2) != NULL)
      p++;
    out_type->kind = CDD_FFI_KIND_ENUM_REF;
    out_type->is_const = is_const;
    out_type->pointer_depth = ptr_depth;
    out_type->ref_name = CDD_STRDUP(p);
    return out_type->ref_name ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
  }
  while (memchr(" \t", (unsigned char)*p, 2) != NULL)
    p++;

  if (strcmp(p, "void") == 0 && ptr_depth == 1 && !is_const) {
    out_type->kind = CDD_FFI_KIND_OPAQUE_PTR;
    out_type->pointer_depth = 0;
    return CDD_C_SUCCESS;
  }

  if (!had_record_kw) {
    static const char *const k_word_tds[] = {
        "size_t",           "ssize_t",     "ptrdiff_t",
        "intptr_t",         "uintptr_t",   "long",
        "unsigned long",    "signed long", "long int",
        "unsigned long int"};
    size_t wi;
    for (wi = 0; wi < sizeof(k_word_tds) / sizeof(k_word_tds[0]); wi++) {
      if (strcmp(p, k_word_tds[wi]) == 0) {
        out_type->kind = CDD_FFI_KIND_TYPEDEF_REF;
        out_type->is_const = is_const;
        out_type->pointer_depth = ptr_depth;
        out_type->ref_name = CDD_STRDUP(p);
        return out_type->ref_name ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
      }
    }
  }

  {
    const char *eff_p = p[0] != '\0' ? p : "int";
    rc = map_c_type_to_ffi_kind(eff_p, &out_type->kind);
    if (rc != CDD_C_SUCCESS)
      return rc;
    out_type->is_const = is_const;
    out_type->pointer_depth = ptr_depth;
    if (out_type->kind == CDD_FFI_KIND_STRUCT_REF) {
      out_type->ref_name = CDD_STRDUP(eff_p);
      if (!out_type->ref_name)
        return CDD_C_ERROR_MEMORY;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Splits a single trimmed C declaration/parameter into type and optional
 * name (preserving `[N]` as `array_size` for struct members when
 * `keep_fixed_array != 0`, or decaying to `pointer_depth++` for parameters).
 *
 * @param[in] param_str Trimmed declaration slice (`param_len > 0`).
 * @param[in] param_len Length of `param_str`.
 * @param[in] keep_fixed_array Non-zero for struct members, 0 for parameters.
 * @param[out] out_field Destination field structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t parse_c_decl_item(const char *param_str,
                                                  size_t param_len,
                                                  int keep_fixed_array,
                                                  cdd_ffi_field_t *out_field) {
  size_t id_start;
  size_t eff_len = param_len;
  long arr_sz = 0;

  memset(out_field, 0, sizeof(*out_field));
  if (eff_len > 2 && param_str[eff_len - 1] == ']') {
    size_t lb = eff_len - 1;
    while (lb > 0 && param_str[lb] != '[')
      lb--;
    if (param_str[lb] == '[') {
      arr_sz = strtol(param_str + lb + 1, NULL, 10);
      if (arr_sz <= 0)
        arr_sz = -1;
      eff_len = lb;
      while (eff_len > 0 &&
             memchr(" \t", (unsigned char)param_str[eff_len - 1], 2) != NULL)
        eff_len--;
    }
  }

  id_start = eff_len;
  while (id_start > 0 && (isalnum((unsigned char)param_str[id_start - 1]) ||
                          param_str[id_start - 1] == '_')) {
    id_start--;
  }

  if (id_start > 0 && id_start < eff_len) {
    size_t name_len = eff_len - id_start;
    char kw_probe[32];
    int is_type_kw = 0;

    if (name_len < sizeof(kw_probe) - 2) {
      kw_probe[0] = ' ';
      memcpy(kw_probe + 1, param_str + id_start, name_len);
      kw_probe[name_len + 1] = ' ';
      kw_probe[name_len + 2] = '\0';
      if (strstr(" int long short char void bool float double signed unsigned "
                 "const volatile ",
                 kw_probe) != NULL) {
        is_type_kw = 1;
      }
    }
    if (!is_type_kw) {
      cdd_c_error_t rc;
      out_field->name = (char *)CDD_CALLOC(name_len + 1, 1);
      if (!out_field->name)
        return CDD_C_ERROR_MEMORY;
      memcpy(out_field->name, param_str + id_start, name_len);
      rc = parse_c_simple_type_str(param_str, id_start, &out_field->type);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_field->name);
        out_field->name = NULL;
        return rc;
      }
      if (arr_sz > 0 && keep_fixed_array) {
        out_field->type.array_size = arr_sz;
      } else if (arr_sz != 0) {
        out_field->type.pointer_depth++;
        out_field->type.array_size = 0;
      }
      return CDD_C_SUCCESS;
    }
  }

  {
    cdd_c_error_t rc =
        parse_c_simple_type_str(param_str, eff_len, &out_field->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (arr_sz > 0 && keep_fixed_array) {
      out_field->type.array_size = arr_sz;
    } else if (arr_sz != 0) {
      out_field->type.pointer_depth++;
      out_field->type.array_size = 0;
    }
    return CDD_C_SUCCESS;
  }
}

/**
 * @brief Splits a single trimmed C parameter declaration into type and optional
 * name (decaying `[N]` parameter arrays to pointers per ISO C).
 *
 * @param[in] param_str Trimmed parameter slice (`param_len > 0`).
 * @param[in] param_len Length of `param_str`.
 * @param[out] out_field Destination parameter field structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t parse_c_param_item(const char *param_str,
                                                   size_t param_len,
                                                   cdd_ffi_field_t *out_field) {
  return parse_c_decl_item(param_str, param_len, 0, out_field);
}

/**
 * @brief Releases heap allocations owned by a parsed function-pointer
 * `cdd_ffi_type_t` descriptor (`fn_return_type` and `fn_params`).
 *
 * @param[in,out] t Non-NULL function-pointer type descriptor to clean up.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t parsed_func_ptr_type_free(cdd_ffi_type_t *t) {
  size_t pi;
  C_CDD_FREE(t->fn_return_type->ref_name);
  C_CDD_FREE(t->fn_return_type);
  t->fn_return_type = NULL;
  if (t->fn_params) {
    for (pi = 0; pi < t->fn_params_count; pi++) {
      C_CDD_FREE(t->fn_params[pi].name);
      C_CDD_FREE(t->fn_params[pi].type.ref_name);
    }
    C_CDD_FREE(t->fn_params);
    t->fn_params = NULL;
  }
  t->fn_params_count = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a C function-pointer declaration/parameter/typedef body of the
 * form `RetType (*Name)(Param1, Param2, ...)` into `out_name` and `out_type`.
 *
 * @param[in] decl Null-terminated declaration text (without trailing `;`).
 * @param[out] out_name Non-NULL pointer receiving duplicated identifier name
 * (or NULL if unnamed).
 * @param[out] out_type Destination FFI type descriptor.
 * @return CDD_C_SUCCESS if matched and parsed, CDD_C_ERROR_NOT_FOUND if `decl`
 * is not a function-pointer declaration, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t parse_c_func_ptr_decl(
    const char *decl, char **out_name, cdd_ffi_type_t *out_type) {
  const char *open1;
  const char *star;
  const char *close1;
  const char *open2;
  const char *close2;
  const char *id_s;
  const char *id_e;
  cdd_c_error_t rc;

  *out_name = NULL;
  memset(out_type, 0, sizeof(*out_type));

  open1 = strchr(decl, '(');
  if (!open1)
    return CDD_C_ERROR_NOT_FOUND;
  star = open1 + 1;
  while (memchr(" \t\r\n", (unsigned char)*star, 4) != NULL)
    star++;
  if (*star != '*')
    return CDD_C_ERROR_NOT_FOUND;
  id_s = star + 1;
  while (memchr(" \t\r\n*", (unsigned char)*id_s, 5) != NULL)
    id_s++;
  close1 = strchr(id_s, ')');
  if (!close1)
    return CDD_C_ERROR_NOT_FOUND;
  id_e = close1;
  while (id_e > id_s && memchr(" \t\r\n", (unsigned char)id_e[-1], 4) != NULL)
    id_e--;

  open2 = close1 + 1;
  while (memchr(" \t\r\n", (unsigned char)*open2, 4) != NULL)
    open2++;
  if (*open2 != '(')
    return CDD_C_ERROR_NOT_FOUND;
  close2 = strrchr(open2, ')');
  if (!close2)
    return CDD_C_ERROR_NOT_FOUND;

  out_type->kind = CDD_FFI_KIND_FUNCTION_PTR;
  out_type->fn_return_type =
      (cdd_ffi_type_t *)CDD_CALLOC(1, sizeof(cdd_ffi_type_t));
  if (!out_type->fn_return_type)
    return CDD_C_ERROR_MEMORY;

  rc = parse_c_simple_type_str(decl, (size_t)(open1 - decl),
                               out_type->fn_return_type);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, parsed_func_ptr_type_free(out_type));
  }

  if (id_e > id_s) {
    size_t nlen = (size_t)(id_e - id_s);
    *out_name = (char *)CDD_CALLOC(nlen + 1, 1);
    if (!*out_name) {
      return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                            parsed_func_ptr_type_free(out_type));
    }
    memcpy(*out_name, id_s, nlen);
  }

  {
    const char *cur = open2 + 1;
    while (cur < close2) {
      const char *seg_end;
      int depth;
      size_t seg_len;
      const char *trim_s;
      const char *trim_e;

      depth = 0;
      seg_end = cur;
      while (seg_end < close2) {
        if (*seg_end == '(')
          depth++;
        else if (*seg_end == ')')
          depth--;
        else if (*seg_end == ',' && depth == 0)
          break;
        seg_end++;
      }

      trim_s = cur;
      trim_e = seg_end;
      while (trim_s < trim_e &&
             memchr(" \t\r\n", (unsigned char)*trim_s, 4) != NULL)
        trim_s++;
      while (trim_e > trim_s &&
             memchr(" \t\r\n", (unsigned char)trim_e[-1], 4) != NULL)
        trim_e--;
      seg_len = (size_t)(trim_e - trim_s);

      if (seg_len == 3 && strncmp(trim_s, "...", 3) == 0) {
        out_type->fn_is_variadic = 1;
      } else if (seg_len > 0 &&
                 !(seg_len == 4 && strncmp(trim_s, "void", 4) == 0)) {
        cdd_ffi_field_t *new_params;
        new_params = (cdd_ffi_field_t *)CDD_REALLOC(
            out_type->fn_params,
            (out_type->fn_params_count + 1) * sizeof(cdd_ffi_field_t));
        if (!new_params) {
          C_CDD_FREE(*out_name);
          *out_name = NULL;
          return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                parsed_func_ptr_type_free(out_type));
        }
        out_type->fn_params = new_params;
        rc = parse_c_param_item(
            trim_s, seg_len, &out_type->fn_params[out_type->fn_params_count]);
        if (rc != CDD_C_SUCCESS) {
          out_type->fn_params_count++;
          C_CDD_FREE(*out_name);
          *out_name = NULL;
          return cdd_c_keep_err(rc, parsed_func_ptr_type_free(out_type));
        }
        out_type->fn_params_count++;
      }

      cur = (seg_end < close2) ? (seg_end + 1) : close2;
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Populates callback signature metadata on a C++ `_Trampoline` vtable
 * field (`void *ctx` plus optional virtual method parameters).
 *
 * @param[in,out] field Target trampoline callback field.
 * @param[in] vm Optional virtual method descriptor (NULL for AddRef/Release).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t populate_trampoline_cb_sig(
    cdd_ffi_field_t *field, const cdd_ffi_virtual_method_t *vm) {
  size_t total_params;
  size_t p_idx;
  cdd_c_error_t rc;

  field->type.kind = CDD_FFI_KIND_FUNCTION_PTR;
  field->type.fn_return_type =
      (cdd_ffi_type_t *)CDD_CALLOC(1, sizeof(cdd_ffi_type_t));
  if (!field->type.fn_return_type)
    return CDD_C_ERROR_MEMORY;

  if (vm) {
    rc =
        copy_ffi_type_shallow_sig(&vm->return_type, field->type.fn_return_type);
    if (rc != CDD_C_SUCCESS)
      return rc;
    total_params = vm->args_count + 1;
  } else {
    field->type.fn_return_type->kind = CDD_FFI_KIND_VOID;
    total_params = 1;
  }

  field->type.fn_params =
      (cdd_ffi_field_t *)CDD_CALLOC(total_params, sizeof(cdd_ffi_field_t));
  if (!field->type.fn_params)
    return CDD_C_ERROR_MEMORY;
  field->type.fn_params_count = total_params;

  field->type.fn_params[0].name = CDD_STRDUP("ctx");
  if (!field->type.fn_params[0].name)
    return CDD_C_ERROR_MEMORY;
  field->type.fn_params[0].type.kind = CDD_FFI_KIND_OPAQUE_PTR;

  if (vm) {
    for (p_idx = 0; p_idx < vm->args_count; p_idx++) {
      if (vm->args[p_idx].name) {
        field->type.fn_params[p_idx + 1].name =
            CDD_STRDUP(vm->args[p_idx].name);
        if (!field->type.fn_params[p_idx + 1].name)
          return CDD_C_ERROR_MEMORY;
      }
      rc = copy_ffi_type_shallow_sig(&vm->args[p_idx].type,
                                     &field->type.fn_params[p_idx + 1].type);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans raw header text to extract `typedef Ret (*Name)(Args);`
 * function-pointer typedefs, struct callback field signatures, and packed
 * struct attributes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] content Raw C/C++ header content.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t
extract_func_ptr_typedefs_and_packed(cdd_ffi_ir_t *ir, const char *content) {
  int global_pack_1;
  const char *p;
  size_t k;

  global_pack_1 = (strstr(content, "#pragma pack(1)") != NULL ||
                   strstr(content, "#pragma pack(push,") != NULL)
                      ? 1
                      : 0;

  if (global_pack_1) {
    for (k = 0; k < ir->nodes_count; k++) {
      if (ir->nodes[k].kind == CDD_FFI_NODE_STRUCT ||
          ir->nodes[k].kind == CDD_FFI_NODE_UNION) {
        ir->nodes[k].is_packed = 1;
      }
    }
  }

  for (k = 0; k < ir->nodes_count; k++) {
    if ((ir->nodes[k].kind == CDD_FFI_NODE_STRUCT ||
         ir->nodes[k].kind == CDD_FFI_NODE_UNION) &&
        ir->nodes[k].name) {
      char pattern[256];
      const char *search_p;
      const char *cand;
      const char *found;
      size_t pat_len;
#if defined(_MSC_VER)
      sprintf_s(pattern, sizeof(pattern), "struct %s", ir->nodes[k].name);
#else
      CDD_SNPRINTF(pattern, sizeof(pattern), "struct %s", ir->nodes[k].name);
#endif
      pat_len = strlen(pattern);
      search_p = content;
      found = NULL;
      while ((cand = strstr(search_p, pattern)) != NULL) {
        const char *after = cand + pat_len;
        const char *lb = strchr(after, '{');
        search_p = after;
        if (isalnum((unsigned char)*after) || *after == '_')
          continue;
        if (!lb)
          break;
        {
          size_t span_to_lb = (size_t)(lb - after);
          if (memchr(after, ';', span_to_lb) != NULL ||
              memchr(after, '*', span_to_lb) != NULL ||
              memchr(after, ',', span_to_lb) != NULL) {
            continue;
          }
          if (memchr(after, ')', span_to_lb) != NULL &&
              strstr(after, "__attribute__") == NULL) {
            continue;
          }
        }
        found = cand;
        break;
      }
      if (found) {
        const char *lbrace = strchr(found, '{');
        const char *rbrace = strchr(lbrace, '}');
        if (rbrace) {
          const char *semi = strchr(rbrace, ';');
          if (semi) {
            size_t span = (size_t)(semi - found);
            if (span < 4096) {
              const char *attr = strstr(found, "packed");
              if (attr && attr < semi) {
                ir->nodes[k].is_packed = 1;
              }
            }
          }
          {
            const char *stmt = lbrace + 1;
            while (stmt < rbrace) {
              const char *stmt_end = strchr(stmt, ';');
              if (!stmt_end || stmt_end > rbrace)
                break;
              if (memchr(stmt, '(', (size_t)(stmt_end - stmt))) {
                char decl_buf[512];
                size_t dlen = (size_t)(stmt_end - stmt);
                if (dlen < sizeof(decl_buf)) {
                  char *cb_name = NULL;
                  cdd_ffi_type_t cb_type;
                  cdd_c_error_t fp_rc;
                  memcpy(decl_buf, stmt, dlen);
                  decl_buf[dlen] = '\0';
                  fp_rc = parse_c_func_ptr_decl(decl_buf, &cb_name, &cb_type);
                  if (fp_rc == CDD_C_ERROR_MEMORY) {
                    C_CDD_FREE(cb_name);
                    return fp_rc;
                  }
                  if (fp_rc == CDD_C_SUCCESS && cb_name) {
                    size_t f_idx;
                    int matched = 0;
                    for (f_idx = 0; f_idx < ir->nodes[k].fields_count;
                         f_idx++) {
                      if (ir->nodes[k].fields[f_idx].name &&
                          strcmp(ir->nodes[k].fields[f_idx].name, cb_name) ==
                              0) {
                        if (ir->nodes[k].fields[f_idx].type.ref_name) {
                          C_CDD_FREE(ir->nodes[k].fields[f_idx].type.ref_name);
                        }
                        ir->nodes[k].fields[f_idx].type = cb_type;
                        C_CDD_FREE(cb_name);
                        matched = 1;
                        break;
                      }
                    }
                    if (!matched) {
                      cdd_ffi_field_t *nf = (cdd_ffi_field_t *)CDD_REALLOC(
                          ir->nodes[k].fields, (ir->nodes[k].fields_count + 1) *
                                                   sizeof(cdd_ffi_field_t));
                      if (!nf) {
                        C_CDD_FREE(cb_name);
                        return cdd_c_keep_err(
                            CDD_C_ERROR_MEMORY,
                            parsed_func_ptr_type_free(&cb_type));
                      }
                      ir->nodes[k].fields = nf;
                      memset(&ir->nodes[k].fields[ir->nodes[k].fields_count], 0,
                             sizeof(cdd_ffi_field_t));
                      ir->nodes[k].fields[ir->nodes[k].fields_count].name =
                          cb_name;
                      ir->nodes[k].fields[ir->nodes[k].fields_count].type =
                          cb_type;
                      ir->nodes[k].fields_count++;
                    }
                  } else {
                    C_CDD_FREE(cb_name);
                    if (fp_rc == CDD_C_SUCCESS) {
                      fp_rc = parsed_func_ptr_type_free(&cb_type);
                    }
                  }
                }
              }
              stmt = stmt_end + 1;
            }
          }
        }
      }
    }
  }

  p = content;
  while ((p = strstr(p, "typedef ")) != NULL) {
    if (p == content || memchr("\n\r \t;", (unsigned char)p[-1], 5) != NULL) {
      const char *semi = strchr(p + 8, ';');
      const char *brace = strchr(p + 8, '{');
      if (semi && (!brace || brace > semi)) {
        size_t dlen = (size_t)(semi - (p + 8));
        if (dlen < 512) {
          char decl_buf[512];
          char *td_name = NULL;
          cdd_ffi_type_t td_type;
          cdd_c_error_t fp_rc;
          memcpy(decl_buf, p + 8, dlen);
          decl_buf[dlen] = '\0';
          fp_rc = parse_c_func_ptr_decl(decl_buf, &td_name, &td_type);
          if (fp_rc == CDD_C_ERROR_MEMORY) {
            C_CDD_FREE(td_name);
            return fp_rc;
          }
          if (fp_rc == CDD_C_SUCCESS && td_name) {
            int exists = 0;
            for (k = 0; k < ir->nodes_count; k++) {
              if (ir->nodes[k].name &&
                  strcmp(ir->nodes[k].name, td_name) == 0) {
                exists = 1;
                break;
              }
            }
            if (!exists) {
              cdd_ffi_ir_node_t *td_node = NULL;
              cdd_c_error_t add_rc =
                  ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, td_name, &td_node);
              if (add_rc != CDD_C_SUCCESS) {
                C_CDD_FREE(td_name);
                return cdd_c_keep_err(add_rc,
                                      parsed_func_ptr_type_free(&td_type));
              }
              C_CDD_FREE(td_name);
              td_node->return_or_base_type = td_type;
            } else {
              C_CDD_FREE(td_name);
              fp_rc = parsed_func_ptr_type_free(&td_type);
            }
          } else {
            C_CDD_FREE(td_name);
            if (fp_rc == CDD_C_SUCCESS) {
              fp_rc = parsed_func_ptr_type_free(&td_type);
            }
          }
        }
      }
    }
    p += 8;
  }

  /* Scan top-level C function prototypes/definitions containing callback
   * parameters (`(*name)(...)`) skipped by `c_inspector_extract_signatures` */
  {
    const char *line = content;
    int brace_depth = 0;
    while (*line != '\0') {
      const char *eol = strchr(line, '\n');
      size_t llen = eol ? (size_t)(eol - line) : strlen(line);
      if (brace_depth == 0 && llen > 0 && llen < 512) {
        const char *ls = line;
        size_t rem = llen;
        while (rem > 0 && memchr(" \t", (unsigned char)*ls, 2) != NULL) {
          ls++;
          rem--;
        }
        if (rem > 0 && memchr("#/*}", (unsigned char)*ls, 4) == NULL &&
            strncmp(ls, "typedef ", 8) != 0 && strncmp(ls, "struct ", 7) != 0 &&
            strncmp(ls, "union ", 6) != 0 && strncmp(ls, "enum ", 5) != 0 &&
            strncmp(ls, "class ", 6) != 0 && strncmp(ls, "template", 8) != 0 &&
            strstr(ls, "(*") != NULL) {
          const char *open_p = (const char *)memchr(ls, '(', rem);
          const char *close_p = NULL;
          if (open_p && open_p > ls) {
            size_t si;
            for (si = rem; si > 0; si--) {
              if (ls[si - 1] == ')') {
                close_p = ls + (si - 1);
                break;
              }
            }
          }
          if (open_p && close_p && close_p > open_p) {
            const char *id_e = open_p;
            const char *id_s;
            while (memchr(" \t", (unsigned char)id_e[-1], 2) != NULL)
              id_e--;
            id_s = id_e;
            while (id_s > ls &&
                   (isalnum((unsigned char)id_s[-1]) || id_s[-1] == '_'))
              id_s--;
            if (id_e > id_s && id_s > ls) {
              char fn_nm[128];
              size_t fn_len = (size_t)(id_e - id_s);
              if (fn_len < sizeof(fn_nm) &&
                  !(fn_len == 13 && strncmp(id_s, "__attribute__", 13) == 0)) {
                int already = 0;
                memcpy(fn_nm, id_s, fn_len);
                fn_nm[fn_len] = '\0';
                for (k = 0; k < ir->nodes_count; k++) {
                  if (ir->nodes[k].name &&
                      strcmp(ir->nodes[k].name, fn_nm) == 0) {
                    already = 1;
                    break;
                  }
                }
                if (!already) {
                  cdd_ffi_ir_node_t *fn_node = NULL;
                  cdd_c_error_t add_rc =
                      ir_add_node(ir, CDD_FFI_NODE_FUNCTION, fn_nm, &fn_node);
                  if (add_rc != CDD_C_SUCCESS)
                    return add_rc;
                  add_rc = parse_c_simple_type_str(
                      ls, (size_t)(id_s - ls), &fn_node->return_or_base_type);
                  if (add_rc != CDD_C_SUCCESS)
                    return add_rc;
                  {
                    char p_buf[512];
                    size_t p_len = (size_t)(close_p - (open_p + 1));
                    char *cb_nm = NULL;
                    cdd_ffi_type_t cb_t;
                    cdd_c_error_t fp_rc;
                    memcpy(p_buf, open_p + 1, p_len);
                    p_buf[p_len] = '\0';
                    fp_rc = parse_c_func_ptr_decl(p_buf, &cb_nm, &cb_t);
                    if (fp_rc == CDD_C_ERROR_MEMORY) {
                      C_CDD_FREE(cb_nm);
                      return fp_rc;
                    }
                    if (fp_rc == CDD_C_SUCCESS) {
                      fn_node->fields = (cdd_ffi_field_t *)CDD_CALLOC(
                          1, sizeof(cdd_ffi_field_t));
                      if (!fn_node->fields) {
                        C_CDD_FREE(cb_nm);
                        return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                              parsed_func_ptr_type_free(&cb_t));
                      }
                      fn_node->fields[0].name =
                          cb_nm ? cb_nm : CDD_STRDUP("cb");
                      if (!fn_node->fields[0].name) {
                        C_CDD_FREE(fn_node->fields);
                        fn_node->fields = NULL;
                        return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                              parsed_func_ptr_type_free(&cb_t));
                      }
                      fn_node->fields[0].type = cb_t;
                      fn_node->fields_count = 1;
                    } else {
                      C_CDD_FREE(cb_nm);
                    }
                  }
                }
              }
            }
          }
        }
      }
      {
        size_t bi;
        for (bi = 0; bi < llen; bi++) {
          if (line[bi] == '{')
            brace_depth++;
          else if (line[bi] == '}' && brace_depth > 0)
            brace_depth--;
        }
      }
      if (!eol)
        break;
      line = eol + 1;
    }
  }

  return CDD_C_SUCCESS;
}

static NO_DISCARD cdd_c_error_t
ffi_enrich_c_header_exports(cdd_ffi_ir_t *ir, const char *raw_content,
                            struct PreprocessorContext *pp_ctx);

/**
 * @brief Extracts types, functions, macros, base classes, and virtual method
 * trampolines from a single header file into the FFI IR.
 *
 * @param[in,out] ir Target FFI IR structure to populate.
 * @param[in] filename Path to the header file being analyzed.
 * @param[in] content Raw source text of the header file.
 * @param[in] config Optional bindings generation configuration.
 * @param[in] tree_full Optional parsed CST tree for trivia attachment.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
static cdd_c_error_t extract_single_file_exports_impl(
    cdd_ffi_ir_t *ir, const char *filename, const char *content,
    const cdd_generate_bindings_config_t *config, cdd_cst_tree_t *tree_full) {
  cdd_c_error_t rc;
  size_t i;
  struct TypeDefList types;
  struct FuncSigList sigs;
  if (config) {
    /* Reserved for configuration-specific single-file extraction flags */
  }

  memset(&types, 0, sizeof(types));

  /* Extract Types */
  rc = c_inspector_scan_file_types(filename, &types);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, type_def_list_free(&types));
  }

  for (i = 0; i < types.size; i++) {
    cdd_ffi_ir_node_t *node = NULL;
    size_t ex_i;
    for (ex_i = 0; ex_i < ir->nodes_count; ex_i++) {
      if (ir->nodes[ex_i].name &&
          strcmp(ir->nodes[ex_i].name, types.items[i].name) == 0) {
        if (types.items[i].kind == KIND_ENUM &&
            ir->nodes[ex_i].kind == CDD_FFI_NODE_ENUM) {
          node = &ir->nodes[ex_i];
          break;
        }
        if (types.items[i].kind != KIND_ENUM &&
            ir->nodes[ex_i].kind == CDD_FFI_NODE_STRUCT) {
          node = &ir->nodes[ex_i];
          break;
        }
      }
    }
    if (node && (node->variants_count > 0 || node->fields_count > 0)) {
      continue;
    }
    if (types.items[i].kind == KIND_ENUM) {
      if (!node) {
        rc = ir_add_node(ir, CDD_FFI_NODE_ENUM, types.items[i].name, &node);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_types;
      }
      if (tree_full) {
        /* CST parser currently does not structure enums as declarations we can
         * look up by name. */
      }
      if (types.items[i].details.enum_members->size > 0) {
        size_t j;
        struct EnumMembers *em = types.items[i].details.enum_members;
        node->variants_count = em->size;
        node->variants = (cdd_ffi_enum_variant_t *)CDD_CALLOC(
            em->size, sizeof(cdd_ffi_enum_variant_t));
        if (!node->variants) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup_types;
        }
        for (j = 0; j < em->size; j++) {
          node->variants[j].name = CDD_STRDUP(em->members[j]);
          node->variants[j].value = CDD_STRDUP(em->members[j]);
          if (!node->variants[j].name || !node->variants[j].value) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup_types;
          }
        }
      }
    } else {
      if (!node) {
        rc = ir_add_node(ir, CDD_FFI_NODE_STRUCT, types.items[i].name, &node);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_types;
      }
      if (tree_full) {
        cdd_cst_node_t *cst_node = NULL;
        rc = find_class_declaration_by_name(tree_full, types.items[i].name,
                                            &cst_node);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_types;
#ifdef CDD_BUILD_TESTS
        if (g_cdd_ffi_fail_cst_node)
          cst_node = NULL;
#endif
        if (cst_node) {
          cdd_token_t *first = NULL;
          cdd_token_t *last = NULL;
          rc = get_first_token(cst_node, &first);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_types;
          rc = get_last_token(cst_node, &last);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_types;
          if (first->leading_trivia) {
            rc =
                copy_trivia_chain(first->leading_trivia, &node->leading_trivia);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_types;
          }
          if (last->trailing_trivia) {
            rc = copy_trivia_chain(last->trailing_trivia,
                                   &node->trailing_trivia);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_types;
          }
        }
      }
      /* Add parsing for base classes from CST */
      {
        cdd_cst_tree_t *tree_base = NULL;
        cdd_cst_query_result_t structs_base = {0};
        size_t si;
        az_span span_base;
        cdd_c_error_t base_rc;
        span_base = az_span_create_from_str(content);
        base_rc = cdd_cst_parse(span_base, &tree_base);
        if (base_rc == CDD_C_ERROR_UNKNOWN) {
          return cdd_c_keep_err(base_rc, type_def_list_free(&types));
        }
        if (base_rc == CDD_C_SUCCESS) {
          rc = query_base_class_decls(tree_base->root, &structs_base);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_base_tree;
          for (si = 0; si < structs_base.size; si++) {
            cdd_cst_node_t *s_node = structs_base.nodes[si];
            cdd_token_t *name_tok = NULL;
            rc = query_class_name(s_node, &name_tok);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_base_tree;
#ifdef CDD_BUILD_TESTS
            if (g_cdd_ffi_fail_class_name)
              name_tok = NULL;
#endif
            if (name_tok && name_tok->length == strlen(types.items[i].name) &&
                strncmp((const char *)name_tok->start, types.items[i].name,
                        name_tok->length) == 0) {
              /* Find CDD_CST_BASE_CLASS_LIST */
              size_t c_idx;
              int found_base_list = 0;
              for (c_idx = 0; c_idx < s_node->num_children; c_idx++) {
                if (s_node->children[c_idx].kind == CDD_CST_CHILD_NODE &&
                    s_node->children[c_idx].val.node->kind ==
                        CDD_CST_BASE_CLASS_LIST) {
                  cdd_cst_node_t *base_list = s_node->children[c_idx].val.node;
                  size_t b_idx;
                  if (node->base_classes) {
                    size_t prev_bi;
                    for (prev_bi = 0; prev_bi < node->base_classes_count;
                         prev_bi++) {
                      C_CDD_FREE(node->base_classes[prev_bi].name);
                      C_CDD_FREE(node->base_classes[prev_bi].access);
                    }
                    C_CDD_FREE(node->base_classes);
                    node->base_classes = NULL;
                  }
                  node->base_classes_count = 0;
                  for (b_idx = 0; b_idx < base_list->num_children; b_idx++) {
                    if (base_list->children[b_idx].kind == CDD_CST_CHILD_NODE) {
                      node->base_classes_count++;
                    }
                  }
                  node->base_classes = (cdd_ffi_base_class_t *)CDD_CALLOC(
                      node->base_classes_count, sizeof(cdd_ffi_base_class_t));
                  if (!node->base_classes) {
                    node->base_classes_count = 0;
                    rc = CDD_C_ERROR_MEMORY;
                    goto cleanup_base_tree;
                  }
                  {
                    size_t bi = 0;
                    for (b_idx = 0; b_idx < base_list->num_children; b_idx++) {
                      if (base_list->children[b_idx].kind ==
                          CDD_CST_CHILD_NODE) {
                        cdd_cst_node_t *base_spec =
                            base_list->children[b_idx].val.node;
                        size_t s_idx;
                        for (s_idx = 0; s_idx < base_spec->num_children;
                             s_idx++) {
                          cdd_token_t *tok =
                              base_spec->children[s_idx].val.token;
                          if (tok->kind == CDD_TOKEN_KEYWORD_VIRTUAL) {
                            node->base_classes[bi].is_virtual = 1;
                          } else if (tok->kind == CDD_TOKEN_IDENTIFIER) {
                            char *bname = (char *)CDD_CALLOC(tok->length + 1,
                                                             sizeof(char));
                            if (!bname) {
                              rc = CDD_C_ERROR_MEMORY;
                              goto cleanup_base_tree;
                            }
                            memcpy(bname, tok->start, tok->length);
                            bname[tok->length] = '\0';
                            node->base_classes[bi].name = bname;
                          }
                        }
                        bi++;
                      }
                    }
                  }
                  found_base_list = 1;
                  break;
                }
              }
              if (found_base_list)
                break;
            }
          }
        cleanup_base_tree:
          C_CDD_FREE(structs_base.nodes);
          rc = cdd_c_keep_err(rc, cdd_cst_tree_free(tree_base));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_types;
        }
      }

      if (types.items[i].details.struct_fields->size > 0) {
        size_t j;
        struct StructFields *sf = types.items[i].details.struct_fields;
        node->fields_count = sf->size;
        node->fields =
            (cdd_ffi_field_t *)CDD_CALLOC(sf->size, sizeof(cdd_ffi_field_t));
#ifdef CDD_BUILD_TESTS
        if (g_cdd_ffi_extractor_fail == 3) {
          C_CDD_FREE(node->fields);
          node->fields = NULL;
        }
#endif
        if (!node->fields) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup_types;
        }
        for (j = 0; j < sf->size; j++) {
          const char *target_c_type;
          node->fields[j].name = CDD_STRDUP(sf->fields[j].name);
          if (!node->fields[j].name) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup_types;
          }
          target_c_type = sf->fields[j].ref[0] != '\0' ? sf->fields[j].ref
                                                       : sf->fields[j].type;
          rc =
              map_c_type_to_ffi_kind(target_c_type, &node->fields[j].type.kind);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_types;
          if (node->fields[j].type.kind == CDD_FFI_KIND_STRUCT_REF) {
            node->fields[j].type.ref_name = CDD_STRDUP(target_c_type);
#ifdef CDD_BUILD_TESTS
            if (g_cdd_ffi_extractor_fail == 4) {
              C_CDD_FREE(node->fields[j].type.ref_name);
              node->fields[j].type.ref_name = NULL;
            }
#endif
            if (!node->fields[j].type.ref_name) {
              rc = CDD_C_ERROR_MEMORY;
              goto cleanup_types;
            }
          } else {
            switch (node->fields[j].type.kind) {
            case CDD_FFI_KIND_TEMPLATE_STRUCT_REF:
            case CDD_FFI_KIND_STD_VECTOR:
            case CDD_FFI_KIND_STD_SHARED_PTR:
            case CDD_FFI_KIND_STD_UNIQUE_PTR: {
              rc = parse_template_type(target_c_type, &node->fields[j].type);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_types;
              break;
            }
            default:
              break;
            }
          }
        }
      }
    }
  }
cleanup_types:
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, type_def_list_free(&types));
  }
  rc = type_def_list_free(&types);

  /* Extract Functions */
  memset(&sigs, 0, sizeof(sigs));

  rc = c_inspector_extract_signatures(content, &sigs);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, func_sig_list_free(&sigs));
  }

  for (i = 0; i < sigs.size; i++) {
    cdd_ffi_ir_node_t *node = NULL;
    const char *lparen;
    const char *rparen;
    rc = ir_add_node(ir, CDD_FFI_NODE_FUNCTION, sigs.items[i].name, &node);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sigs;
    if (tree_full) {
      cdd_cst_node_t *cst_node = NULL;
      rc = find_func_definition_by_name(tree_full, sigs.items[i].name,
                                        &cst_node);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sigs;
#ifdef CDD_BUILD_TESTS
      if (g_cdd_ffi_fail_cst_node)
        cst_node = NULL;
#endif
      if (cst_node) {
        cdd_token_t *first = NULL;
        cdd_token_t *last = NULL;
        rc = get_first_token(cst_node, &first);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_sigs;
        rc = get_last_token(cst_node, &last);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_sigs;
#ifdef CDD_BUILD_TESTS
        if (g_cdd_ffi_fail_token) {
          first = NULL;
          last = NULL;
        }
#endif
        if (first && first->leading_trivia) {
          rc = copy_trivia_chain(first->leading_trivia, &node->leading_trivia);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_sigs;
        }
        if (last && last->trailing_trivia) {
          rc = copy_trivia_chain(last->trailing_trivia, &node->trailing_trivia);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_sigs;
        }
      }
    }

    node->return_or_base_type.kind = CDD_FFI_KIND_VOID;
    node->is_variadic = sigs.items[i].is_variadic;
    if (sigs.items[i].doc) {
      node->doc = CDD_STRDUP(sigs.items[i].doc);
      if (!node->doc) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup_sigs;
      }
      if (strstr(sigs.items[i].doc, "@ffi_release_gil") ||
          strstr(sigs.items[i].doc, "@blocking")) {
        node->requires_gil_release = 1;
      }
    }
    lparen = strchr(sigs.items[i].sig, '(');
    rparen = strrchr(sigs.items[i].sig, ')');
    if (rparen > lparen + 1) {
      char params_str[1024];
      char *seg_start;
      size_t len = (size_t)(rparen - lparen - 1);
      if (len >= sizeof(params_str))
        len = sizeof(params_str) - 1;
#if defined(_MSC_VER)
      strncpy_s(params_str, sizeof(params_str), lparen + 1, len);
#else
      strncpy(params_str, lparen + 1, len);
#endif
      params_str[len] = '\0';

      seg_start = params_str;
      for (;;) {
        char *seg_end = seg_start;
        char *param_trim;
        int pdepth = 0;
        char saved_ch;

        while (*seg_end != '\0') {
          if (*seg_end == '(')
            pdepth++;
          else if (*seg_end == ')')
            pdepth--;
          else if (*seg_end == ',' && pdepth == 0)
            break;
          seg_end++;
        }
        saved_ch = *seg_end;
        *seg_end = '\0';

        param_trim = seg_start;
        while (memchr(" \t", (unsigned char)*param_trim, 2) != NULL)
          param_trim++;
        {
          size_t plen = strlen(param_trim);
          while (plen > 0 &&
                 memchr(" \t", (unsigned char)param_trim[plen - 1], 2) != NULL)
            param_trim[--plen] = '\0';
        }

        if (param_trim[0] != '\0' && strcmp(param_trim, "void") != 0 &&
            strcmp(param_trim, "...") != 0) {
          cdd_ffi_field_t *new_fields;
          size_t new_cap = node->fields_count + 1;
          new_fields = (cdd_ffi_field_t *)CDD_REALLOC(
              node->fields, new_cap * sizeof(cdd_ffi_field_t));
          if (!new_fields) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup_sigs;
          }
          node->fields = new_fields;
          memset(&node->fields[node->fields_count], 0, sizeof(cdd_ffi_field_t));

          {
            char *last_space = strrchr(param_trim, ' ');
            char *name = last_space ? last_space + 1 : param_trim;
            char *astx = strchr(name, '*');
            if (astx)
              name = astx + 1;

            node->fields[node->fields_count].name = CDD_STRDUP(name);
            if (!node->fields[node->fields_count].name) {
              node->fields_count++;
              rc = CDD_C_ERROR_MEMORY;
              goto cleanup_sigs;
            }
            node->fields[node->fields_count].type.kind = CDD_FFI_KIND_INT32;
            node->fields[node->fields_count].intent = CDD_FFI_INTENT_UNKNOWN;

            if (node->doc) {
              char search_out[128], search_in[128], search_inout[128];
#if defined(_MSC_VER)
              sprintf_s(search_out, sizeof(search_out), "@param[out] %.100s",
                        name);
              sprintf_s(search_in, sizeof(search_in), "@param[in] %.100s",
                        name);
              sprintf_s(search_inout, sizeof(search_inout),
                        "@param[in,out] %.100s", name);
#else
              CDD_SNPRINTF(search_out, sizeof(search_out), "@param[out] %.100s",
                           name);
              CDD_SNPRINTF(search_in, sizeof(search_in), "@param[in] %.100s",
                           name);
              CDD_SNPRINTF(search_inout, sizeof(search_inout),
                           "@param[in,out] %.100s", name);
#endif
              if (strstr(node->doc, search_inout)) {
                node->fields[node->fields_count].intent = CDD_FFI_INTENT_INOUT;
              } else if (strstr(node->doc, search_out)) {
                node->fields[node->fields_count].intent = CDD_FFI_INTENT_OUT;
              } else if (strstr(node->doc, search_in)) {
                node->fields[node->fields_count].intent = CDD_FFI_INTENT_IN;
              }
            }
            if (strstr(param_trim, "_Out_")) {
              node->fields[node->fields_count].intent = CDD_FFI_INTENT_OUT;
            }
            {
              const char *writes = strstr(param_trim, "_Out_writes_(");
              if (writes) {
                char len_buf[64] = {0};
                const char *start = writes + 13;
                size_t wlen = strcspn(start, ")") & 63u;
#if defined(_MSC_VER)
                strncpy_s(len_buf, sizeof(len_buf), start, wlen);
#else
                strncpy(len_buf, start, wlen);
#endif
                node->fields[node->fields_count].intent = CDD_FFI_INTENT_OUT;
                node->fields[node->fields_count].array_length_ref =
                    CDD_STRDUP(len_buf);
              }
            }
            if (strstr(param_trim, "_Inout_"))
              node->fields[node->fields_count].intent = CDD_FFI_INTENT_INOUT;
            if (strstr(param_trim, "_In_"))
              node->fields[node->fields_count].intent = CDD_FFI_INTENT_IN;

            node->fields_count++;
          }
        }

        if (saved_ch == '\0')
          break;
        seg_start = seg_end + 1;
      }
    }
  }
cleanup_sigs:
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, func_sig_list_free(&sigs));
  }
  rc = func_sig_list_free(&sigs);

  rc = extract_func_ptr_typedefs_and_packed(ir, content);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Extract Macros as Constants */
  {
    struct PreprocessorContext pp_ctx;
    cdd_c_error_t pp_rc;
    rc = pp_context_init(&pp_ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    pp_rc = pp_scan_defines(&pp_ctx, filename);
    if (pp_rc == CDD_C_ERROR_MEMORY) {
      return cdd_c_keep_err(pp_rc, pp_context_free(&pp_ctx));
    }
    {
      size_t j;
      for (j = 0; j < pp_ctx.macro_count; j++) {
        if (!pp_ctx.macros[j].is_function_like && pp_ctx.macros[j].value) {
          cdd_ffi_ir_node_t *node = NULL;
          size_t dup_m;
          int m_exists = 0;
          for (dup_m = 0; dup_m < ir->nodes_count; dup_m++) {
            if (ir->nodes[dup_m].kind == CDD_FFI_NODE_MACRO &&
                ir->nodes[dup_m].name &&
                strcmp(ir->nodes[dup_m].name, pp_ctx.macros[j].name) == 0) {
              m_exists = 1;
              break;
            }
          }
          if (m_exists) {
            continue;
          }
          rc =
              ir_add_node(ir, CDD_FFI_NODE_MACRO, pp_ctx.macros[j].name, &node);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, pp_context_free(&pp_ctx));
          }
          {
            cdd_macro_eval_result_t eval_res;
            cdd_c_error_t eval_rc;
            memset(&eval_res, 0, sizeof(eval_res));
            node->variants_count = 1;
            node->variants = (cdd_ffi_enum_variant_t *)CDD_CALLOC(
                1, sizeof(cdd_ffi_enum_variant_t));
            if (!node->variants) {
              node->variants_count = 0;
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                    pp_context_free(&pp_ctx));
            }
            node->variants[0].name = CDD_STRDUP(pp_ctx.macros[j].name);
            node->variants[0].value = CDD_STRDUP(pp_ctx.macros[j].value);
            eval_rc =
                cdd_macro_evaluate(&pp_ctx, pp_ctx.macros[j].value, &eval_res);
            if (eval_rc == CDD_C_ERROR_MEMORY) {
              cdd_c_error_t f1 = cdd_macro_eval_result_free(&eval_res);
              cdd_c_error_t f2 = pp_context_free(&pp_ctx);
              return cdd_c_keep_err(eval_rc, cdd_c_keep_err(f1, f2));
            }
            if (eval_rc == CDD_C_SUCCESS) {
              node->inferred_type = (cdd_ffi_macro_type_t)eval_res.type;
              if (eval_res.type == MACRO_EVAL_TYPE_INT) {
                char buf[64];
                rc = int64_to_str(eval_res.int_val, buf, sizeof(buf));
                if (rc != CDD_C_SUCCESS) {
                  cdd_c_error_t f1 = cdd_macro_eval_result_free(&eval_res);
                  cdd_c_error_t f2 = pp_context_free(&pp_ctx);
                  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
                }
                node->evaluated_value = CDD_STRDUP(buf);
              } else if (eval_res.type == MACRO_EVAL_TYPE_FLOAT) {
                char buf[64];
#if defined(_MSC_VER)
                sprintf_s(buf, sizeof(buf), "%f", eval_res.float_val);
#else
                CDD_SNPRINTF(buf, sizeof(buf), "%f", eval_res.float_val);
#endif
                rc = cdd_ffi_do_strdup(buf, &node->evaluated_value);
                if (rc != CDD_C_SUCCESS) {
                  cdd_c_error_t f1 = cdd_macro_eval_result_free(&eval_res);
                  cdd_c_error_t f2 = pp_context_free(&pp_ctx);
                  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
                }
              } else {
                rc =
                    cdd_ffi_do_strdup(eval_res.str_val, &node->evaluated_value);
                if (rc != CDD_C_SUCCESS) {
                  cdd_c_error_t f1 = cdd_macro_eval_result_free(&eval_res);
                  cdd_c_error_t f2 = pp_context_free(&pp_ctx);
                  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
                }
              }
            } else {
              node->inferred_type = CDD_FFI_MACRO_TYPE_UNKNOWN;
              node->evaluated_value = NULL;
            }
            rc = cdd_macro_eval_result_free(&eval_res);
          }
        }
      }
    }
    rc = ffi_enrich_c_header_exports(ir, content, &pp_ctx);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, pp_context_free(&pp_ctx));
    }
    rc = pp_context_free(&pp_ctx);
  }

  /* Inject casting helpers for multiple inheritance */
  {
    size_t orig_count = ir->nodes_count;
    size_t k;
    for (k = 0; k < orig_count; k++) {
      if (ir->nodes[k].kind == CDD_FFI_NODE_STRUCT &&
          ir->nodes[k].base_classes_count > 0) {
        size_t b;
        for (b = 0; b < ir->nodes[k].base_classes_count; b++) {
          cdd_ffi_ir_node_t *upcast_node = NULL;
          cdd_ffi_ir_node_t *downcast_node = NULL;
          char up_name[256];
          char down_name[256];

#if defined(_MSC_VER)
          sprintf_s(up_name, sizeof(up_name), "%s_upcast_to_%s",
                    ir->nodes[k].name, ir->nodes[k].base_classes[b].name);
          sprintf_s(down_name, sizeof(down_name), "%s_downcast_to_%s",
                    ir->nodes[k].base_classes[b].name, ir->nodes[k].name);
#else
          CDD_SNPRINTF(up_name, sizeof(up_name), "%s_upcast_to_%s",
                       ir->nodes[k].name, ir->nodes[k].base_classes[b].name);
          CDD_SNPRINTF(down_name, sizeof(down_name), "%s_downcast_to_%s",
                       ir->nodes[k].base_classes[b].name, ir->nodes[k].name);
#endif

          rc = ir_add_node(ir, CDD_FFI_NODE_FUNCTION, up_name, &upcast_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          upcast_node->return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
          upcast_node->return_or_base_type.ref_name =
              CDD_STRDUP(ir->nodes[k].base_classes[b].name);
          if (!upcast_node->return_or_base_type.ref_name)
            return CDD_C_ERROR_MEMORY;
          upcast_node->fields =
              (cdd_ffi_field_t *)CDD_CALLOC(1, sizeof(cdd_ffi_field_t));
          if (!upcast_node->fields)
            return CDD_C_ERROR_MEMORY;
          upcast_node->fields_count = 1;
          upcast_node->fields[0].name = CDD_STRDUP("ptr");
          upcast_node->fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
          upcast_node->fields[0].type.ref_name = CDD_STRDUP(ir->nodes[k].name);
          if (!upcast_node->fields[0].name ||
              !upcast_node->fields[0].type.ref_name)
            return CDD_C_ERROR_MEMORY;

          rc =
              ir_add_node(ir, CDD_FFI_NODE_FUNCTION, down_name, &downcast_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          downcast_node->return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
          downcast_node->return_or_base_type.ref_name =
              CDD_STRDUP(ir->nodes[k].name);
          if (!downcast_node->return_or_base_type.ref_name)
            return CDD_C_ERROR_MEMORY;
          downcast_node->fields =
              (cdd_ffi_field_t *)CDD_CALLOC(1, sizeof(cdd_ffi_field_t));
          if (!downcast_node->fields)
            return CDD_C_ERROR_MEMORY;
          downcast_node->fields_count = 1;
          downcast_node->fields[0].name = CDD_STRDUP("ptr");
          downcast_node->fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
          downcast_node->fields[0].type.ref_name =
              CDD_STRDUP(ir->nodes[k].base_classes[b].name);
          if (!downcast_node->fields[0].name ||
              !downcast_node->fields[0].type.ref_name)
            return CDD_C_ERROR_MEMORY;
        }
      }

      /* Trampoline generation for virtual methods */
      if (ir->nodes[k].kind == CDD_FFI_NODE_STRUCT &&
          ir->nodes[k].virtual_methods_count > 0) {
        cdd_ffi_ir_node_t *trampoline_node = NULL;
        char tramp_name[256];
        size_t vm_count = ir->nodes[k].virtual_methods_count;
        size_t m;

#if defined(_MSC_VER)
        sprintf_s(tramp_name, sizeof(tramp_name), "%s_Trampoline",
                  ir->nodes[k].name);
#else
        CDD_SNPRINTF(tramp_name, sizeof(tramp_name), "%s_Trampoline",
                     ir->nodes[k].name);
#endif

        rc = ir_add_node(ir, CDD_FFI_NODE_STRUCT, tramp_name, &trampoline_node);
        if (rc != CDD_C_SUCCESS)
          return rc;

        trampoline_node->fields_count = vm_count + 3;
        trampoline_node->fields = (cdd_ffi_field_t *)CDD_CALLOC(
            trampoline_node->fields_count, sizeof(cdd_ffi_field_t));
        if (!trampoline_node->fields) {
          trampoline_node->fields_count = 0;
          return CDD_C_ERROR_MEMORY;
        }

        trampoline_node->fields[0].name = CDD_STRDUP("target_lang_ctx");
        trampoline_node->fields[0].type.kind = CDD_FFI_KIND_OPAQUE_PTR;

        trampoline_node->fields[1].name = CDD_STRDUP("cb_AddRef");
        rc = populate_trampoline_cb_sig(&trampoline_node->fields[1], NULL);
        if (rc != CDD_C_SUCCESS)
          return rc;

        trampoline_node->fields[2].name = CDD_STRDUP("cb_Release");
        rc = populate_trampoline_cb_sig(&trampoline_node->fields[2], NULL);
        if (rc != CDD_C_SUCCESS)
          return rc;

        for (m = 0; m < vm_count; m++) {
          char cb_name[256];
#if defined(_MSC_VER)
          sprintf_s(cb_name, sizeof(cb_name), "cb_%s",
                    ir->nodes[k].virtual_methods[m].name);
#else
          CDD_SNPRINTF(cb_name, sizeof(cb_name), "cb_%s",
                       ir->nodes[k].virtual_methods[m].name);
#endif
          trampoline_node->fields[m + 3].name = CDD_STRDUP(cb_name);
          rc = populate_trampoline_cb_sig(&trampoline_node->fields[m + 3],
                                          &ir->nodes[k].virtual_methods[m]);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }

  return rc;
}

/**
 * @brief Produces a byte-offset-preserving copy of `src` with C/C++ comments
 * and `#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION` sections blanked to spaces.
 *
 * @param[in] src Raw C/C++ header source text.
 * @param[out] out_clean Newly allocated cleaned buffer (`strlen ==
 * strlen(src)`).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t ffi_make_clean_code_view(const char *src,
                                                         char **out_clean) {
  size_t len = strlen(src);
  char *buf;
  size_t i = 0;
  int in_str = 0;
  int in_chr = 0;

  buf = (char *)CDD_MALLOC(len + 1);
  if (!buf) {
    *out_clean = NULL;
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(buf, src, len + 1);

  while (i < len) {
    if (!in_str && !in_chr && buf[i] == '/' && buf[i + 1] == '*') {
      buf[i++] = ' ';
      buf[i++] = ' ';
      while (i < len && !(buf[i] == '*' && buf[i + 1] == '/')) {
        if (buf[i] != '\n')
          buf[i] = ' ';
        i++;
      }
      if (i < len) {
        buf[i++] = ' ';
        buf[i++] = ' ';
      }
      continue;
    }
    if (!in_str && !in_chr && buf[i] == '/' && buf[i + 1] == '/') {
      while (i < len && buf[i] != '\n') {
        buf[i++] = ' ';
      }
      continue;
    }
    if (!in_chr && buf[i] == '"' && (i == 0 || buf[i - 1] != '\\')) {
      in_str = !in_str;
    } else if (!in_str && buf[i] == '\'' && (i == 0 || buf[i - 1] != '\\')) {
      in_chr = !in_chr;
    }
    i++;
  }

  /* Blank single-header amalgamation #ifdef C_ABSTRACT_HTTP_IMPLEMENTATION */
  {
    char *impl = strstr(buf, "#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION");
    if (impl) {
      char *end_impl = strstr(impl, "#endif");
      size_t k;
      size_t span = end_impl ? (size_t)(end_impl - impl) : strlen(impl);
      for (k = 0; k < span; k++) {
        if (impl[k] != '\n')
          impl[k] = ' ';
      }
    }
  }

  *out_clean = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `name` is a standard C / `<stdint.h>` / `<stddef.h>` builtin
 * typedef that should not be re-emitted as a user typedef node.
 *
 * @param[in] name Candidate typedef alias name.
 * @param[out] out_is_builtin Receives 1 if builtin, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t is_builtin_c_typedef_name(const char *name,
                                                          int *out_is_builtin) {
  static const char *const k_builtins[] = {
      "int8_t",    "uint8_t",  "int16_t", "uint16_t", "int32_t",   "uint32_t",
      "int64_t",   "uint64_t", "size_t",  "ssize_t",  "ptrdiff_t", "intptr_t",
      "uintptr_t", "bool",     "_Bool",   "wchar_t",  "va_list",   "FILE"};
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_builtin = 0;
  for (i = 0; i < sizeof(k_builtins) / sizeof(k_builtins[0]); i++) {
    if (strcmp(name, k_builtins[i]) == 0) {
      *out_is_builtin = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Seeds standard POSIX/ISO `<errno.h>` integer constants into `pp_ctx`
 * when not already defined in the header, enabling deterministic enum constant
 * evaluation (e.g. `EACCES`, `EINVAL`, `ENOMEM`).
 *
 * @param[in,out] pp_ctx Preprocessor context to seed.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t
ffi_seed_errno_fallbacks(struct PreprocessorContext *pp_ctx) {
  static const char *const k_err_names[] = {
      "EPERM",   "ENOENT",       "EIO",          "ENOMEM",    "EACCES",
      "EEXIST",  "EINVAL",       "ENOSYS",       "ELOOP",     "EMSGSIZE",
      "ENOTSUP", "ECONNREFUSED", "EHOSTUNREACH", "ECANCELED", "ETIMEDOUT"};
  static const char *const k_err_vals[] = {"1",  "2",   "5",   "12",  "13",
                                           "17", "22",  "38",  "40",  "90",
                                           "95", "111", "113", "125", "110"};
  size_t i;
  size_t m;

  for (i = 0; i < sizeof(k_err_names) / sizeof(k_err_names[0]); i++) {
    int exists = 0;
    for (m = 0; m < pp_ctx->macro_count; m++) {
      if (strcmp(pp_ctx->macros[m].name, k_err_names[i]) == 0) {
        exists = 1;
        break;
      }
    }
    if (!exists) {
      cdd_c_error_t rc = pp_add_macro(pp_ctx, k_err_names[i], k_err_vals[i]);
      if (rc == CDD_C_ERROR_MEMORY)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees the `fields` array on an `ir` struct/function node.
 *
 * @param[in,out] node Target IR node whose fields will be freed and cleared.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ffi_node_fields_free(cdd_ffi_ir_node_t *node) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (node->fields) {
    for (i = 0; i < node->fields_count; i++) {
      C_CDD_FREE(node->fields[i].name);
      C_CDD_FREE(node->fields[i].doc);
      C_CDD_FREE(node->fields[i].array_length_ref);
      C_CDD_FREE(node->fields[i].type.ref_name);
      C_CDD_FREE(node->fields[i].type.raw_spelling);
      if (node->fields[i].type.fn_return_type) {
        rc = CDD_C_FIRST_ERR(rc,
                             parsed_func_ptr_type_free(&node->fields[i].type));
      }
    }
    C_CDD_FREE(node->fields);
    node->fields = NULL;
  }
  node->fields_count = 0;
  return rc;
}

/**
 * @brief Extracts a preceding Doxygen or C block comment immediately before
 * `decl_offset` in `raw_content`.
 *
 * @param[in] raw_content Original unstripped C header text.
 * @param[in] decl_offset Byte offset of declaration start in `raw_content`.
 * @param[out] out_doc Receives newly allocated docstring or NULL if none.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t ffi_extract_preceding_doc(
    const char *raw_content, size_t decl_offset, char **out_doc) {
  size_t pos = decl_offset;
  *out_doc = NULL;

  while (pos > 0 &&
         memchr(" \t\r\n", (unsigned char)raw_content[pos - 1], 4) != NULL) {
    pos--;
  }
  if (pos >= 4 && raw_content[pos - 2] == '*' && raw_content[pos - 1] == '/') {
    size_t c_end = pos;
    size_t c_start = pos - 2;
    while (c_start > 0 &&
           (raw_content[c_start - 1] != '/' || raw_content[c_start] != '*')) {
      c_start--;
    }
    if (c_start > 0) {
      size_t clen;
      char *doc;
      c_start--;
      clen = c_end - c_start;
      doc = (char *)CDD_CALLOC(clen + 1, 1);
      if (!doc)
        return CDD_C_ERROR_MEMORY;
      memcpy(doc, raw_content + c_start, clen);
      *out_doc = doc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Infers parameter `[in]` / `[out]` / `[in,out]` intent from `doc` and
 * SAL annotations in `param_slice`.
 *
 * @param[in] doc Optional function Doxygen comment string.
 * @param[in] param_slice Raw parameter declaration text.
 * @param[in,out] fld Parameter field to annotate.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ffi_apply_param_intent(const char *doc,
                                                       const char *param_slice,
                                                       cdd_ffi_field_t *fld) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (doc && fld->name) {
    char s_out[128];
    char s_in[128];
    char s_inout[128];
#if defined(_MSC_VER)
    sprintf_s(s_out, sizeof(s_out), "@param[out] %.100s", fld->name);
    sprintf_s(s_in, sizeof(s_in), "@param[in] %.100s", fld->name);
    sprintf_s(s_inout, sizeof(s_inout), "@param[in,out] %.100s", fld->name);
#else
    CDD_SNPRINTF(s_out, sizeof(s_out), "@param[out] %.100s", fld->name);
    CDD_SNPRINTF(s_in, sizeof(s_in), "@param[in] %.100s", fld->name);
    CDD_SNPRINTF(s_inout, sizeof(s_inout), "@param[in,out] %.100s", fld->name);
#endif
    if (strstr(doc, s_inout)) {
      fld->intent = CDD_FFI_INTENT_INOUT;
    } else if (strstr(doc, s_out)) {
      fld->intent = CDD_FFI_INTENT_OUT;
    } else if (strstr(doc, s_in)) {
      fld->intent = CDD_FFI_INTENT_IN;
    }
  }
  if (strstr(param_slice, "_Out_"))
    fld->intent = CDD_FFI_INTENT_OUT;
  if (strstr(param_slice, "_Inout_"))
    fld->intent = CDD_FFI_INTENT_INOUT;
  if (strstr(param_slice, "_In_"))
    fld->intent = CDD_FFI_INTENT_IN;
  return CDD_C_SUCCESS;
}

/**
 * @brief Reconciles `CDD_FFI_KIND_STRUCT_REF` references across `ir` whose
 * target node in `ir` is actually a `CDD_FFI_NODE_TYPEDEF` or
 * `CDD_FFI_NODE_ENUM`.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ffi_reconcile_type_refs(cdd_ffi_ir_t *ir) {
  size_t i;
  size_t j;
  size_t m;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *n = &ir->nodes[i];
    if (n->return_or_base_type.kind == CDD_FFI_KIND_STRUCT_REF &&
        n->return_or_base_type.ref_name) {
      for (m = 0; m < ir->nodes_count; m++) {
        if (ir->nodes[m].name &&
            strcmp(ir->nodes[m].name, n->return_or_base_type.ref_name) == 0) {
          if (ir->nodes[m].kind == CDD_FFI_NODE_TYPEDEF) {
            n->return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
            break;
          }
          if (ir->nodes[m].kind == CDD_FFI_NODE_ENUM) {
            n->return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
            break;
          }
        }
      }
    }
    for (j = 0; j < n->fields_count; j++) {
      cdd_ffi_type_t *ft = &n->fields[j].type;
      if (ft->kind == CDD_FFI_KIND_STRUCT_REF && ft->ref_name) {
        for (m = 0; m < ir->nodes_count; m++) {
          if (ir->nodes[m].name &&
              strcmp(ir->nodes[m].name, ft->ref_name) == 0) {
            if (ir->nodes[m].kind == CDD_FFI_NODE_TYPEDEF) {
              ft->kind = CDD_FFI_KIND_TYPEDEF_REF;
              break;
            }
            if (ir->nodes[m].kind == CDD_FFI_NODE_ENUM) {
              ft->kind = CDD_FFI_KIND_ENUM_REF;
              break;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Enriches `ir` with exact C enum constant values, exact C ABI struct
 * fields (preserving pointer depth, `long`, `size_t`, arrays, bitfields, and
 * uncollapsed length fields), opaque forward declarations, scalar typedefs, and
 * `;`-terminated header function prototypes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] raw_content Original C/C++ header source text.
 * @param[in,out] pp_ctx Preprocessor context seeded with file macros.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t
ffi_enrich_c_header_exports(cdd_ffi_ir_t *ir, const char *raw_content,
                            struct PreprocessorContext *pp_ctx) {
  char *clean = NULL;
  size_t len;
  size_t pos;
  int has_cah_api;
  cdd_c_error_t rc;

  rc = ffi_seed_errno_fallbacks(pp_ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = ffi_make_clean_code_view(raw_content, &clean);
  if (rc != CDD_C_SUCCESS)
    return rc;

  len = strlen(clean);
  has_cah_api = (strstr(clean, "C_ABSTRACT_HTTP_API") != NULL) ? 1 : 0;

  /* 1. Rebuild pure-C struct fields directly from `{ ... }` bodies in `clean`
   * so pointer depths, `long`/`size_t`, and count/len fields are exact. */
  {
    size_t k;
    for (k = 0; k < ir->nodes_count; k++) {
      cdd_ffi_ir_node_t *sn = &ir->nodes[k];
      char pat[160];
      const char *hit;

      if (sn->kind != CDD_FFI_NODE_STRUCT || !sn->name ||
          sn->fields_count == 0 || sn->base_classes_count > 0) {
        continue;
      }
#if defined(_MSC_VER)
      sprintf_s(pat, sizeof(pat), "struct %s", sn->name);
#else
      CDD_SNPRINTF(pat, sizeof(pat), "struct %s", sn->name);
#endif
      hit = strstr(clean, pat);
      while (hit) {
        const char *after = hit + strlen(pat);
        if (!isalnum((unsigned char)*after) && *after != '_') {
          const char *ws = after;
          while (memchr(" \t\r\n", (unsigned char)*ws, 4) != NULL)
            ws++;
          if (*ws == '{') {
            const char *rb = strchr(ws + 1, '}');
            if (rb && memchr(ws + 1, '{', (size_t)(rb - (ws + 1))) == NULL &&
                memchr(ws + 1, '<', (size_t)(rb - (ws + 1))) == NULL &&
                strstr(ws + 1, "std::") == NULL) {
              cdd_ffi_field_t *new_flds = NULL;
              size_t new_cnt = 0;
              const char *cur = ws + 1;

              while (cur < rb) {
                const char *semi =
                    (const char *)memchr(cur, ';', (size_t)(rb - cur));
                const char *s_beg;
                const char *s_end;
                if (!semi)
                  break;
                s_beg = cur;
                s_end = semi;
                while (s_beg < s_end &&
                       memchr(" \t\r\n#", (unsigned char)*s_beg, 5) != NULL) {
                  if (*s_beg == '#') {
                    while (s_beg < s_end && *s_beg != '\n')
                      s_beg++;
                  } else {
                    s_beg++;
                  }
                }
                while (s_end > s_beg &&
                       memchr(" \t\r\n", (unsigned char)s_end[-1], 4) != NULL)
                  s_end--;

                if (s_end > s_beg && (size_t)(s_end - s_beg) < 512) {
                  char m_buf[512];
                  size_t m_len = (size_t)(s_end - s_beg);
                  cdd_ffi_field_t tmp_f;
                  char *fp_nm = NULL;
                  cdd_ffi_type_t fp_t;
                  int parsed_ok = 0;

                  memcpy(m_buf, s_beg, m_len);
                  m_buf[m_len] = '\0';
                  memset(&tmp_f, 0, sizeof(tmp_f));

                  if (strstr(m_buf, "(*") != NULL) {
                    rc = parse_c_func_ptr_decl(m_buf, &fp_nm, &fp_t);
                    if (rc == CDD_C_ERROR_MEMORY) {
                      C_CDD_FREE(fp_nm);
                      goto cleanup_new_flds;
                    }
                    if (rc == CDD_C_SUCCESS && fp_nm) {
                      tmp_f.name = fp_nm;
                      tmp_f.type = fp_t;
                      parsed_ok = 1;
                    } else {
                      C_CDD_FREE(fp_nm);
                      if (rc == CDD_C_SUCCESS) {
                        rc = parsed_func_ptr_type_free(&fp_t);
                      } else {
                        rc = CDD_C_SUCCESS;
                      }
                    }
                  } else {
                    char *colon = strrchr(m_buf, ':');
                    int bf_w = 0;
                    if (colon) {
                      bf_w = atoi(colon + 1);
                      *colon = '\0';
                      m_len = strlen(m_buf);
                      while (m_len > 0 &&
                             memchr(" \t\r\n", (unsigned char)m_buf[m_len - 1],
                                    4) != NULL) {
                        m_buf[--m_len] = '\0';
                      }
                    }
                    rc = parse_c_decl_item(m_buf, m_len, 1, &tmp_f);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                      goto cleanup_new_flds;
                    }
                    tmp_f.bitfield_width = bf_w;
                    if (tmp_f.name) {
                      parsed_ok = 1;
                    } else {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                    }
                  }

                  if (parsed_ok) {
                    cdd_ffi_field_t *grown = (cdd_ffi_field_t *)CDD_REALLOC(
                        new_flds, (new_cnt + 1) * sizeof(cdd_ffi_field_t));
                    if (!grown) {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                      if (tmp_f.type.fn_return_type) {
                        rc = parsed_func_ptr_type_free(&tmp_f.type);
                      }
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_new_flds;
                    }
                    new_flds = grown;
                    rc = ffi_extract_preceding_doc(
                        raw_content, (size_t)(s_beg - clean), &tmp_f.doc);
                    if (rc != CDD_C_SUCCESS) {
                      new_flds[new_cnt++] = tmp_f;
                      goto cleanup_new_flds;
                    }
                    new_flds[new_cnt++] = tmp_f;
                  }
                }
                cur = semi + 1;
              }

              if (new_cnt > 0) {
                rc = ffi_node_fields_free(sn);
                sn->fields = new_flds;
                sn->fields_count = new_cnt;
              } else {
                C_CDD_FREE(new_flds);
              }
              break;

            cleanup_new_flds: {
              cdd_ffi_ir_node_t wrap_n;
              memset(&wrap_n, 0, sizeof(wrap_n));
              wrap_n.fields = new_flds;
              wrap_n.fields_count = new_cnt;
              C_CDD_FREE(clean);
              return cdd_c_keep_err(rc, ffi_node_fields_free(&wrap_n));
            }
            }
            break;
          }
        }
        hit = strstr(after, pat);
      }
    }
  }

  /* 2. Scan top-level declarations in `clean` for enums (with full constant
   * expression evaluation), opaque struct forward decls, scalar typedefs, and
   * `;`-terminated C function prototypes. */
  pos = 0;
  while (pos < len) {
    size_t stmt_start;
    /* Skip whitespace and preprocessor lines */
    while (pos < len) {
      while (pos < len &&
             memchr(" \t\r\n", (unsigned char)clean[pos], 4) != NULL)
        pos++;
      if (pos < len && clean[pos] == '#') {
        while (pos < len && clean[pos] != '\n') {
          if (clean[pos] == '\\' && pos + 1 < len && clean[pos + 1] == '\n') {
            pos += 2;
            continue;
          }
          pos++;
        }
        continue;
      }
      break;
    }
    if (pos >= len)
      break;

    if (strncmp(clean + pos, "extern \"C\"", 10) == 0) {
      pos += 10;
      while (pos < len &&
             memchr(" \t\r\n", (unsigned char)clean[pos], 4) != NULL)
        pos++;
      if (pos < len && clean[pos] == '{')
        pos++;
      continue;
    }
    if (clean[pos] == '}') {
      pos++;
      while (pos < len &&
             memchr(" \t\r\n;", (unsigned char)clean[pos], 5) != NULL)
        pos++;
      continue;
    }

    stmt_start = pos;
    {
      int b_depth = 0;
      int p_depth = 0;
      int pp_inner_if = 0;
      size_t body_lbrace = 0;
      size_t body_rbrace = 0;

      while (pos < len) {
        if (b_depth <= 1 && p_depth == 0 && clean[pos] == '#' &&
            clean[pos - 1] == '\n') {
          if (strncmp(clean + pos, "#if", 3) == 0) {
            pp_inner_if++;
          } else if (strncmp(clean + pos, "#endif", 6) == 0) {
            if (pp_inner_if > 0)
              pp_inner_if--;
          } else if (b_depth == 1 && pp_inner_if == 0 &&
                     (strncmp(clean + pos, "#else", 5) == 0 ||
                      strncmp(clean + pos, "#elif", 5) == 0)) {
            b_depth = 0;
            body_lbrace = 0;
          }
          while (pos < len && clean[pos] != '\n') {
            if (clean[pos] == '\\' && pos + 1 < len && clean[pos + 1] == '\n') {
              pos += 2;
              continue;
            }
            pos++;
          }
          continue;
        }
        if (clean[pos] == '(') {
          p_depth++;
        } else if (clean[pos] == ')' && p_depth > 0) {
          p_depth--;
        } else if (clean[pos] == '{') {
          if (b_depth == 0 && body_lbrace == 0)
            body_lbrace = pos;
          b_depth++;
        } else if (clean[pos] == '}') {
          if (b_depth > 0) {
            b_depth--;
            if (b_depth == 0) {
              body_rbrace = pos;
              /* If function body `{ ... }` without trailing `;`, stop here */
              if (p_depth == 0) {
                size_t peek = pos + 1;
                while (peek < len &&
                       memchr(" \t\r\n", (unsigned char)clean[peek], 4) != NULL)
                  peek++;
                if (peek >= len || clean[peek] != ';') {
                  /* Check if typedef tail identifier follows `}` */
                  if (strstr(clean + stmt_start, "typedef") == NULL) {
                    pos++;
                    break;
                  }
                }
              }
            }
          } else {
            break;
          }
        } else if (clean[pos] == ';' && b_depth == 0 && p_depth == 0) {
          pos++;
          break;
        }
        pos++;
      }

      /* Inspect statement [stmt_start .. pos) */
      if (body_lbrace > stmt_start && body_rbrace > body_lbrace) {
        /* Check if this is an `enum` or `typedef enum` block */
        size_t hdr_len = body_lbrace - stmt_start;
        char hdr_buf[2048];
        if (hdr_len < sizeof(hdr_buf)) {
          const char *enum_kw = NULL;
          const char *scan_kw = hdr_buf;
          memcpy(hdr_buf, clean + stmt_start, hdr_len);
          hdr_buf[hdr_len] = '\0';
          while ((scan_kw = strstr(scan_kw, "enum")) != NULL) {
            if ((scan_kw == hdr_buf ||
                 memchr(" \t\r\n", (unsigned char)scan_kw[-1], 4) != NULL) &&
                (scan_kw[4] == '\0' ||
                 memchr(" \t\r\n", (unsigned char)scan_kw[4], 4) != NULL)) {
              enum_kw = scan_kw;
            }
            scan_kw += 4;
          }
          if (enum_kw) {
            int is_td = (strstr(hdr_buf, "typedef ") != NULL ||
                         strncmp(hdr_buf, "typedef\t", 8) == 0)
                            ? 1
                            : 0;
            char enum_tag[128];
            char enum_alias[128];
            const char *ts = enum_kw + 4;
            size_t te;

            enum_tag[0] = '\0';
            enum_alias[0] = '\0';
            while (memchr(" \t\r\n", (unsigned char)*ts, 4) != NULL)
              ts++;
            te = strlen(ts);
            while (te > 0 &&
                   memchr(" \t\r\n:", (unsigned char)ts[te - 1], 5) != NULL)
              te--;
            {
              size_t id_s = te;
              while (id_s > 0 && (isalnum((unsigned char)ts[id_s - 1]) ||
                                  ts[id_s - 1] == '_'))
                id_s--;
              if (id_s < te && (te - id_s) < sizeof(enum_tag)) {
                memcpy(enum_tag, ts + id_s, te - id_s);
                enum_tag[te - id_s] = '\0';
              }
            }

            if (is_td && pos > body_rbrace + 1) {
              const char *as = clean + body_rbrace + 1;
              const char *ae = clean + pos;
              while (as < ae &&
                     memchr(" \t\r\n", (unsigned char)*as, 4) != NULL)
                as++;
              {
                const char *id_e = as;
                while (id_e < ae &&
                       (isalnum((unsigned char)*id_e) || *id_e == '_'))
                  id_e++;
                if (id_e > as && (size_t)(id_e - as) < sizeof(enum_alias)) {
                  memcpy(enum_alias, as, (size_t)(id_e - as));
                  enum_alias[id_e - as] = '\0';
                }
              }
            }

            /* Parse enum body variants and evaluate exact integer values */
            {
              const char *b_cur = clean + body_lbrace + 1;
              const char *b_end = clean + body_rbrace;
              cdd_ffi_enum_variant_t *ev_arr = NULL;
              size_t ev_cnt = 0;
              int64_t next_val = 0;

              while (b_cur < b_end) {
                const char *comma;
                int p_d = 0;
                const char *scan = b_cur;
                const char *v_beg;
                const char *v_end;

                while (scan < b_end) {
                  if (*scan == '(')
                    p_d++;
                  else if (*scan == ')' && p_d > 0)
                    p_d--;
                  else if (*scan == ',' && p_d == 0)
                    break;
                  scan++;
                }
                comma = scan;
                v_beg = b_cur;
                v_end = comma;

                /* Skip preprocessor lines and duplicate `#elif`/`#else` `{` */
                for (;;) {
                  while (v_beg < v_end &&
                         memchr(" \t\r\n", (unsigned char)*v_beg, 4) != NULL)
                    v_beg++;
                  if (v_beg < v_end && *v_beg == '#') {
                    while (v_beg < v_end && *v_beg != '\n')
                      v_beg++;
                    continue;
                  }
                  break;
                }
                {
                  const char *inner_b =
                      (const char *)memchr(v_beg, '{', (size_t)(v_end - v_beg));
                  while (inner_b) {
                    v_beg = inner_b + 1;
                    inner_b = (const char *)memchr(v_beg, '{',
                                                   (size_t)(v_end - v_beg));
                  }
                }
                for (;;) {
                  while (v_beg < v_end &&
                         memchr(" \t\r\n", (unsigned char)*v_beg, 4) != NULL)
                    v_beg++;
                  if (v_beg < v_end && *v_beg == '#') {
                    while (v_beg < v_end && *v_beg != '\n')
                      v_beg++;
                    continue;
                  }
                  break;
                }
                /* Strip trailing `#if ...` lines before `}` */
                {
                  const char *hash_p =
                      (const char *)memchr(v_beg, '#', (size_t)(v_end - v_beg));
                  if (hash_p)
                    v_end = hash_p;
                }
                while (v_end > v_beg &&
                       memchr(" \t\r\n", (unsigned char)v_end[-1], 4) != NULL)
                  v_end--;

                if (v_end > v_beg &&
                    (isalpha((unsigned char)*v_beg) || *v_beg == '_')) {
                  const char *eq_p =
                      (const char *)memchr(v_beg, '=', (size_t)(v_end - v_beg));
                  const char *nm_end = eq_p ? eq_p : v_end;
                  char v_name[128];
                  char v_val_str[64];
                  char raw_ex_buf[256];
                  int64_t cur_val = next_val;

                  raw_ex_buf[0] = '\0';
                  while (memchr(" \t\r\n", (unsigned char)nm_end[-1], 4) !=
                         NULL)
                    nm_end--;

                  if ((size_t)(nm_end - v_beg) < sizeof(v_name)) {
                    memcpy(v_name, v_beg, (size_t)(nm_end - v_beg));
                    v_name[nm_end - v_beg] = '\0';

                    if (eq_p) {
                      const char *ex_s = eq_p + 1;
                      const char *ex_e = v_end;
                      while (ex_s < ex_e &&
                             memchr(" \t\r\n", (unsigned char)*ex_s, 4) != NULL)
                        ex_s++;
                      if (ex_e > ex_s &&
                          (size_t)(ex_e - ex_s) < sizeof(raw_ex_buf)) {
                        cdd_macro_eval_result_t ev_res;
                        memcpy(raw_ex_buf, ex_s, (size_t)(ex_e - ex_s));
                        raw_ex_buf[ex_e - ex_s] = '\0';
                        memset(&ev_res, 0, sizeof(ev_res));
                        rc = cdd_macro_evaluate(pp_ctx, raw_ex_buf, &ev_res);
                        if (rc == CDD_C_ERROR_MEMORY)
                          goto cleanup_ev_arr;
                        if (rc == CDD_C_SUCCESS &&
                            ev_res.type == MACRO_EVAL_TYPE_INT) {
                          cur_val = ev_res.int_val;
                        }
                        rc = cdd_macro_eval_result_free(&ev_res);
                      }
                    }

                    rc = int64_to_str(cur_val, v_val_str, sizeof(v_val_str));
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup_ev_arr;
                    rc = pp_add_macro(pp_ctx, v_name, v_val_str);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup_ev_arr;
                    next_val = cur_val + 1;

                    {
                      cdd_ffi_enum_variant_t *grown_ev =
                          (cdd_ffi_enum_variant_t *)CDD_REALLOC(
                              ev_arr,
                              (ev_cnt + 1) * sizeof(cdd_ffi_enum_variant_t));
                      if (!grown_ev) {
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_ev_arr;
                      }
                      ev_arr = grown_ev;
                      memset(&ev_arr[ev_cnt], 0, sizeof(ev_arr[ev_cnt]));
                      ev_arr[ev_cnt].name = CDD_STRDUP(v_name);
                      ev_arr[ev_cnt].value = CDD_STRDUP(v_val_str);
                      if (raw_ex_buf[0] != '\0') {
                        ev_arr[ev_cnt].raw_spelling = CDD_STRDUP(raw_ex_buf);
                        if (!ev_arr[ev_cnt].raw_spelling) {
                          ev_cnt++;
                          rc = CDD_C_ERROR_MEMORY;
                          goto cleanup_ev_arr;
                        }
                      }
                      if (!ev_arr[ev_cnt].name || !ev_arr[ev_cnt].value) {
                        ev_cnt++;
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_ev_arr;
                      }
                      ev_cnt++;
                    }
                  }
                }
                b_cur = (comma < b_end) ? (comma + 1) : b_end;
                continue;

              cleanup_ev_arr: {
                size_t ei;
                for (ei = 0; ei < ev_cnt; ei++) {
                  C_CDD_FREE(ev_arr[ei].name);
                  C_CDD_FREE(ev_arr[ei].value);
                  C_CDD_FREE(ev_arr[ei].raw_spelling);
                }
                C_CDD_FREE(ev_arr);
                goto cleanup_enrich;
              }
              }

              {
                const char *primary_enum_name =
                    enum_tag[0] != '\0' ? enum_tag : enum_alias;
                if (primary_enum_name[0] != '\0' && ev_cnt > 0) {
                  cdd_ffi_ir_node_t *en_node = NULL;
                  size_t ni;
                  for (ni = 0; ni < ir->nodes_count; ni++) {
                    if (ir->nodes[ni].kind == CDD_FFI_NODE_ENUM &&
                        ir->nodes[ni].name &&
                        (strcmp(ir->nodes[ni].name, primary_enum_name) == 0 ||
                         (enum_alias[0] != '\0' &&
                          strcmp(ir->nodes[ni].name, enum_alias) == 0))) {
                      en_node = &ir->nodes[ni];
                      break;
                    }
                  }
                  if (!en_node) {
                    rc = ir_add_node(ir, CDD_FFI_NODE_ENUM, primary_enum_name,
                                     &en_node);
                    if (rc != CDD_C_SUCCESS) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      goto cleanup_enrich;
                    }
                  } else if (strcmp(en_node->name, primary_enum_name) != 0) {
                    char *new_nm = CDD_STRDUP(primary_enum_name);
                    if (!new_nm) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_enrich;
                    }
                    C_CDD_FREE(en_node->name);
                    en_node->name = new_nm;
                  }

                  if (enum_tag[0] == '\0' && !en_node->raw_body) {
                    en_node->raw_body = CDD_STRDUP("typedef_anon");
                    if (!en_node->raw_body) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_enrich;
                    }
                  }

                  if (en_node->variants) {
                    size_t ei;
                    for (ei = 0; ei < en_node->variants_count; ei++) {
                      C_CDD_FREE(en_node->variants[ei].name);
                      C_CDD_FREE(en_node->variants[ei].value);
                      C_CDD_FREE(en_node->variants[ei].doc);
                      C_CDD_FREE(en_node->variants[ei].raw_spelling);
                    }
                    C_CDD_FREE(en_node->variants);
                  }
                  en_node->variants = ev_arr;
                  en_node->variants_count = ev_cnt;

                  if (enum_tag[0] != '\0' && enum_alias[0] != '\0' &&
                      strcmp(enum_tag, enum_alias) != 0) {
                    int td_exists = 0;
                    for (ni = 0; ni < ir->nodes_count; ni++) {
                      if (ir->nodes[ni].name &&
                          strcmp(ir->nodes[ni].name, enum_alias) == 0) {
                        td_exists = 1;
                        break;
                      }
                    }
                    if (!td_exists) {
                      cdd_ffi_ir_node_t *td_n = NULL;
                      rc = ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, enum_alias,
                                       &td_n);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      td_n->return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
                      td_n->return_or_base_type.ref_name = CDD_STRDUP(enum_tag);
                      if (!td_n->return_or_base_type.ref_name) {
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_enrich;
                      }
                    }
                  }
                } else {
                  size_t ei;
                  for (ei = 0; ei < ev_cnt; ei++) {
                    C_CDD_FREE(ev_arr[ei].name);
                    C_CDD_FREE(ev_arr[ei].value);
                    C_CDD_FREE(ev_arr[ei].raw_spelling);
                  }
                  C_CDD_FREE(ev_arr);
                }
              }
            }
          }
        }
      } else if (clean[pos - 1] == ';') {
        /* Braceless top-level `;`-terminated declaration */
        const char *s_beg = clean + stmt_start;
        const char *s_end = clean + pos - 1;
        while (s_end > s_beg &&
               memchr(" \t\r\n", (unsigned char)s_end[-1], 4) != NULL)
          s_end--;

        if (s_end > s_beg && (size_t)(s_end - s_beg) < 1024) {
          char decl[1024];
          size_t dlen = (size_t)(s_end - s_beg);
          memcpy(decl, s_beg, dlen);
          decl[dlen] = '\0';

          if (strncmp(decl, "struct ", 7) == 0 && strchr(decl, '(') == NULL &&
              strchr(decl, '*') == NULL) {
            /* Opaque forward declaration `struct Foo;` */
            const char *nm = decl + 7;
            size_t nlen = 0;
            while (memchr(" \t", (unsigned char)*nm, 2) != NULL)
              nm++;
            while (isalnum((unsigned char)nm[nlen]) || nm[nlen] == '_')
              nlen++;
            if (nlen > 0 && nm[nlen] == '\0') {
              size_t ni;
              int exists = 0;
              for (ni = 0; ni < ir->nodes_count; ni++) {
                if (ir->nodes[ni].name && strcmp(ir->nodes[ni].name, nm) == 0) {
                  exists = 1;
                  break;
                }
              }
              if (!exists) {
                cdd_ffi_ir_node_t *op_n = NULL;
                rc = ir_add_node(ir, CDD_FFI_NODE_STRUCT, nm, &op_n);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_enrich;
                rc = ffi_extract_preceding_doc(
                    raw_content, (size_t)(s_beg - clean), &op_n->doc);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_enrich;
              }
            }
          } else if (strncmp(decl, "typedef ", 8) == 0 &&
                     strchr(decl, '(') == NULL) {
            /* Simple scalar/pointer/struct alias `typedef Base Alias;` */
            cdd_ffi_field_t td_fld;
            rc = parse_c_param_item(decl + 8, dlen - 8, &td_fld);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(td_fld.name);
              C_CDD_FREE(td_fld.type.ref_name);
              goto cleanup_enrich;
            }
            if (td_fld.name) {
              int is_bi = 0;
              rc = is_builtin_c_typedef_name(td_fld.name, &is_bi);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(td_fld.name);
                C_CDD_FREE(td_fld.type.ref_name);
                goto cleanup_enrich;
              }
              if (!is_bi) {
                size_t ni;
                int exists = 0;
                for (ni = 0; ni < ir->nodes_count; ni++) {
                  if (ir->nodes[ni].name &&
                      strcmp(ir->nodes[ni].name, td_fld.name) == 0) {
                    exists = 1;
                    break;
                  }
                }
                if (!exists) {
                  cdd_ffi_ir_node_t *td_n = NULL;
                  rc =
                      ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, td_fld.name, &td_n);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(td_fld.name);
                    C_CDD_FREE(td_fld.type.ref_name);
                    goto cleanup_enrich;
                  }
                  td_n->return_or_base_type = td_fld.type;
                  td_fld.type.ref_name = NULL;
                  rc = ffi_extract_preceding_doc(
                      raw_content, (size_t)(s_beg - clean), &td_n->doc);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(td_fld.name);
                    goto cleanup_enrich;
                  }
                }
              }
            }
            C_CDD_FREE(td_fld.name);
            C_CDD_FREE(td_fld.type.ref_name);
          } else if (strncmp(decl, "typedef ", 8) == 0) {
            /* Function-pointer typedef `typedef Ret (*Alias)(Params...);` */
            char *fp_alias = NULL;
            cdd_ffi_type_t fp_type;
            rc = parse_c_func_ptr_decl(decl + 8, &fp_alias, &fp_type);
            if (rc == CDD_C_ERROR_MEMORY) {
              C_CDD_FREE(fp_alias);
              goto cleanup_enrich;
            }
            if (rc == CDD_C_SUCCESS && fp_alias) {
              size_t ni;
              int exists = 0;
              for (ni = 0; ni < ir->nodes_count; ni++) {
                if (ir->nodes[ni].name &&
                    strcmp(ir->nodes[ni].name, fp_alias) == 0) {
                  exists = 1;
                  break;
                }
              }
              if (!exists) {
                cdd_ffi_ir_node_t *td_n = NULL;
                rc = ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, fp_alias, &td_n);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(fp_alias);
                  C_CDD_FREE(clean);
                  return cdd_c_keep_err(rc,
                                        parsed_func_ptr_type_free(&fp_type));
                }
                td_n->return_or_base_type = fp_type;
                rc = ffi_extract_preceding_doc(
                    raw_content, (size_t)(s_beg - clean), &td_n->doc);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(fp_alias);
                  goto cleanup_enrich;
                }
              } else {
                rc = parsed_func_ptr_type_free(&fp_type);
              }
            } else if (rc == CDD_C_SUCCESS) {
              rc = parsed_func_ptr_type_free(&fp_type);
            } else {
              rc = CDD_C_SUCCESS;
            }
            C_CDD_FREE(fp_alias);
          } else if (strchr(decl, '(') != NULL && strchr(decl, ')') != NULL &&
                     strncmp(decl, "static ", 7) != 0 &&
                     (!has_cah_api ||
                      strstr(decl, "C_ABSTRACT_HTTP_API") != NULL)) {
            /* Top-level C function prototype `RetType fn_name(params...);` */
            const char *lp = strchr(decl, '(');
            const char *rp = strrchr(decl, ')');
            if (rp > lp && lp > decl && lp[1] != '*') {
              const char *id_e = lp;
              const char *id_s;
              while (memchr(" \t\r\n", (unsigned char)id_e[-1], 4) != NULL)
                id_e--;
              id_s = id_e;
              while (id_s > decl &&
                     (isalnum((unsigned char)id_s[-1]) || id_s[-1] == '_'))
                id_s--;

              if (id_e > id_s && id_s > decl) {
                char fn_name[128];
                size_t fn_len = (size_t)(id_e - id_s);
                if (fn_len < sizeof(fn_name)) {
                  size_t ni;
                  int exists = 0;
                  memcpy(fn_name, id_s, fn_len);
                  fn_name[fn_len] = '\0';
                  if (strcmp(fn_name, "__attribute__") != 0 &&
                      strcmp(fn_name, "_Check_return_") != 0) {
                    for (ni = 0; ni < ir->nodes_count; ni++) {
                      if (ir->nodes[ni].kind == CDD_FFI_NODE_FUNCTION &&
                          ir->nodes[ni].name &&
                          strcmp(ir->nodes[ni].name, fn_name) == 0) {
                        exists = 1;
                        break;
                      }
                    }
                    if (!exists) {
                      cdd_ffi_ir_node_t *fn_n = NULL;
                      const char *p_cur = lp + 1;
                      rc = ir_add_node(ir, CDD_FFI_NODE_FUNCTION, fn_name,
                                       &fn_n);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      rc = parse_c_simple_type_str(decl, (size_t)(id_s - decl),
                                                   &fn_n->return_or_base_type);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      rc = ffi_extract_preceding_doc(
                          raw_content, (size_t)(s_beg - clean), &fn_n->doc);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      if (fn_n->doc && (strstr(fn_n->doc, "@ffi_release_gil") ||
                                        strstr(fn_n->doc, "@blocking"))) {
                        fn_n->requires_gil_release = 1;
                      } else if (has_cah_api) {
                        static const char *const k_cah_blk[] = {
                            "_send",           "_await",
                            "_read_loop",      "http_loop_run",
                            "http_loop_tick",  "_intercept",
                            "_save_to_file",   "_cond_wait",
                            "_process_spawn",  "_process_wait",
                            "_ipc_read",       "_ipc_write",
                            "ws_async_connect"};
                        size_t bi;
                        for (bi = 0;
                             bi < sizeof(k_cah_blk) / sizeof(k_cah_blk[0]);
                             bi++) {
                          if (strstr(fn_name, k_cah_blk[bi]) != NULL) {
                            fn_n->requires_gil_release = 1;
                            break;
                          }
                        }
                      }

                      while (p_cur < rp) {
                        const char *p_end = p_cur;
                        int pd = 0;
                        const char *ts;
                        const char *te;
                        size_t tlen;

                        while (p_end < rp) {
                          if (*p_end == '(')
                            pd++;
                          else if (*p_end == ')' && pd > 0)
                            pd--;
                          else if (*p_end == ',' && pd == 0)
                            break;
                          p_end++;
                        }
                        ts = p_cur;
                        te = p_end;
                        while (ts < te &&
                               memchr(" \t\r\n", (unsigned char)*ts, 4) != NULL)
                          ts++;
                        while (te > ts &&
                               memchr(" \t\r\n", (unsigned char)te[-1], 4) !=
                                   NULL)
                          te--;
                        tlen = (size_t)(te - ts);

                        if (tlen == 3 && strncmp(ts, "...", 3) == 0) {
                          fn_n->is_variadic = 1;
                        } else if (tlen > 0 && !(tlen == 4 &&
                                                 strncmp(ts, "void", 4) == 0)) {
                          char p_slice[512];
                          cdd_ffi_field_t pf;
                          char *cb_nm = NULL;
                          cdd_ffi_type_t cb_t;
                          int got_p = 0;

                          if (tlen >= sizeof(p_slice))
                            tlen = sizeof(p_slice) - 1;
                          memcpy(p_slice, ts, tlen);
                          p_slice[tlen] = '\0';
                          memset(&pf, 0, sizeof(pf));

                          if (strstr(p_slice, "(*") != NULL) {
                            rc = parse_c_func_ptr_decl(p_slice, &cb_nm, &cb_t);
                            if (rc == CDD_C_ERROR_MEMORY) {
                              C_CDD_FREE(cb_nm);
                              goto cleanup_enrich;
                            }
                            if (rc == CDD_C_SUCCESS) {
                              pf.name = cb_nm ? cb_nm : CDD_STRDUP("cb");
                              if (!pf.name) {
                                C_CDD_FREE(clean);
                                return cdd_c_keep_err(
                                    CDD_C_ERROR_MEMORY,
                                    parsed_func_ptr_type_free(&cb_t));
                              }
                              pf.type = cb_t;
                              got_p = 1;
                            } else {
                              C_CDD_FREE(cb_nm);
                              rc = CDD_C_SUCCESS;
                            }
                          } else {
                            rc = parse_c_param_item(p_slice, tlen, &pf);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              goto cleanup_enrich;
                            }
                            got_p = 1;
                          }

                          if (got_p) {
                            cdd_ffi_field_t *grown_p =
                                (cdd_ffi_field_t *)CDD_REALLOC(
                                    fn_n->fields, (fn_n->fields_count + 1) *
                                                      sizeof(cdd_ffi_field_t));
                            if (!grown_p) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              C_CDD_FREE(clean);
                              if (pf.type.fn_return_type) {
                                return cdd_c_keep_err(
                                    CDD_C_ERROR_MEMORY,
                                    parsed_func_ptr_type_free(&pf.type));
                              }
                              return CDD_C_ERROR_MEMORY;
                            }
                            fn_n->fields = grown_p;
                            rc =
                                ffi_apply_param_intent(fn_n->doc, p_slice, &pf);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              if (pf.type.fn_return_type) {
                                C_CDD_FREE(clean);
                                return cdd_c_keep_err(
                                    rc, parsed_func_ptr_type_free(&pf.type));
                              }
                              goto cleanup_enrich;
                            }
                            fn_n->fields[fn_n->fields_count++] = pf;
                          }
                        }
                        p_cur = (p_end < rp) ? (p_end + 1) : rp;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  rc = ffi_reconcile_type_refs(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_enrich;

cleanup_enrich:
  C_CDD_FREE(clean);
  return rc;
}

/**
 * @brief Parses `content` into a CST tree and extracts single-file FFI exports
 * into `ir`.
 *
 * @param[in,out] ir Target FFI IR structure to populate.
 * @param[in] filename Path to the header file being analyzed.
 * @param[in] content Raw source text of the header file.
 * @param[in] config Optional bindings generation configuration.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
static cdd_c_error_t
extract_single_file_exports(cdd_ffi_ir_t *ir, const char *filename,
                            const char *content,
                            const cdd_generate_bindings_config_t *config) {
  cdd_c_error_t rc;
  cdd_c_error_t parse_rc;
  cdd_cst_tree_t *tree_full = NULL;
  az_span span_full;

  if (!ir || !filename || !content)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  span_full = az_span_create_from_str(content);
  parse_rc = cdd_cst_parse(span_full, &tree_full);
  if (parse_rc == CDD_C_ERROR_UNKNOWN) {
    return parse_rc;
  }
  if (parse_rc != CDD_C_SUCCESS) {
    tree_full = NULL;
  }

  rc = extract_single_file_exports_impl(ir, filename, content, config,
                                        tree_full);
  if (rc != CDD_C_SUCCESS) {
    if (tree_full) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tree_full));
    }
    return rc;
  }

  if (tree_full) {
    return cdd_cst_tree_free(tree_full);
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Context for merging included header files into FFI IR.
 */
struct IncludeMergeCtx {
  cdd_ffi_ir_t *ir; /**< FFI IR being built */
  const cdd_generate_bindings_config_t
      *config;                        /**< Binding generation config */
  char **visited;                     /**< Array of visited file paths */
  size_t visited_count;               /**< Number of visited paths */
  size_t visited_capacity;            /**< Capacity of visited array */
  cdd_c_error_t err;                  /**< Error code accumulated */
  struct PreprocessorContext *pp_ctx; /**< Preprocessor context */
};

/**
 * @brief Checks if a path has been visited.
 *
 * @param[in,out] ctx Pointer to merge context.
 * @param[in] path File path.
 * @param[out] out_visited Pointer to receive 1 if visited, 0 otherwise.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t is_visited(struct IncludeMergeCtx *ctx, const char *path,
                                int *out_visited) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_ffi_fail_is_visited)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!ctx || !path || !out_visited)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_visited = 0;
  for (k = 0; k < ctx->visited_count; k++) {
    if (strcmp(ctx->visited[k], path) == 0) {
      *out_visited = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Marks a path as visited.
 *
 * @param[in,out] ctx Pointer to merge context.
 * @param[in] path File path.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t add_visited(struct IncludeMergeCtx *ctx,
                                 const char *path) {
  if (!ctx || !path)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (ctx->visited_count >= ctx->visited_capacity) {
    size_t new_cap =
        ctx->visited_capacity == 0 ? 16 : ctx->visited_capacity * 2;
    char **new_visited =
        (char **)CDD_REALLOC(ctx->visited, new_cap * sizeof(char *));
    if (!new_visited)
      return CDD_C_ERROR_MEMORY;
    ctx->visited = new_visited;
    ctx->visited_capacity = new_cap;
  }
  ctx->visited[ctx->visited_count] = CDD_STRDUP(path);
  if (!ctx->visited[ctx->visited_count])
    return CDD_C_ERROR_MEMORY;
  ctx->visited_count++;
  return CDD_C_SUCCESS;
}

static cdd_c_error_t include_visitor(const struct IncludeInfo *info,
                                     void *user_data);

/**
 * @brief Recursively extracts exports from an included header file.
 *
 * @param[in] filename File name.
 * @param[in] content File contents string.
 * @param[in,out] ctx Pointer to merge context.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t extract_exports_recursive(const char *filename,
                                               const char *content,
                                               struct IncludeMergeCtx *ctx) {
  cdd_c_error_t rc;
  int visited = 0;
  rc = is_visited(ctx, filename, &visited);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (visited)
    return CDD_C_SUCCESS;
  rc = add_visited(ctx, filename);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = extract_single_file_exports(ctx->ir, filename, content, ctx->config);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (ctx->config && ctx->config->recursive_includes) {
    rc = pp_scan_includes(filename, ctx->pp_ctx, include_visitor, ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Include visitor callback for recursive header parsing.
 *
 * @param[in] info Include directive information.
 * @param[in,out] user_data Pointer to merge context.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t include_visitor(const struct IncludeInfo *info,
                                     void *user_data) {
  struct IncludeMergeCtx *ctx;
  if (!info || !user_data)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  ctx = (struct IncludeMergeCtx *)user_data;
  if (ctx->err != CDD_C_SUCCESS)
    return ctx->err;
  if (info->kind == PP_DIR_INCLUDE && info->resolved_path) {
    int visited = 0;
    cdd_c_error_t rc_v = is_visited(ctx, info->resolved_path, &visited);
    if (rc_v != CDD_C_SUCCESS) {
      ctx->err = rc_v;
      return rc_v;
    }
    if (!visited) {
      char *content = NULL;
      size_t sz = 0;
      cdd_c_error_t rc = read_to_file(info->resolved_path, "r", &content, &sz);
      if (rc == CDD_C_ERROR_MEMORY) {
        ctx->err = rc;
        return rc;
      }
      if (rc == CDD_C_SUCCESS) {
        cdd_c_error_t ext_rc =
            extract_exports_recursive(info->resolved_path, content, ctx);
        if (ext_rc != CDD_C_SUCCESS) {
          C_CDD_FREE(content);
          ctx->err = ext_rc;
          return ext_rc;
        }
        C_CDD_FREE(content);
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts all exported C/C++ types, functions, and macros from
 * `filename` (and optionally its recursive includes) into a newly allocated
 * `cdd_ffi_ir_t`.
 *
 * @param[in] filename Header filename being analyzed.
 * @param[in] content Raw C/C++ header source text.
 * @param[in] config Optional binding generation configuration parameters.
 * @param[out] out_ir Output pointer receiving the newly allocated FFI IR
 * structure.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t
cdd_ffi_ir_extract_exports(const char *filename, const char *content,
                           const cdd_generate_bindings_config_t *config,
                           cdd_ffi_ir_t **out_ir) {
  cdd_ffi_ir_t *ir;
  struct IncludeMergeCtx ctx;
  struct PreprocessorContext pp_ctx;
  size_t k;
  cdd_c_error_t rc;

  if (!filename || !content || !out_ir) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  ir = (cdd_ffi_ir_t *)CDD_CALLOC(1, sizeof(cdd_ffi_ir_t));
  if (!ir) {
    return CDD_C_ERROR_MEMORY;
  }

  memset(&ctx, 0, sizeof(ctx));
  memset(&pp_ctx, 0, sizeof(pp_ctx));
  rc = pp_context_init(&pp_ctx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(ir);
    *out_ir = NULL;
    return rc;
  }

  ctx.ir = ir;
  ctx.config = config;
  ctx.pp_ctx = &pp_ctx;

  if (config && config->recursive_includes) {
    char *dir1 = NULL;
    char *dir2 = NULL;
    rc = get_dirname(filename, &dir1);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup_extract;
    }
    rc = pp_add_search_path(&pp_ctx, dir1);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    rc = get_dirname(dir1, &dir2);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    rc = pp_add_search_path(&pp_ctx, dir2);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir2);
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    C_CDD_FREE(dir2);
    C_CDD_FREE(dir1);
#if defined(_WIN32)
    rc = pp_add_macro(&pp_ctx, "_WIN32", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__APPLE__)
    rc = pp_add_macro(&pp_ctx, "__APPLE__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__clang__)
    rc = pp_add_macro(&pp_ctx, "__clang__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__linux__)
    rc = pp_add_macro(&pp_ctx, "__linux__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
    if (strstr(filename, "c_abstract_http.h") != NULL ||
        strstr(content, "C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS") != NULL) {
      rc = pp_add_macro(&pp_ctx, "C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS", "1");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_extract;
      rc = pp_add_macro(&pp_ctx, "C_ABSTRACT_HTTP_ENABLE_SSE", "1");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_extract;
    }
  }

  rc = extract_exports_recursive(filename, content, &ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_extract;
  rc = instantiate_templates(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_extract;

  for (k = 0; k < ctx.visited_count; k++) {
    C_CDD_FREE(ctx.visited[k]);
  }
  C_CDD_FREE(ctx.visited);
  *out_ir = ir;
  return pp_context_free(&pp_ctx);

cleanup_extract: {
  cdd_c_error_t f1;
  cdd_c_error_t f2;
  for (k = 0; k < ctx.visited_count; k++) {
    C_CDD_FREE(ctx.visited[k]);
  }
  C_CDD_FREE(ctx.visited);
  f1 = pp_context_free(&pp_ctx);
  f2 = cdd_ffi_ir_free(ir);
  C_CDD_FREE(ir);
  *out_ir = NULL;
  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
}
}

/**
 * @brief Context for collecting header files during directory FFI extraction.
 */
struct DirHeaderCollectCtx {
  char **paths;    /**< Dynamically allocated array of header file paths */
  size_t count;    /**< Number of collected header file paths */
  size_t capacity; /**< Allocated capacity of `paths` */
};

/**
 * @brief Lexical `qsort` comparator for `const char *` header paths.
 *
 * @param[in] a Pointer to first `char *` element.
 * @param[in] b Pointer to second `char *` element.
 * @return Negative, zero, or positive lexical ordering.
 */
static int compare_header_paths(const void *a, const void *b) {
  const char *pa = *(const char *const *)a;
  const char *pb = *(const char *const *)b;
  return strcmp(pa, pb);
}

/**
 * @brief `walk_directory` callback collecting `.h` and `.hpp` header paths.
 *
 * @param[in] path Candidate regular file path.
 * @param[in,out] user_data Pointer to `struct DirHeaderCollectCtx`.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static NO_DISCARD cdd_c_error_t collect_dir_header_cb(const char *path,
                                                      void *user_data) {
  struct DirHeaderCollectCtx *ctx = (struct DirHeaderCollectCtx *)user_data;
  const char *dot = strrchr(path, '.');
  char *dup_p;

  if (!dot || (strcmp(dot, ".h") != 0 && strcmp(dot, ".hpp") != 0))
    return CDD_C_SUCCESS;

  if (ctx->count >= ctx->capacity) {
    size_t ncap = ctx->capacity == 0 ? 16 : ctx->capacity * 2;
    char **narr = (char **)CDD_REALLOC(ctx->paths, ncap * sizeof(char *));
    if (!narr)
      return CDD_C_ERROR_MEMORY;
    ctx->paths = narr;
    ctx->capacity = ncap;
  }
  dup_p = CDD_STRDUP(path);
  if (!dup_p)
    return CDD_C_ERROR_MEMORY;
  ctx->paths[ctx->count++] = dup_p;
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts all exported C/C++ types, functions, and macros from all
 * `.h`/`.hpp` headers in `dir_path` into a newly allocated `cdd_ffi_ir_t`.
 *
 * @param[in] dir_path Directory path containing C/C++ header files.
 * @param[in] config Optional binding generation configuration parameters.
 * @param[out] out_ir Output pointer receiving the newly allocated FFI IR.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t
cdd_ffi_ir_extract_dir_exports(const char *dir_path,
                               const cdd_generate_bindings_config_t *config,
                               cdd_ffi_ir_t **out_ir) {
  struct DirHeaderCollectCtx dctx;
  cdd_ffi_ir_t *ir = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!dir_path || !out_ir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  *out_ir = NULL;
  memset(&dctx, 0, sizeof(dctx));

  rc = walk_directory(dir_path, collect_dir_header_cb, &dctx);
  if (rc != CDD_C_SUCCESS) {
    for (i = 0; i < dctx.count; i++) {
      C_CDD_FREE(dctx.paths[i]);
    }
    C_CDD_FREE(dctx.paths);
    return rc;
  }

  if (dctx.count > 1) {
    qsort(dctx.paths, dctx.count, sizeof(char *), compare_header_paths);
  }

  ir = (cdd_ffi_ir_t *)CDD_CALLOC(1, sizeof(cdd_ffi_ir_t));
  if (!ir) {
    for (i = 0; i < dctx.count; i++) {
      C_CDD_FREE(dctx.paths[i]);
    }
    C_CDD_FREE(dctx.paths);
    return CDD_C_ERROR_MEMORY;
  }

  for (i = 0; i < dctx.count; i++) {
    char *content = NULL;
    size_t sz = 0;
    rc = read_to_file(dctx.paths[i], "r", &content, &sz);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_dir;
    rc = extract_single_file_exports(ir, dctx.paths[i], content, config);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(content);
      goto cleanup_dir;
    }
    C_CDD_FREE(content);
  }

  rc = instantiate_templates(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_dir;

  for (i = 0; i < dctx.count; i++) {
    C_CDD_FREE(dctx.paths[i]);
  }
  C_CDD_FREE(dctx.paths);
  *out_ir = ir;
  return CDD_C_SUCCESS;

cleanup_dir: {
  cdd_c_error_t frc = cdd_ffi_ir_free(ir);
  C_CDD_FREE(ir);
  for (i = 0; i < dctx.count; i++) {
    C_CDD_FREE(dctx.paths[i]);
  }
  C_CDD_FREE(dctx.paths);
  *out_ir = NULL;
  return cdd_c_keep_err(rc, frc);
}
}

#ifdef CDD_BUILD_TESTS
/**
 * @brief Test wrapper for `int64_to_str`.
 *
 * @param[in] val 64-bit integer value to format.
 * @param[in,out] buf Destination character buffer.
 * @param[in] buf_sz Capacity of `buf` in bytes.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_int64_to_str_test(int64_t val, char *buf,
                                                     size_t buf_sz) {
  return int64_to_str(val, buf, buf_sz);
}

/**
 * @brief Test wrapper for `extract_single_file_exports`.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] filename Header filename.
 * @param[in] content Raw source text.
 * @param[in] config Optional generation configuration.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_extract_single_file_exports_test(
    cdd_ffi_ir_t *ir, const char *filename, const char *content,
    const cdd_generate_bindings_config_t *config) {
  return extract_single_file_exports(ir, filename, content, config);
}

/**
 * @brief Test wrapper for `is_visited`.
 *
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @param[in] path File path to check.
 * @param[out] out_visited Receives 1 if visited, 0 otherwise.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_is_visited_test(void *ctx, const char *path,
                                                   int *out_visited) {
  return is_visited((struct IncludeMergeCtx *)ctx, path, out_visited);
}

/**
 * @brief Test wrapper for `add_visited`.
 *
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @param[in] path File path to mark as visited.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_add_visited_test(void *ctx,
                                                    const char *path) {
  return add_visited((struct IncludeMergeCtx *)ctx, path);
}

/**
 * @brief Test wrapper for `include_visitor`.
 *
 * @param[in] info Pointer to `struct IncludeInfo`.
 * @param[in,out] user_data Pointer to `struct IncludeMergeCtx`.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_include_visitor_test(const void *info,
                                                        void *user_data) {
  return include_visitor((const struct IncludeInfo *)info, user_data);
}

/**
 * @brief Test wrapper for `extract_exports_recursive`.
 *
 * @param[in] filename Header filename.
 * @param[in] content Raw source text.
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_extract_exports_recursive_test(
    const char *filename, const char *content, void *ctx) {
  return extract_exports_recursive(filename, content,
                                   (struct IncludeMergeCtx *)ctx);
}

/**
 * @brief Test wrapper for `ir_add_node`.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] kind Kind of node to add.
 * @param[in] name Node identifier.
 * @param[out] out_node Optional pointer to receive the added node.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t
cdd_ffi_ir_add_node_test(cdd_ffi_ir_t *ir, cdd_ffi_node_kind_t kind,
                         const char *name, cdd_ffi_ir_node_t **out_node) {
  return ir_add_node(ir, kind, name, out_node);
}

/**
 * @brief Test wrapper for `cdd_ffi_malloc_impl`.
 *
 * @param[in] sz Allocation size in bytes.
 * @param[out] out_p Output pointer receiving the allocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_malloc_test(size_t sz, void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_MALLOC(sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Test wrapper for `cdd_ffi_calloc_impl`.
 *
 * @param[in] n Number of elements.
 * @param[in] sz Size of each element in bytes.
 * @param[out] out_p Output pointer receiving the allocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_calloc_test(size_t n, size_t sz,
                                               void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_CALLOC(n, sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Test wrapper for `cdd_ffi_realloc_impl`.
 *
 * @param[in,out] p Existing allocation pointer.
 * @param[in] sz New allocation size in bytes.
 * @param[out] out_p Output pointer receiving the reallocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_realloc_test(void *p, size_t sz,
                                                void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_REALLOC(p, sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Test wrapper for `cdd_ffi_strdup_impl`.
 *
 * @param[in] s Source null-terminated string.
 * @param[out] out_s Output pointer receiving the duplicated string.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_strdup_test(const char *s, char **out_s) {
  if (!out_s)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_s = CDD_STRDUP(s);
  return *out_s ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}
#endif
