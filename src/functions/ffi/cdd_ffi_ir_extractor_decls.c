/**
 * @file cdd_ffi_ir_extractor_decls.c
 * @brief CST declaration, struct/union/enum/typedef, macro constant, and
 * function-signature node extractors for the FFI IR.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_ir_extractor_internal.h"
#include "../../classes/parse/cdd_cst_query.h"
#include "../../classes/parse/inspector.h"
#include "../../functions/parse/macro_evaluator.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/*
 * @brief Converts a 64-bit signed integer to a string.
 *
 * @param[in] val Value to convert.
 * @param[in,out] buf Output buffer.
 * @param[in] buf_sz Size of output buffer.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_int64_to_str(int64_t val, char *buf,
                                                 size_t buf_sz) {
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

/*
 * @brief Parses a simple C type slice (e.g., `const char *`, `struct Foo *`,
 * `int32_t`) into a `cdd_ffi_type_t`.
 *
 * @param[in] raw Start of C type text.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_type Destination FFI type structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_simple_type_str(
    const char *raw, size_t len, cdd_ffi_type_t *out_type) {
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

/*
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
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_parse_c_decl_item(const char *param_str, size_t param_len,
                             int keep_fixed_array, cdd_ffi_field_t *out_field) {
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
      rc = cdd_ffi_ir_parse_c_simple_type_str(param_str, id_start,
                                              &out_field->type);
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
    cdd_c_error_t rc = cdd_ffi_ir_parse_c_simple_type_str(param_str, eff_len,
                                                          &out_field->type);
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

/*
 * @brief Splits a single trimmed C parameter declaration into type and optional
 * name (decaying `[N]` parameter arrays to pointers per ISO C).
 *
 * @param[in] param_str Trimmed parameter slice (`param_len > 0`).
 * @param[in] param_len Length of `param_str`.
 * @param[out] out_field Destination parameter field structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_param_item(
    const char *param_str, size_t param_len, cdd_ffi_field_t *out_field) {
  return cdd_ffi_ir_parse_c_decl_item(param_str, param_len, 0, out_field);
}

/*
 * @brief Releases heap allocations owned by a parsed function-pointer
 * `cdd_ffi_type_t` descriptor (`fn_return_type` and `fn_params`).
 *
 * @param[in,out] t Non-NULL function-pointer type descriptor to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_parsed_func_ptr_type_free(cdd_ffi_type_t *t) {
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

/*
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
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_func_ptr_decl(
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

  rc = cdd_ffi_ir_parse_c_simple_type_str(decl, (size_t)(open1 - decl),
                                          out_type->fn_return_type);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_ir_parsed_func_ptr_type_free(out_type));
  }

  if (id_e > id_s) {
    size_t nlen = (size_t)(id_e - id_s);
    *out_name = (char *)CDD_CALLOC(nlen + 1, 1);
    if (!*out_name) {
      return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                            cdd_ffi_ir_parsed_func_ptr_type_free(out_type));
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
                                cdd_ffi_ir_parsed_func_ptr_type_free(out_type));
        }
        out_type->fn_params = new_params;
        rc = cdd_ffi_ir_parse_c_param_item(
            trim_s, seg_len, &out_type->fn_params[out_type->fn_params_count]);
        if (rc != CDD_C_SUCCESS) {
          out_type->fn_params_count++;
          C_CDD_FREE(*out_name);
          *out_name = NULL;
          return cdd_c_keep_err(rc,
                                cdd_ffi_ir_parsed_func_ptr_type_free(out_type));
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

  rc = cdd_ffi_ir_extract_func_ptr_typedefs_and_packed(ir, content);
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
                rc =
                    cdd_ffi_ir_int64_to_str(eval_res.int_val, buf, sizeof(buf));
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
    rc = cdd_ffi_ir_enrich_c_header_exports(ir, content, &pp_ctx);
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

/*
 * @brief Parses `content` into a CST tree and extracts single-file FFI exports
 * into `ir`.
 *
 * @param[in,out] ir Target FFI IR structure to populate.
 * @param[in] filename Path to the header file being analyzed.
 * @param[in] content Raw source text of the header file.
 * @param[in] config Optional bindings generation configuration.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_single_file_exports(
    cdd_ffi_ir_t *ir, const char *filename, const char *content,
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

#ifdef CDD_BUILD_TESTS
/*
 * @brief Test wrapper for `cdd_ffi_ir_int64_to_str`.
 *
 * @param[in] val 64-bit integer value to format.
 * @param[in,out] buf Destination character buffer.
 * @param[in] buf_sz Capacity of `buf` in bytes.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_int64_to_str_test(int64_t val, char *buf,
                                                     size_t buf_sz) {
  return cdd_ffi_ir_int64_to_str(val, buf, buf_sz);
}

/*
 * @brief Test wrapper for `cdd_ffi_ir_extract_single_file_exports`.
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
  return cdd_ffi_ir_extract_single_file_exports(ir, filename, content, config);
}

#endif /* CDD_BUILD_TESTS */
