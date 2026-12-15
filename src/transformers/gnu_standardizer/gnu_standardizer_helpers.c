/**
 * @file gnu_standardizer_helpers.c
 * @brief Helper routines and AST visitors for GNU standardizer transformer.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
/** @brief Fault-injection countdown for `gnu_alloc_node`. */
C_CDD_EXPORT volatile int g_gnu_alloc_fail = 0;
/** @brief Fault-injection countdown for `replace_token_with_text`. */
C_CDD_EXPORT volatile int g_gnu_replace_fail = 0;
/** @brief Fault-injection countdown for CST builder operations. */
C_CDD_EXPORT volatile int g_gnu_bld_fail = 0;
/** @brief Fault-injection countdown for `gnu_malloc`. */
C_CDD_EXPORT volatile int g_gnu_malloc_fail = 0;
/** @brief Fault-injection countdown for `gnu_find_node`. */
C_CDD_EXPORT volatile int g_gnu_find_fail = 0;
#endif

/**
 * @brief Allocates memory for GNU standardizer transformations.
 *
 * @param[in] sz Number of bytes to allocate.
 * @param[out] out_ptr Output pointer receiving the allocated memory block.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on failure.
 */
cdd_c_error_t gnu_malloc(size_t sz, void **out_ptr) {
  if (!out_ptr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
#ifdef CDD_BUILD_TESTS
  if (g_gnu_malloc_fail > 0 && --g_gnu_malloc_fail == 0) {
    *out_ptr = NULL;
    return CDD_C_ERROR_MEMORY;
  }
#endif
  *out_ptr = C_CDD_MALLOC(sz);
  if (!*out_ptr)
    return CDD_C_ERROR_MEMORY;
  return CDD_C_SUCCESS;
}

/**
 * @brief Allocates a new CST node with fault-injection support.
 *
 * @param[in] kind CST node kind to allocate.
 * @param[out] out_node Output pointer receiving the allocated CST node.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on failure.
 */
cdd_c_error_t gnu_alloc_node(enum cdd_cst_node_kind_t kind,
                             cdd_cst_node_t **out_node) {
#ifdef CDD_BUILD_TESTS
  if (g_gnu_alloc_fail > 0 && --g_gnu_alloc_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  return cdd_cst_alloc_node(kind, out_node);
}

/**
 * @brief Finds the parent CST node and child index for a given token.
 *
 * @param[in] root Root CST node to search.
 * @param[in] tok Target token to locate.
 * @param[out] out_idx Output pointer receiving the child index within the
 * parent node.
 * @param[out] out_node Output pointer receiving the parent CST node.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_NOT_FOUND if not found.
 */
cdd_c_error_t gnu_find_node(cdd_cst_node_t *root, cdd_token_t *tok,
                            size_t *out_idx, cdd_cst_node_t **out_node) {
#ifdef CDD_BUILD_TESTS
  if (g_gnu_find_fail > 0 && --g_gnu_find_fail == 0)
    return CDD_C_ERROR_NOT_FOUND;
#endif
  return cdd_cst_find_node_for_token(root, tok, out_idx, out_node);
}

/**
 * @brief Safely pools a string duplicate into the CST tree's string pool.
 *
 * @param[in,out] tree Target CST tree structure.
 * @param[in] str Source string to duplicate and pool.
 * @param[out] out_pooled Output pointer receiving the pooled string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT or
 * CDD_C_ERROR_MEMORY on error.
 */
cdd_c_error_t cdd_pool_string_safe(cdd_cst_tree_t *tree, const char *str,
                                   const char **out_pooled) {
  char *dup;
  if (!out_pooled)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_pooled = NULL;
  if (!tree || !str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  dup = C_CDD_STRDUP(str);
  if (!dup)
    return CDD_C_ERROR_MEMORY;
  if (tree->num_strings >= tree->string_capacity) {
    size_t new_cap =
        tree->string_capacity == 0 ? 32 : tree->string_capacity * 2;
    char **new_pool =
        (char **)C_CDD_REALLOC(tree->string_pool, new_cap * sizeof(char *));
    if (!new_pool) {
      C_CDD_FREE(dup);
      return CDD_C_ERROR_MEMORY;
    }
    tree->string_pool = new_pool;
    tree->string_capacity = new_cap;
  }
  tree->string_pool[tree->num_strings++] = dup;
  *out_pooled = dup;
  return CDD_C_SUCCESS;
}

/**
 * @brief Safely pools a string of given length into the CST tree's string pool.
 *
 * @param[in,out] tree Target CST tree structure.
 * @param[in] str Source string buffer.
 * @param[in] len Length of source string to copy.
 * @param[out] out_pooled Output pointer receiving the pooled string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT or
 * CDD_C_ERROR_MEMORY on error.
 */
cdd_c_error_t cdd_pool_string_safe_len(cdd_cst_tree_t *tree, const char *str,
                                       size_t len, const char **out_pooled) {
  cdd_c_error_t rc;
  char *dup;
  if (!out_pooled)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_pooled = NULL;
  if (!tree || !str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = gnu_malloc(len + 1, (void **)&dup);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(dup, str, len);
  dup[len] = '\0';
  if (tree->num_strings >= tree->string_capacity) {
    size_t new_cap =
        tree->string_capacity == 0 ? 32 : tree->string_capacity * 2;
    char **new_pool =
        (char **)C_CDD_REALLOC(tree->string_pool, new_cap * sizeof(char *));
    if (!new_pool) {
      C_CDD_FREE(dup);
      return CDD_C_ERROR_MEMORY;
    }
    tree->string_pool = new_pool;
    tree->string_capacity = new_cap;
  }
  tree->string_pool[tree->num_strings++] = dup;
  *out_pooled = dup;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends an integer as string to the buffer.
 *
 * @param[in,out] p Pointer to destination buffer.
 * @param[in] v Integer value to append.
 * @param[out] out_p Pointer receiving the updated buffer end pointer.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
cdd_c_error_t cdd_append_int(char *p, int v, char **out_p) {
  char temp[32];
  int i = 0, j;
  unsigned int u;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!p || !out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (v == 0) {
    *p++ = '0';
    *p = '\0';
    *out_p = p;
    return CDD_C_SUCCESS;
  }
  if (v < 0) {
    *p++ = '-';
    u = (unsigned int)-v;
  } else {
    u = (unsigned int)v;
  }
  while (u > 0) {
    temp[i++] = (char)('0' + (u % 10));
    u /= 10;
  }
  for (j = i - 1; j >= 0; j--) {
    *p++ = temp[j];
  }
  *p = '\0';
  *out_p = p;
  return CDD_C_SUCCESS;
}

/**
 * @brief Replaces a token child in the CST with a new token holding text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Existing token in CST to replace.
 * @param[in] kind Token kind for replacement token.
 * @param[in] text Replacement text.
 * @param[in] len Length of replacement text.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t replace_token_with_text(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                      enum cdd_token_kind_t kind,
                                      const char *text, size_t len) {
  size_t c_idx;
  cdd_cst_node_t *p_node = NULL;
  cdd_token_t *active_tok = NULL;
  cdd_token_t *n_tok = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_gnu_replace_fail > 0 && --g_gnu_replace_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  if (!tree || !tok)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_cst_find_node_for_token(tree->root, tok, &c_idx, &p_node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  active_tok = p_node->children[c_idx].val.token;
  rc = cdd_cst_create_token_len(tree, kind, text, len, &n_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  n_tok->line = active_tok->line;
  n_tok->column = active_tok->column;
  n_tok->offset = active_tok->offset;
  n_tok->leading_trivia = active_tok->leading_trivia;
  n_tok->trailing_trivia = active_tok->trailing_trivia;
  active_tok->leading_trivia = NULL;
  active_tok->trailing_trivia = NULL;
  tok->kind = kind;
  tok->start = (const uint8_t *)text;
  tok->length = len;
  return cdd_cst_replace_token_child(p_node, c_idx, n_tok);
}

/**
 * @brief Parses a decimal 128-bit literal into high and low 64-bit words.
 *
 * @param[in] str Decimal literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
cdd_c_error_t cdd_parse_128_literal(const char *str, size_t len,
                                    uint64_t *out_high, uint64_t *out_low) {
  uint64_t high = 0;
  uint64_t low = 0;
  size_t j;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_high || !out_low)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_high = 0;
  *out_low = 0;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (j = 0; j < len; j++) {
    uint64_t d;
    uint64_t low_part, high_part;
    if (str[j] >= '0' && str[j] <= '9') {
      d = (uint64_t)(str[j] - '0');
    } else {
      break; /* Reached suffix or end */
    }
    /* Accurate 128-bit multiply by 10 */
    {
      uint64_t al = low & 0xFFFFFFFF;
      uint64_t ah = low >> 32;
      uint64_t bl = 10;
      uint64_t p00 = al * bl;
      uint64_t p01 = al * 0;
      uint64_t p10 = ah * bl;
      uint64_t mid = p01 + (p00 >> 32) + p10;
      low_part = (mid << 32) | (p00 & 0xFFFFFFFF);
      high_part = high * 10 + (mid >> 32);
    }
    low = low_part + d;
    high = high_part + (low < low_part ? 1 : 0);
  }
  *out_high = high;
  *out_low = low;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a hexadecimal 128-bit literal into high and low 64-bit words.
 *
 * @param[in] str Hexadecimal literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
cdd_c_error_t cdd_parse_hex_128_literal(const char *str, size_t len,
                                        uint64_t *out_high, uint64_t *out_low) {
  uint64_t high = 0;
  uint64_t low = 0;
  size_t j = 2; /* Skip 0x */
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_high || !out_low)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_high = 0;
  *out_low = 0;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (; j < len; j++) {
    uint64_t d;
    if (str[j] >= '0' && str[j] <= '9') {
      d = (uint64_t)(str[j] - '0');
    } else if (str[j] >= 'a' && str[j] <= 'f') {
      d = (uint64_t)(str[j] - 'a' + 10);
    } else if (str[j] >= 'A' && str[j] <= 'F') {
      d = (uint64_t)(str[j] - 'A' + 10);
    } else {
      break; /* Suffix */
    }
    high = (high << 4) | (low >> 60);
    low = (low << 4) | d;
  }
  *out_high = high;
  *out_low = low;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a binary 128-bit literal (`0b...`) into high and low 64-bit
 * words.
 *
 * @param[in] str Binary literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
cdd_c_error_t cdd_parse_bin_128_literal(const char *str, size_t len,
                                        uint64_t *out_high, uint64_t *out_low) {
  uint64_t high = 0;
  uint64_t low = 0;
  size_t j = 2;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_high || !out_low)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_high = 0;
  *out_low = 0;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (; j < len; j++) {
    uint64_t d;
    if (str[j] == '\'')
      continue;
    if (str[j] == '0' || str[j] == '1') {
      d = (uint64_t)(str[j] - '0');
    } else {
      break;
    }
    high = (high << 1) | (low >> 63);
    low = (low << 1) | d;
  }
  *out_high = high;
  *out_low = low;
  return CDD_C_SUCCESS;
}

/**
 * @brief CST node visitor for standardizing magic macro identifiers.
 *
 * @param[in,out] node CST node to inspect and transform.
 * @param[in,out] user_data Pointer to magic context.
 * @return CDD_C_SUCCESS on success, or error code.
 */
cdd_c_error_t cdd_magic_visitor(cdd_cst_node_t *node, void *user_data) {
  struct magic_ctx *ctx = (struct magic_ctx *)user_data;
  size_t i;
  if (!node || !user_data)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *tok = node->children[i].val.token;
      if (tok->kind == CDD_TOKEN_IDENTIFIER) {
        if ((tok->length == 12 &&
             memcmp(tok->start, "__FUNCTION__", 12) == 0) ||
            (tok->length == 19 &&
             memcmp(tok->start, "__PRETTY_FUNCTION__", 19) == 0) ||
            (tok->length == 8 && memcmp(tok->start, "__func__", 8) == 0)) {
          cdd_c_error_t rc_tok;
          const char *pooled;
          cdd_token_t *new_tok = NULL;
          char *buf;
          rc_tok = gnu_malloc(ctx->func_len + 3, (void **)&buf);
          if (rc_tok != CDD_C_SUCCESS)
            return rc_tok;
          buf[0] = '"';
          memcpy(buf + 1, ctx->func_name, ctx->func_len);
          buf[1 + ctx->func_len] = '"';
          buf[2 + ctx->func_len] = '\0';

          rc_tok = cdd_pool_string_safe(ctx->tree, buf, &pooled);
          if (rc_tok != CDD_C_SUCCESS) {
            C_CDD_FREE(buf);
            return rc_tok;
          }
          C_CDD_FREE(buf);
          rc_tok = cdd_cst_create_token_len(ctx->tree, CDD_TOKEN_STRING, pooled,
                                            ctx->func_len + 2, &new_tok);
          if (rc_tok != CDD_C_SUCCESS)
            return rc_tok;
          new_tok->line = tok->line;
          new_tok->column = tok->column;
          new_tok->offset = tok->offset;
          new_tok->leading_trivia = tok->leading_trivia;
          new_tok->trailing_trivia = tok->trailing_trivia;
          tok->leading_trivia = NULL;
          tok->trailing_trivia = NULL;
          rc_tok = cdd_cst_replace_token_child(node, i, new_tok);
          if (rc_tok != CDD_C_SUCCESS)
            return rc_tok;
          tok->kind = CDD_TOKEN_STRING;
          tok->start = (const uint8_t *)pooled;
          tok->length = ctx->func_len + 2;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief CST node visitor to detect trampoline function calls.
 *
 * @param[in] node CST node to inspect.
 * @param[in,out] user_data Pointer to trampoline context.
 * @return CDD_C_SUCCESS on success, or error code on trampoline detection or
 * error.
 */
cdd_c_error_t cdd_tramp_visitor(cdd_cst_node_t *node, void *user_data) {
  struct tramp_ctx *ctx = (struct tramp_ctx *)user_data;
  size_t i;
  if (!ctx)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (ctx->is_tramp)
    return CDD_C_SUCCESS;
  if (!node)
    return CDD_C_SUCCESS;

  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *tok = node->children[i].val.token;
      if (tok->kind == CDD_TOKEN_IDENTIFIER && tok->length == ctx->length &&
          memcmp(tok->start, ctx->name, ctx->length) == 0) {
        /* Check if it's the declaration name itself.
           If the identifier's parent is the function node we are checking, it's
           the name. */
        if (node == ctx->func_node) {
          continue; /* Skip the definition name itself */
        }

        {
          cdd_token_t *next = tok + 1;
          /* If followed by LPAREN, it's a direct call, not a trampoline */
          while (next->length == 0) {
            next++;
          }
          if (next->kind != CDD_TOKEN_LPAREN) {
            ctx->is_tramp = 1;
            return CDD_C_ERROR_UNKNOWN; /* abort traversal */
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief CST node visitor for validating inline assembly statements.
 *
 * @param[in] node CST node to inspect.
 * @param[in,out] user_data User data context pointer.
 * @return CDD_C_SUCCESS on success, or error code.
 */
cdd_c_error_t cdd_asm_visitor(cdd_cst_node_t *node, void *user_data) {
  struct gnu_standardizer_ctx_t *gctx =
      (struct gnu_standardizer_ctx_t *)user_data;
  if (!node)
    return CDD_C_SUCCESS;
  if (gctx && gctx->tree && node == gctx->tree->root) {
    return gnu_standardize_asm_ctx(gctx->tree, gctx);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Infers the C type from a sequence of tokens.
 *
 * @param[in] tokens Token array.
 * @param[in] num_tokens Number of tokens in array.
 * @param[out] out_type Pointer receiving inferred type string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * out_type.
 */
cdd_c_error_t cdd_infer_type(const cdd_token_t *tokens, size_t num_tokens,
                             const char **out_type) {
  size_t i;
  if (!out_type)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_type = NULL;
  if (!tokens || num_tokens == 0) {
    *out_type = "int";
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < num_tokens; i++) {
    const cdd_token_t *t = &tokens[i];

    int is_type = 0;
    if (t->kind == CDD_TOKEN_KEYWORD_INT || t->kind == CDD_TOKEN_KEYWORD_STRUCT)
      is_type = 1;
    else if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if ((t->length == 4 && memcmp(t->start, "char", 4) == 0) ||
          (t->length == 5 && memcmp(t->start, "float", 5) == 0) ||
          (t->length == 6 && memcmp(t->start, "double", 6) == 0) ||
          (t->length == 4 && memcmp(t->start, "void", 4) == 0) ||
          (t->length == 5 && memcmp(t->start, "union", 5) == 0) ||
          (t->length == 4 && memcmp(t->start, "enum", 4) == 0) ||
          (t->length == 8 && memcmp(t->start, "unsigned", 8) == 0) ||
          (t->length == 6 && memcmp(t->start, "signed", 6) == 0) ||
          (t->length == 4 && memcmp(t->start, "long", 4) == 0) ||
          (t->length == 5 && memcmp(t->start, "short", 5) == 0)) {
        is_type = 1;
      }
    }
    if (is_type) {

      /* It's likely a type already */
      *out_type = NULL;
      return CDD_C_SUCCESS;
    }
  }
  /* Bit-field inference: expr.field or expr->field */
  if (num_tokens >= 3 && (tokens[num_tokens - 2].kind == CDD_TOKEN_DOT ||
                          tokens[num_tokens - 2].kind == CDD_TOKEN_ARROW)) {
    *out_type = "int";
    return CDD_C_SUCCESS;
  }
  /* Expression inference */
  if (num_tokens == 1 && tokens[0].kind == CDD_TOKEN_STRING) {
    *out_type = "const char *";
    return CDD_C_SUCCESS;
  }
  if (num_tokens == 1 && tokens[0].kind == CDD_TOKEN_NUMBER) {
    const char *str = (const char *)tokens[0].start;
    size_t len = tokens[0].length;
    size_t j;
    for (j = 0; j < len; j++) {
      if (str[j] == '.' || str[j] == 'p' || str[j] == 'P' || str[j] == 'e' ||
          str[j] == 'E') {
        if (str[len - 1] == 'f' || str[len - 1] == 'F') {
          *out_type = "float";
          return CDD_C_SUCCESS;
        }
        *out_type = "double";
        return CDD_C_SUCCESS;
      }
    }
    for (j = 0; j < len; j++) {
      if (str[j] == 'u' || str[j] == 'U') {
        if (str[len - 1] == 'l' || str[len - 1] == 'L') {
          *out_type = "unsigned long";
          return CDD_C_SUCCESS;
        }
        *out_type = "unsigned int";
        return CDD_C_SUCCESS;
      }
      if (str[j] == 'l' || str[j] == 'L') {
        *out_type = "long";
        return CDD_C_SUCCESS;
      }
    }
    *out_type = "int";
    return CDD_C_SUCCESS;
  }
  /* Fallback via CST type evaluator */
  {
    char eval_buf[64];
    static const char *const k_canon[] = {
        "int",         "unsigned int",       "long",   "unsigned long",
        "long long",   "unsigned long long", "float",  "double",
        "long double", "const char *",       "char *", "void *"};
    size_t k;
    cdd_c_error_t rc = cdd_cst_eval_tokens_type(
        NULL, NULL, tokens, num_tokens, CDD_CST_TYPE_MODE_RVALUE, eval_buf,
        sizeof(eval_buf), NULL);
    if (rc != CDD_C_SUCCESS) {
      *out_type = "int";
      return rc;
    }
    for (k = 0; k < sizeof(k_canon) / sizeof(k_canon[0]); k++) {
      if (strcmp(eval_buf, k_canon[k]) == 0) {
        *out_type = k_canon[k];
        return rc;
      }
    }
    *out_type = "int";
    return rc;
  }
}

/**
 * @brief Evaluates an expression or type slice using `gctx->sem_env` and
 * `cdd_cst_type_eval`.
 *
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] context_node Optional CST node locating the active lexical scope.
 * @param[in] tokens Token slice to evaluate.
 * @param[in] num_tokens Number of tokens in `tokens`.
 * @param[in] mode `cdd_cst_type_eval_mode_t` evaluation mode.
 * @param[out] out_buf Output buffer receiving canonical C type text.
 * @param[in] out_cap Capacity of `out_buf`.
 * @param[out] out_is_type_expr Optional flag set to 1 if `tokens` names a type.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t cdd_eval_expr_type_scoped(struct gnu_standardizer_ctx_t *gctx,
                                        cdd_cst_node_t *context_node,
                                        const cdd_token_t *tokens,
                                        size_t num_tokens, int mode,
                                        char *out_buf, size_t out_cap,
                                        int *out_is_type_expr) {
  cdd_cst_scope_t *scope = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_buf || out_cap == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (out_is_type_expr)
    *out_is_type_expr = 0;
  if (!tokens || num_tokens == 0) {
    CDD_SNPRINTF(out_buf, out_cap, "int");
    return CDD_C_SUCCESS;
  }
  if (gctx && gctx->sem_env && gctx->sem_env->global_scope) {
    cdd_c_error_t rc_sc =
        cdd_cst_scope_find_for_node(gctx->sem_env, context_node, &scope);
    if (rc_sc != CDD_C_SUCCESS)
      return rc_sc;
  }
  return cdd_cst_eval_tokens_type(gctx ? gctx->sem_env : NULL, scope, tokens,
                                  num_tokens, mode, out_buf, out_cap,
                                  out_is_type_expr);
}

/**
 * @brief Checks if `config` targets an MSVC compiler profile.
 *
 * @param[in] config Optional transformer configuration.
 * @param[out] out_is_msvc Receives 1 if targeting MSVC, else 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT.
 */
cdd_c_error_t gnu_is_msvc_target(const cdd_transform_config_t *config,
                                 int *out_is_msvc) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_is_msvc)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_is_msvc = 0;
  if (!config || config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
      config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
      config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
      config->target_profile == CDD_TARGET_PROFILE_ISO_C11)
    return CDD_C_SUCCESS;
  if (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
      config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
      config->msvc_ver > 0 || config->with_auto_win_msvc) {
    *out_is_msvc = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `config` targets strict non-MSVC ISO C89.
 *
 * @param[in] config Optional transformer configuration.
 * @param[out] out_is_iso_c89 Receives 1 if targeting strict ISO C89, else 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT.
 */
cdd_c_error_t gnu_is_strict_iso_c89(const cdd_transform_config_t *config,
                                    int *out_is_iso_c89) {
  int is_msvc = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_is_iso_c89)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_is_iso_c89 = 0;
  if (!config)
    return CDD_C_SUCCESS;
  rc = gnu_is_msvc_target(config, &is_msvc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_msvc)
    return CDD_C_SUCCESS;
  if (config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
      config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
      config->target_c89) {
    *out_is_iso_c89 = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Best-effort lookup of a token's owning CST node and child index.
 *
 * @param[in] root Root CST node to search.
 * @param[in] tok Target token to locate.
 * @param[out] out_idx Child index when found.
 * @param[out] out_node Owning CST node, or NULL when not found.
 * @return CDD_C_SUCCESS or fault-injected error code.
 */
cdd_c_error_t gnu_opt_find_node(cdd_cst_node_t *root, cdd_token_t *tok,
                                size_t *out_idx, cdd_cst_node_t **out_node) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_node = NULL;
  rc = gnu_find_node(root, tok, out_idx, out_node);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_node = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Best-effort lookup of the lexical scope enclosing `node`.
 *
 * @param[in] env Semantic scope environment.
 * @param[in] node Target CST node.
 * @param[in,out] io_scope Updated to the found scope on match.
 * @return CDD_C_SUCCESS or fault-injected error code.
 */
cdd_c_error_t gnu_opt_scope_for_node(const cdd_cst_scope_env_t *env,
                                     const cdd_cst_node_t *node,
                                     cdd_cst_scope_t **io_scope) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = cdd_cst_scope_find_for_node(env, node, io_scope);
  if (rc == CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}

/**
 * @brief Best-effort symbol lookup in `scope` and ancestor scopes.
 *
 * @param[in] scope Starting lexical scope.
 * @param[in] name Symbol identifier to look up.
 * @param[in] kind Symbol namespace/kind filter.
 * @param[out] out_sym Found symbol pointer, or NULL when not found.
 * @return CDD_C_SUCCESS or fault-injected error code.
 */
cdd_c_error_t gnu_opt_scope_lookup(const cdd_cst_scope_t *scope,
                                   const char *name,
                                   enum cdd_cst_symbol_kind_t kind,
                                   cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  rc = cdd_cst_scope_lookup_in_scope(scope, name, kind, out_sym);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_sym = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Best-effort scoped type evaluation returning `*out_ok = 1` on success.
 *
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] context_node Optional CST node locating the active lexical scope.
 * @param[in] tokens Token slice to evaluate.
 * @param[in] num_tokens Number of tokens in `tokens`.
 * @param[in] mode Evaluation mode.
 * @param[out] out_buf Output buffer receiving canonical C type text.
 * @param[in] out_cap Capacity of `out_buf`.
 * @param[out] out_is_type_expr Optional flag set to 1 if `tokens` names a type.
 * @param[out] out_ok Receives 1 if type evaluation succeeded, 0 otherwise.
 * @return CDD_C_SUCCESS or fault-injected error code.
 */
cdd_c_error_t gnu_opt_eval_type_scoped(struct gnu_standardizer_ctx_t *gctx,
                                       cdd_cst_node_t *context_node,
                                       const cdd_token_t *tokens,
                                       size_t num_tokens, int mode,
                                       char *out_buf, size_t out_cap,
                                       int *out_is_type_expr, int *out_ok) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok = 0;
  rc = cdd_eval_expr_type_scoped(gctx, context_node, tokens, num_tokens, mode,
                                 out_buf, out_cap, out_is_type_expr);
  if (rc == CDD_C_SUCCESS) {
    *out_ok = 1;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Pools `snippet`, parses it via `cdd_cst_builder_t`, and splices its
 * children into `*target_parent` at `[insert_idx, insert_idx + delete_cnt)`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] target_parent Pointer to parent node pointer.
 * @param[in] insert_idx Child insertion index.
 * @param[in] delete_cnt Number of existing children to replace.
 * @param[in] snippet C source snippet to pool and splice.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_splice_snippet_at(cdd_cst_tree_t *tree,
                                    cdd_cst_node_t **target_parent,
                                    size_t insert_idx, size_t delete_cnt,
                                    const char *snippet) {
  const char *pooled = NULL;
  cdd_cst_node_t *node = NULL;
  cdd_cst_builder_t bld;
  cdd_c_error_t rc;
  rc = cdd_pool_string_safe(tree, snippet, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = gnu_alloc_node(CDD_CST_UNKNOWN, &node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cst_builder_init(&bld, tree, node);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_free_node_only(node));
  }
  rc = cdd_cst_bld_snippet(&bld, pooled);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(node)));
  }
  if (delete_cnt == 0 && insert_idx < (*target_parent)->num_children) {
    const cdd_cst_child_t *tch = &(*target_parent)->children[insert_idx];
    while (tch->kind == CDD_CST_CHILD_NODE && tch->val.node->num_children > 0) {
      tch = &tch->val.node->children[0];
    }
    if (tch->kind == CDD_CST_CHILD_TOKEN && tch->val.token->leading_trivia) {
      node->children[0].val.token->leading_trivia =
          tch->val.token->leading_trivia;
      tch->val.token->leading_trivia = NULL;
    }
  }
  rc = cdd_cst_splice_children(tree, target_parent, insert_idx, delete_cnt,
                               node->children, node->num_children);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(node)));
  }
  return cdd_c_keep_err(cdd_cst_builder_free(&bld),
                        cdd_cst_free_node_only(node));
}

/**
 * @brief Serializes `toks[0..count)` into `out_buf` by iterating tokens without
 * subtracting `start` pointers across separate heap allocations.
 *
 * @param[in] toks First token of slice.
 * @param[in] count Number of tokens in slice.
 * @param[out] out_buf Destination character buffer.
 * @param[in] cap Capacity of `out_buf` in bytes.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_tokens_to_str(const cdd_token_t *toks, size_t count,
                                char *out_buf, size_t cap) {
  size_t pos = 0;
  size_t k;
  const cdd_token_t *prev = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_buf || cap == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  out_buf[0] = '\0';
  if (!toks)
    return CDD_C_SUCCESS;
  for (k = 0; k < count; k++) {
    const cdd_token_t *cur = &toks[k];
    int need_sp = 0;
    if (cur->length == 0)
      continue;
    if (prev != NULL) {
      unsigned char c1 = prev->start[prev->length - 1];
      unsigned char c2 = cur->start[0];
      if (prev->trailing_trivia != NULL || cur->leading_trivia != NULL) {
        need_sp = 1;
      } else if ((isalnum(c1) || c1 == '_') &&
                 (isalnum(c2) || c2 == '_' || c2 == '"' || c2 == '\'')) {
        need_sp = 1;
      } else if (((c1 == '+' && c2 == '+') || (c1 == '-' && c2 == '-') ||
                  ((c1 == 'e' || c1 == 'E' || c1 == 'p' || c1 == 'P') &&
                   (c2 == '+' || c2 == '-'))) &&
                 cur->offset != prev->offset + 1) {
        need_sp = 1;
      }
    }
    if (need_sp && pos + 1 < cap) {
      out_buf[pos++] = ' ';
    }
    if (pos + cur->length < cap) {
      memcpy(out_buf + pos, cur->start, cur->length);
      pos += cur->length;
    }
    prev = cur;
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a built-in C type/storage/qualifier keyword or
 * standard fixed-width integer typedef name.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_type_kw Receives 1 if `tok` is a type keyword, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t gnu_is_type_kw_tok(const cdd_token_t *tok, int *out_is_type_kw) {
  static const char *const k_type_kws[] = {
      "void",       "char",      "short",      "int",      "long",
      "float",      "double",    "signed",     "unsigned", "struct",
      "union",      "enum",      "const",      "volatile", "restrict",
      "__restrict", "static",    "extern",     "register", "auto",
      "inline",     "__inline",  "__inline__", "_Bool",    "bool",
      "__int128",   "__int64",   "size_t",     "ssize_t",  "ptrdiff_t",
      "intptr_t",   "uintptr_t", "int8_t",     "uint8_t",  "int16_t",
      "uint16_t",   "int32_t",   "uint32_t",   "int64_t",  "uint64_t"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_is_type_kw)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_is_type_kw = 0;
  if (!tok || tok->length == 0)
    return CDD_C_SUCCESS;
  if (tok->kind == CDD_TOKEN_KEYWORD_INT ||
      tok->kind == CDD_TOKEN_KEYWORD_STRUCT ||
      tok->kind == CDD_TOKEN_KEYWORD___INT128 ||
      tok->kind == CDD_TOKEN_KEYWORD_TYPEOF ||
      tok->kind == CDD_TOKEN_KEYWORD___AUTO_TYPE) {
    *out_is_type_kw = 1;
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < sizeof(k_type_kws) / sizeof(k_type_kws[0]); k++) {
    size_t kl = strlen(k_type_kws[k]);
    if (tok->length == kl && memcmp(tok->start, k_type_kws[k], kl) == 0) {
      *out_is_type_kw = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
