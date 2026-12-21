/**
 * @file gnu_standardizer_builtins.c
 * @brief GNU builtin intrinsics and GCC inline assembly lowering pass.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

/**
 * @brief Appends a string fragment into `hdr` within `cap`.
 *
 * @param[in,out] hdr Destination buffer.
 * @param[in] cap Buffer capacity.
 * @param[in,out] io_len Current length.
 * @param[in] str Fragment to append.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_shim_append(char *hdr, size_t cap, size_t *io_len,
                                     const char *str) {
  size_t sl = strlen(str) & (cap - 1);
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memcpy(hdr + *io_len, str, sl);
  *io_len += sl;
  hdr[*io_len] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the matching `)` and top-level `,` argument boundaries for a
 * call starting at `lparen_idx`.
 */
cdd_c_error_t gnu_parse_call_args(const cdd_token_t *toks, size_t n,
                                  size_t lparen_idx, size_t *out_rparen,
                                  size_t out_commas[8], size_t *out_num_commas,
                                  int *out_found) {
  size_t k;
  int depth = 0;
  size_t nc = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_rparen = 0;
  *out_num_commas = 0;
  *out_found = 0;
  for (k = lparen_idx; k < n; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN ||
        toks[k].kind == CDD_TOKEN_LBRACKET ||
        toks[k].kind == CDD_TOKEN_LBRACE) {
      depth++;
    } else if (toks[k].kind == CDD_TOKEN_RPAREN ||
               toks[k].kind == CDD_TOKEN_RBRACKET ||
               toks[k].kind == CDD_TOKEN_RBRACE) {
      depth--;
      if (depth == 0) {
        if (toks[k].kind == CDD_TOKEN_RPAREN) {
          *out_rparen = k;
          *out_num_commas = nc;
          *out_found = 1;
        }
        return CDD_C_SUCCESS;
      }
    } else if (depth == 1 && toks[k].kind == CDD_TOKEN_COMMA && nc < 8) {
      out_commas[nc++] = k;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts the token text covered by `toks[s..e_excl)`.
 */
cdd_c_error_t gnu_slice_text(const cdd_token_t *toks, size_t s, size_t e_excl,
                             char *buf, size_t cap) {
  if (s >= e_excl) {
    buf[0] = '\0';
    return CDD_C_SUCCESS;
  }
  return gnu_tokens_to_str(&toks[s], e_excl - s, buf, cap);
}

/**
 * @brief Strips pure whitespace and newline trivia nodes from `*head_ptr` while
 * preserving comment trivia.
 *
 * @param[in,out] head_ptr Address of trivia list head pointer.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_strip_ws_trivia(cdd_trivia_t **head_ptr) {
  cdd_trivia_t *cur = *head_ptr;
  cdd_trivia_t *prev = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (cur) {
    cdd_trivia_t *nxt = cur->next;
    if (cur->kind == TRIVIA_WHITESPACE || cur->kind == TRIVIA_NEWLINE) {
      if (prev)
        prev->next = nxt;
      else
        *head_ptr = nxt;
      C_CDD_FREE(cur);
    } else {
      prev = cur;
    }
    cur = nxt;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Replaces token span `toks[start_idx..end_idx]` inclusive with a single
 * pooled replacement string on `toks[start_idx]` and wipes the rest.
 */
cdd_c_error_t gnu_replace_token_range(cdd_cst_tree_t *tree, size_t start_idx,
                                      size_t end_idx, const char *repl) {
  const char *pooled = NULL;
  cdd_c_error_t rc;
  size_t w;
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = replace_token_with_text(tree, &tree->base_tokens->tokens[start_idx],
                               CDD_TOKEN_IDENTIFIER, pooled, strlen(pooled));
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (w = start_idx + 1; w <= end_idx; w++) {
    size_t c_idx = 0;
    cdd_cst_node_t *p_node = NULL;
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[w],
                                 tree->base_tokens->tokens[w].kind, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_opt_find_node(tree->root, &tree->base_tokens->tokens[w], &c_idx,
                           &p_node);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p_node) {
      rc = gnu_strip_ws_trivia(
          &p_node->children[c_idx].val.token->leading_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (w < end_idx) {
        rc = gnu_strip_ws_trivia(
            &p_node->children[c_idx].val.token->trailing_trivia);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[s..e_excl)` is a compile-time constant expression and
 * optionally evaluates simple integer constants.
 *
 * @param[in] tree CST tree.
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_const Receives 1 if compile-time constant, 0 otherwise.
 * @param[out] out_val Receives integer constant value when evaluable.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_eval_const_arg(cdd_cst_tree_t *tree,
                                        struct gnu_standardizer_ctx_t *gctx,
                                        cdd_token_t *toks, size_t s,
                                        size_t e_excl, int *out_is_const,
                                        long *out_val) {
  size_t k;
  int any = 0;
  long val = 0;
  int sign = 1;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_const = 0;
  *out_val = 0;
  if (s >= e_excl)
    return CDD_C_SUCCESS;

  for (k = s; k < e_excl; k++) {
    cdd_token_t *t = &toks[k];
    if (t->length == 0)
      continue;
    any = 1;
    if (t->kind == CDD_TOKEN_NUMBER) {
      char nb[64];
      size_t nl = t->length < 63 ? t->length : 63;
      memcpy(nb, t->start, nl);
      nb[nl] = '\0';
      if (nl >= 3 && nb[0] == '0' && (nb[1] == 'x' || nb[1] == 'X'))
        val = sign * strtol(nb + 2, NULL, 16);
      else if (nl >= 3 && nb[0] == '0' && (nb[1] == 'b' || nb[1] == 'B'))
        val = sign * strtol(nb + 2, NULL, 2);
      else
        val = sign * strtol(nb, NULL, 10);
      sign = 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_CHAR || t->kind == CDD_TOKEN_STRING) {
      val = 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_MINUS) {
      sign = -sign;
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_RPAREN ||
        t->kind == CDD_TOKEN_PLUS || t->kind == CDD_TOKEN_STAR ||
        t->kind == CDD_TOKEN_SLASH || t->kind == CDD_TOKEN_TILDE ||
        (t->kind == CDD_TOKEN_OTHER && t->length == 1 && t->start[0] == '!')) {
      if (t->kind == CDD_TOKEN_OTHER)
        val = !val;
      continue;
    }
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "sizeof", 6) == 0) {
      int d = 0;
      val = 4;
      k++;
      while (k < e_excl) {
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          d++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN) {
          d--;
          if (d <= 0)
            break;
        }
        k++;
      }
      continue;
    }
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length < 128 && gctx &&
        gctx->sem_env) {
      char nm[128];
      cdd_cst_scope_t *sc = gctx->sem_env->global_scope;
      cdd_cst_symbol_t *sym = NULL;
      size_t cidx = 0;
      cdd_cst_node_t *owner = NULL;
      memcpy(nm, t->start, t->length);
      nm[t->length] = '\0';
      rc = gnu_opt_find_node(tree->root, t, &cidx, &owner);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (owner) {
        rc = gnu_opt_scope_for_node(gctx->sem_env, owner, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = gnu_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sym && sym->has_enum_value) {
        val = sign * sym->enum_value;
        sign = 1;
        continue;
      }
      *out_is_const = 0;
      return CDD_C_SUCCESS;
    }
    *out_is_const = 0;
    return CDD_C_SUCCESS;
  }

  *out_is_const = any;
  *out_val = val;
  return CDD_C_SUCCESS;
}

/**
 * @brief Table entry describing a single self-contained C89/MSVC builtin shim.
 */
struct gnu_shim_def_entry_t {
  uint64_t flag;    /**< Exact `GNU_SHIM_*` bit flag */
  const char *code; /**< Guarded self-contained helper source fragment */
};

/**
 * @brief Prepends only the exact width variants of portable builtin/intrinsic
 * C89/MSVC helper definitions referenced in `tree` based on `shim_mask`
 * (preventing OpenWatcom `W202` and MSVC `C4505` unused-function warnings and
 * avoiding raw `__attribute__` or `__extension__` in preprocessor branches).
 *
 * @param[in,out] tree CST tree.
 * @param[in] shim_mask 64-bit mask of `GNU_SHIM_*` flags.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_inject_builtin_shims(cdd_cst_tree_t *tree,
                                              uint64_t shim_mask) {
  static const struct gnu_shim_def_entry_t k_shims[] = {
      {GNU_SHIM_ASM_BARRIER,
       "#ifndef CDD_BI_SHIM_BARRIER\n#define CDD_BI_SHIM_BARRIER\n"
       "#ifdef _MSC_VER\nvoid _ReadWriteBarrier(void);\n"
       "#pragma intrinsic(_ReadWriteBarrier)\n#else\n"
       "#define _ReadWriteBarrier() ((void)0)\n#endif\n#endif\n"},
      {GNU_SHIM_ASM_PAUSE,
       "#ifndef CDD_BI_SHIM_PAUSE\n#define CDD_BI_SHIM_PAUSE\n"
       "#ifdef _MSC_VER\nvoid _mm_pause(void);\n#else\n"
       "#define _mm_pause() ((void)0)\n#endif\n#endif\n"},
      {GNU_SHIM_ASM_RDTSC,
       "#ifndef CDD_BI_SHIM_RDTSC\n#define CDD_BI_SHIM_RDTSC\n"
       "#ifdef _MSC_VER\nunsigned __int64 __rdtsc(void);\n"
       "#pragma intrinsic(__rdtsc)\n#endif\n#endif\n"},
      {GNU_SHIM_ASM_CPUID,
       "#ifndef CDD_BI_SHIM_CPUID\n#define CDD_BI_SHIM_CPUID\n"
       "#ifdef _MSC_VER\nvoid __cpuid(int[4], int);\n"
       "#pragma intrinsic(__cpuid)\n#endif\n#endif\n"},
      {GNU_SHIM_TRAP_MSVC,
       "#ifndef CDD_BI_SHIM_TRAP\n#define CDD_BI_SHIM_TRAP\n"
       "#ifdef _MSC_VER\nvoid __cdecl __debugbreak(void);\n#endif\n#endif\n"},
      {GNU_SHIM_CLZ,
       "#ifndef CDD_BI_SHIM_CLZ32\n#define CDD_BI_SHIM_CLZ32\n"
       "static CDD_BI_INLINE int __cdd_builtin_clz(unsigned int x) {\n"
       "  int n = 0;\n  if (x == 0) return 32;\n"
       "  while ((x & 0x80000000U) == 0) { n++; x <<= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_CLZL,
       "#ifndef CDD_BI_SHIM_CLZL\n#define CDD_BI_SHIM_CLZL\n"
       "static CDD_BI_INLINE int __cdd_builtin_clzl(unsigned long x) {\n"
       "  int bits = (int)(sizeof(unsigned long) * 8U);\n"
       "  int n = 0;\n"
       "  unsigned long msb = ((unsigned long)1UL) << (bits - 1);\n"
       "  if (x == 0) return bits;\n"
       "  while ((x & msb) == 0) { n++; x <<= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_CLZLL,
       "#ifndef CDD_BI_SHIM_CLZLL\n#define CDD_BI_SHIM_CLZLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_clzll(cdd_bi_u64_t x) {\n"
       "  int n = 0;\n  if (x == 0) return 64;\n"
       "  while ((x & (((cdd_bi_u64_t)1) << 63)) == 0) { n++; x <<= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_CTZ,
       "#ifndef CDD_BI_SHIM_CTZ32\n#define CDD_BI_SHIM_CTZ32\n"
       "static CDD_BI_INLINE int __cdd_builtin_ctz(unsigned int x) {\n"
       "  int n = 0;\n  if (x == 0) return 32;\n"
       "  while ((x & 1U) == 0) { n++; x >>= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_CTZL,
       "#ifndef CDD_BI_SHIM_CTZL\n#define CDD_BI_SHIM_CTZL\n"
       "static CDD_BI_INLINE int __cdd_builtin_ctzl(unsigned long x) {\n"
       "  int n = 0;\n"
       "  if (x == 0) return (int)(sizeof(unsigned long) * 8U);\n"
       "  while ((x & 1UL) == 0) { n++; x >>= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_CTZLL,
       "#ifndef CDD_BI_SHIM_CTZLL\n#define CDD_BI_SHIM_CTZLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_ctzll(cdd_bi_u64_t x) {\n"
       "  int n = 0;\n  if (x == 0) return 64;\n"
       "  while ((x & 1U) == 0) { n++; x >>= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_FFS, "#ifndef CDD_BI_SHIM_FFS32\n#define CDD_BI_SHIM_FFS32\n"
                     "static CDD_BI_INLINE int __cdd_builtin_ffs(int x) {\n"
                     "  unsigned int ux = (unsigned int)x;\n  int n = 1;\n"
                     "  if (ux == 0) return 0;\n"
                     "  while ((ux & 1U) == 0) { n++; ux >>= 1; }\n"
                     "  return n;\n}\n#endif\n"},
      {GNU_SHIM_FFSL, "#ifndef CDD_BI_SHIM_FFSL\n#define CDD_BI_SHIM_FFSL\n"
                      "static CDD_BI_INLINE int __cdd_builtin_ffsl(long x) {\n"
                      "  unsigned long ux = (unsigned long)x;\n  int n = 1;\n"
                      "  if (ux == 0) return 0;\n"
                      "  while ((ux & 1UL) == 0) { n++; ux >>= 1; }\n"
                      "  return n;\n}\n#endif\n"},
      {GNU_SHIM_FFSLL,
       "#ifndef CDD_BI_SHIM_FFSLL\n#define CDD_BI_SHIM_FFSLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_ffsll(cdd_bi_i64_t x) {\n"
       "  cdd_bi_u64_t ux = (cdd_bi_u64_t)x;\n  int n = 1;\n"
       "  if (ux == 0) return 0;\n"
       "  while ((ux & 1U) == 0) { n++; ux >>= 1; }\n"
       "  return n;\n}\n#endif\n"},
      {GNU_SHIM_POPCOUNT,
       "#ifndef CDD_BI_SHIM_POP32\n#define CDD_BI_SHIM_POP32\n"
       "static CDD_BI_INLINE int __cdd_builtin_popcount(unsigned int x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1U); c++; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_POPCOUNTL,
       "#ifndef CDD_BI_SHIM_POPL\n#define CDD_BI_SHIM_POPL\n"
       "static CDD_BI_INLINE int __cdd_builtin_popcountl(unsigned long x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1UL); c++; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_POPCOUNTLL,
       "#ifndef CDD_BI_SHIM_POPLL\n#define CDD_BI_SHIM_POPLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_popcountll(cdd_bi_u64_t x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1U); c++; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_PARITY,
       "#ifndef CDD_BI_SHIM_PAR32\n#define CDD_BI_SHIM_PAR32\n"
       "static CDD_BI_INLINE int __cdd_builtin_parity(unsigned int x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1U); c ^= 1; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_PARITYL,
       "#ifndef CDD_BI_SHIM_PARL\n#define CDD_BI_SHIM_PARL\n"
       "static CDD_BI_INLINE int __cdd_builtin_parityl(unsigned long x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1UL); c ^= 1; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_PARITYLL,
       "#ifndef CDD_BI_SHIM_PARLL\n#define CDD_BI_SHIM_PARLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_parityll(cdd_bi_u64_t x) {\n"
       "  int c = 0;\n  while (x) { x &= (x - 1U); c ^= 1; }\n  return c;\n}\n"
       "#endif\n"},
      {GNU_SHIM_BSWAP16,
       "#ifndef CDD_BI_SHIM_BSWAP16\n#define CDD_BI_SHIM_BSWAP16\n"
       "static CDD_BI_INLINE unsigned short __cdd_builtin_bswap16("
       "unsigned short x) {\n"
       "  return (unsigned short)((x << 8) | (x >> 8));\n}\n#endif\n"},
      {GNU_SHIM_BSWAP32,
       "#ifndef CDD_BI_SHIM_BSWAP32\n#define CDD_BI_SHIM_BSWAP32\n"
       "static CDD_BI_INLINE unsigned int __cdd_builtin_bswap32("
       "unsigned int x) {\n"
       "  return ((x & 0x000000FFU) << 24) | ((x & 0x0000FF00U) << 8) |\n"
       "         ((x & 0x00FF0000U) >> 8) | ((x & 0xFF000000U) >> 24);\n}\n"
       "#endif\n"},
      {GNU_SHIM_BSWAP64,
       "#ifndef CDD_BI_SHIM_BSWAP64\n#define CDD_BI_SHIM_BSWAP64\n"
       "static CDD_BI_INLINE cdd_bi_u64_t __cdd_builtin_bswap64("
       "cdd_bi_u64_t x) {\n"
       "  return ((x & 0xFFU) << 56) | (((x >> 8) & 0xFFU) << 48) |\n"
       "         (((x >> 16) & 0xFFU) << 40) | (((x >> 24) & 0xFFU) << 32) |\n"
       "         (((x >> 32) & 0xFFU) << 24) | (((x >> 40) & 0xFFU) << 16) |\n"
       "         (((x >> 48) & 0xFFU) << 8) | ((x >> 56) & 0xFFU);\n}\n"
       "#endif\n"},
      {GNU_SHIM_SADD_OVF,
       "#ifndef CDD_BI_SHIM_SADD\n#define CDD_BI_SHIM_SADD\n"
       "static CDD_BI_INLINE int __cdd_builtin_sadd_overflow("
       "int a, int b, int *r) {\n"
       "  unsigned int ua = (unsigned int)a, ub = (unsigned int)b;\n"
       "  unsigned int ur = ua + ub;\n  *r = (int)ur;\n"
       "  return (((ua ^ ur) & (ub ^ ur)) >> 31) != 0;\n}\n#endif\n"},
      {GNU_SHIM_UADD_OVF,
       "#ifndef CDD_BI_SHIM_UADD\n#define CDD_BI_SHIM_UADD\n"
       "static CDD_BI_INLINE int __cdd_builtin_uadd_overflow("
       "unsigned int a, unsigned int b, unsigned int *r) {\n"
       "  *r = a + b;\n  return *r < a;\n}\n#endif\n"},
      {GNU_SHIM_SADDL_OVF,
       "#ifndef CDD_BI_SHIM_SADDL\n#define CDD_BI_SHIM_SADDL\n"
       "static CDD_BI_INLINE int __cdd_builtin_saddl_overflow("
       "long a, long b, long *r) {\n"
       "  unsigned long ua = (unsigned long)a, ub = (unsigned long)b;\n"
       "  unsigned long ur = ua + ub;\n  *r = (long)ur;\n"
       "  return (((ua ^ ur) & (ub ^ ur)) >> (sizeof(long) * 8 - 1)) != 0;\n"
       "}\n#endif\n"},
      {GNU_SHIM_UADDL_OVF,
       "#ifndef CDD_BI_SHIM_UADDL\n#define CDD_BI_SHIM_UADDL\n"
       "static CDD_BI_INLINE int __cdd_builtin_uaddl_overflow("
       "unsigned long a, unsigned long b, unsigned long *r) {\n"
       "  *r = a + b;\n  return *r < a;\n}\n#endif\n"},
      {GNU_SHIM_SADDLL_OVF,
       "#ifndef CDD_BI_SHIM_SADDLL\n#define CDD_BI_SHIM_SADDLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_saddll_overflow("
       "cdd_bi_i64_t a, cdd_bi_i64_t b, cdd_bi_i64_t *r) {\n"
       "  cdd_bi_u64_t ua = (cdd_bi_u64_t)a, ub = (cdd_bi_u64_t)b;\n"
       "  cdd_bi_u64_t ur = ua + ub;\n  *r = (cdd_bi_i64_t)ur;\n"
       "  return (((ua ^ ur) & (ub ^ ur)) >> 63) != 0;\n}\n#endif\n"},
      {GNU_SHIM_UADDLL_OVF,
       "#ifndef CDD_BI_SHIM_UADDLL\n#define CDD_BI_SHIM_UADDLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_uaddll_overflow("
       "cdd_bi_u64_t a, cdd_bi_u64_t b, cdd_bi_u64_t *r) {\n"
       "  *r = a + b;\n  return *r < a;\n}\n#endif\n"},
      {GNU_SHIM_SSUB_OVF,
       "#ifndef CDD_BI_SHIM_SSUB\n#define CDD_BI_SHIM_SSUB\n"
       "static CDD_BI_INLINE int __cdd_builtin_ssub_overflow("
       "int a, int b, int *r) {\n"
       "  unsigned int ua = (unsigned int)a, ub = (unsigned int)b;\n"
       "  unsigned int ur = ua - ub;\n  *r = (int)ur;\n"
       "  return (((ua ^ ub) & (ua ^ ur)) >> 31) != 0;\n}\n#endif\n"},
      {GNU_SHIM_USUB_OVF,
       "#ifndef CDD_BI_SHIM_USUB\n#define CDD_BI_SHIM_USUB\n"
       "static CDD_BI_INLINE int __cdd_builtin_usub_overflow("
       "unsigned int a, unsigned int b, unsigned int *r) {\n"
       "  *r = a - b;\n  return a < b;\n}\n#endif\n"},
      {GNU_SHIM_SSUBL_OVF,
       "#ifndef CDD_BI_SHIM_SSUBL\n#define CDD_BI_SHIM_SSUBL\n"
       "static CDD_BI_INLINE int __cdd_builtin_ssubl_overflow("
       "long a, long b, long *r) {\n"
       "  unsigned long ua = (unsigned long)a, ub = (unsigned long)b;\n"
       "  unsigned long ur = ua - ub;\n  *r = (long)ur;\n"
       "  return (((ua ^ ub) & (ua ^ ur)) >> (sizeof(long) * 8 - 1)) != 0;\n"
       "}\n#endif\n"},
      {GNU_SHIM_USUBL_OVF,
       "#ifndef CDD_BI_SHIM_USUBL\n#define CDD_BI_SHIM_USUBL\n"
       "static CDD_BI_INLINE int __cdd_builtin_usubl_overflow("
       "unsigned long a, unsigned long b, unsigned long *r) {\n"
       "  *r = a - b;\n  return a < b;\n}\n#endif\n"},
      {GNU_SHIM_SSUBLL_OVF,
       "#ifndef CDD_BI_SHIM_SSUBLL\n#define CDD_BI_SHIM_SSUBLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_ssubll_overflow("
       "cdd_bi_i64_t a, cdd_bi_i64_t b, cdd_bi_i64_t *r) {\n"
       "  cdd_bi_u64_t ua = (cdd_bi_u64_t)a, ub = (cdd_bi_u64_t)b;\n"
       "  cdd_bi_u64_t ur = ua - ub;\n  *r = (cdd_bi_i64_t)ur;\n"
       "  return (((ua ^ ub) & (ua ^ ur)) >> 63) != 0;\n}\n#endif\n"},
      {GNU_SHIM_USUBLL_OVF,
       "#ifndef CDD_BI_SHIM_USUBLL\n#define CDD_BI_SHIM_USUBLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_usubll_overflow("
       "cdd_bi_u64_t a, cdd_bi_u64_t b, cdd_bi_u64_t *r) {\n"
       "  *r = a - b;\n  return a < b;\n}\n#endif\n"},
      {GNU_SHIM_SMUL_OVF,
       "#ifndef CDD_BI_SHIM_SMUL\n#define CDD_BI_SHIM_SMUL\n"
       "static CDD_BI_INLINE int __cdd_builtin_smul_overflow("
       "int a, int b, int *r) {\n"
       "  cdd_bi_i64_t p = (cdd_bi_i64_t)a * (cdd_bi_i64_t)b;\n"
       "  *r = (int)p;\n  return p != (cdd_bi_i64_t)*r;\n}\n#endif\n"},
      {GNU_SHIM_UMUL_OVF,
       "#ifndef CDD_BI_SHIM_UMUL\n#define CDD_BI_SHIM_UMUL\n"
       "static CDD_BI_INLINE int __cdd_builtin_umul_overflow("
       "unsigned int a, unsigned int b, unsigned int *r) {\n"
       "  cdd_bi_u64_t p = (cdd_bi_u64_t)a * (cdd_bi_u64_t)b;\n"
       "  *r = (unsigned int)p;\n  return (p >> 32) != 0;\n}\n#endif\n"},
      {GNU_SHIM_SMULL_OVF,
       "#ifndef CDD_BI_SHIM_SMULL\n#define CDD_BI_SHIM_SMULL\n"
       "static CDD_BI_INLINE int __cdd_builtin_smull_overflow("
       "long a, long b, long *r) {\n"
       "  *r = (long)((unsigned long)a * (unsigned long)b);\n"
       "  return (a != 0 && *r / a != b);\n}\n#endif\n"},
      {GNU_SHIM_UMULL_OVF,
       "#ifndef CDD_BI_SHIM_UMULL\n#define CDD_BI_SHIM_UMULL\n"
       "static CDD_BI_INLINE int __cdd_builtin_umull_overflow("
       "unsigned long a, unsigned long b, unsigned long *r) {\n"
       "  *r = a * b;\n  return (a != 0 && *r / a != b);\n}\n#endif\n"},
      {GNU_SHIM_SMULLL_OVF,
       "#ifndef CDD_BI_SHIM_SMULLL\n#define CDD_BI_SHIM_SMULLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_smulll_overflow("
       "cdd_bi_i64_t a, cdd_bi_i64_t b, cdd_bi_i64_t *r) {\n"
       "  *r = (cdd_bi_i64_t)((cdd_bi_u64_t)a * (cdd_bi_u64_t)b);\n"
       "  return (a != 0 && *r / a != b);\n}\n#endif\n"},
      {GNU_SHIM_UMULLL_OVF,
       "#ifndef CDD_BI_SHIM_UMULLL\n#define CDD_BI_SHIM_UMULLL\n"
       "static CDD_BI_INLINE int __cdd_builtin_umulll_overflow("
       "cdd_bi_u64_t a, cdd_bi_u64_t b, cdd_bi_u64_t *r) {\n"
       "  *r = a * b;\n  return (a != 0 && *r / a != b);\n}\n#endif\n"}};
  char *hdr = NULL;
  size_t cap = 16384;
  size_t len = 0;
  size_t si;
  cdd_c_error_t rc;

  rc = gnu_malloc(cap, (void **)&hdr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  hdr[0] = '\0';

  rc = gnu_shim_append(hdr, cap, &len,
                       "#ifndef CDD_GNU_BUILTIN_SHIMS_DEFINED\n"
                       "#define CDD_GNU_BUILTIN_SHIMS_DEFINED\n"
                       "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
                       "#define CDD_BI_INLINE __inline\n"
                       "typedef __int64 cdd_bi_i64_t;\n"
                       "typedef unsigned __int64 cdd_bi_u64_t;\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = gnu_shim_append(hdr, cap, &len,
                       "#elif defined(__STDC_VERSION__) && __STDC_VERSION__ "
                       ">= 199901L\n"
                       "#define CDD_BI_INLINE inline\n"
                       "typedef long long cdd_bi_i64_t;\n"
                       "typedef unsigned long long cdd_bi_u64_t;\n"
                       "#else\n"
                       "#define CDD_BI_INLINE\n"
                       "typedef long cdd_bi_i64_t;\n"
                       "typedef unsigned long cdd_bi_u64_t;\n"
                       "#endif\n"
                       "#endif /* CDD_GNU_BUILTIN_SHIMS_DEFINED */\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (si = 0; si < sizeof(k_shims) / sizeof(k_shims[0]); si++) {
    if ((shim_mask & k_shims[si].flag) != 0) {
      rc = gnu_shim_append(hdr, cap, &len, k_shims[si].code);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = gnu_splice_snippet_at(tree, &tree->root, 0, 0, hdr);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  C_CDD_FREE(hdr);
  return rc;
}

/*
 * @brief Advances `*io_p` across horizontal spaces, tabs, and backslash-newline
 * line continuations inside a preprocessor `#define` string.
 */
cdd_c_error_t gnu_skip_def_ws(const char *s, size_t len, size_t *io_p) {
  size_t p = *io_p;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (p < len) {
    if (s[p] == ' ' || s[p] == '\t') {
      p++;
    } else if (s[p] == '\\' && p + 1 < len && s[p + 1] == '\n') {
      p += 2;
    } else if (s[p] == '\\' && p + 2 < len && s[p + 1] == '\r' &&
               s[p + 2] == '\n') {
      p += 3;
    } else {
      break;
    }
  }
  *io_p = p;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is a supported GNU `__builtin_*` identifier
 * lowered by `cdd-c` / `auto-win-msvc`.
 *
 * @param[in] tok Identifier token beginning with `"__builtin_"`.
 * @param[out] out_ok Receives 1 if supported, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
gnu_is_supported_awm_builtin(const cdd_token_t *tok, int *out_ok) {
  static const char *const k_sup[] = {"__builtin_clz",
                                      "__builtin_clzl",
                                      "__builtin_clzll",
                                      "__builtin_ctz",
                                      "__builtin_ctzl",
                                      "__builtin_ctzll",
                                      "__builtin_ffs",
                                      "__builtin_ffsl",
                                      "__builtin_ffsll",
                                      "__builtin_popcount",
                                      "__builtin_popcountl",
                                      "__builtin_popcountll",
                                      "__builtin_parity",
                                      "__builtin_parityl",
                                      "__builtin_parityll",
                                      "__builtin_bswap16",
                                      "__builtin_bswap32",
                                      "__builtin_bswap64",
                                      "__builtin_add_overflow",
                                      "__builtin_sub_overflow",
                                      "__builtin_mul_overflow",
                                      "__builtin_sadd_overflow",
                                      "__builtin_saddl_overflow",
                                      "__builtin_saddll_overflow",
                                      "__builtin_uadd_overflow",
                                      "__builtin_uaddl_overflow",
                                      "__builtin_uaddll_overflow",
                                      "__builtin_ssub_overflow",
                                      "__builtin_ssubl_overflow",
                                      "__builtin_ssubll_overflow",
                                      "__builtin_usub_overflow",
                                      "__builtin_usubl_overflow",
                                      "__builtin_usubll_overflow",
                                      "__builtin_smul_overflow",
                                      "__builtin_smull_overflow",
                                      "__builtin_smulll_overflow",
                                      "__builtin_umul_overflow",
                                      "__builtin_umull_overflow",
                                      "__builtin_umulll_overflow",
                                      "__builtin_expect",
                                      "__builtin_unreachable",
                                      "__builtin_trap",
                                      "__builtin_prefetch",
                                      "__builtin_constant_p",
                                      "__builtin_alloca",
                                      "__builtin_offsetof",
                                      "__builtin_choose_expr",
                                      "__builtin_types_compatible_p",
                                      "__builtin_memcpy",
                                      "__builtin_memset",
                                      "__builtin_memmove",
                                      "__builtin_memcmp",
                                      "__builtin_strlen",
                                      "__builtin_strcmp",
                                      "__builtin_strcpy",
                                      "__builtin_strncpy"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok = 0;
  for (k = 0; k < sizeof(k_sup) / sizeof(k_sup[0]); k++) {
    size_t sl = strlen(k_sup[k]);
    if (tok->length == sl && memcmp(tok->start, k_sup[k], sl) == 0) {
      *out_ok = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `#define <name>[()] __builtin_unreachable[()]` (including
 * `#if __GNUC__` / `#else abort` idioms such as `redis_unreachable`) to MSVC
 * `#define <name>() __assume(0)`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] idx Token index of `CDD_TOKEN_PREPROC_DEFINE`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict non-MSVC ISO C89.
 * @param[in] with_awm Non-zero when `--with-auto-win-msvc` is active.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
gnu_rewrite_define_unreachable(cdd_cst_tree_t *tree, size_t idx, int is_msvc,
                               int is_iso_c89, int with_awm) {
  cdd_token_t *tok = &tree->base_tokens->tokens[idx];
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 1;
  size_t nm_s;
  size_t nm_e;
  size_t nl;
  size_t be;
  char mname[96];
  char repl[256];
  const char *pooled = NULL;
  cdd_c_error_t rc;

  if (len < 28 || !(is_msvc || is_iso_c89 || with_awm))
    return CDD_C_SUCCESS;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p += 6;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  nm_s = p;
  while (p < len && (isalnum((unsigned char)s[p]) || s[p] == '_'))
    p++;
  nm_e = p;
  if (nm_e == nm_s)
    return CDD_C_SUCCESS;
  {
    size_t raw_nl = nm_e - nm_s;
    size_t max_nl = sizeof(mname) - 1u;
    nl = (size_t)(raw_nl < max_nl) * raw_nl +
         (size_t)(raw_nl >= max_nl) * max_nl;
  }
  memcpy(mname, s + nm_s, nl);
  mname[nl] = '\0';

  if (p < len && s[p] == '(') {
    p++;
    rc = gnu_skip_def_ws(s, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p >= len || s[p] != ')')
      return CDD_C_SUCCESS;
    p++;
  }
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  be = len;
  while (be > p && isspace((unsigned char)s[be - 1]))
    be--;
  while (be > p + 2 && s[p] == '(' && s[be - 1] == ')') {
    p++;
    be--;
  }
  if (!(((be - p) == 21 && memcmp(s + p, "__builtin_unreachable", 21) == 0) ||
        ((be - p) == 23 &&
         memcmp(s + p, "__builtin_unreachable()", 23) == 0))) {
    return CDD_C_SUCCESS;
  }

  /* Detect `#if ... __GNUC__ ...` / `#define <name> __builtin_unreachable` /
     `#else` / `#define <name> abort` */
  if ((is_msvc || with_awm) && idx > 0 && idx + 1 < tree->base_tokens->size &&
      tree->base_tokens->tokens[idx - 1].kind == CDD_TOKEN_PREPROC_IFDEF &&
      tree->base_tokens->tokens[idx + 1].kind == CDD_TOKEN_PREPROC_ELSE) {
    const cdd_token_t *ift = &tree->base_tokens->tokens[idx - 1];
    char if_b[256];
    size_t max_ifl = sizeof(if_b) - 1u;
    size_t if_l = (size_t)(ift->length < max_ifl) * ift->length +
                  (size_t)(ift->length >= max_ifl) * max_ifl;
    memcpy(if_b, ift->start, if_l);
    if_b[if_l] = '\0';
    if ((strstr(if_b, "__GNUC__") != NULL ||
         strstr(if_b, "__clang__") != NULL) &&
        strstr(if_b, "_MSC_VER") == NULL) {
      CDD_SNPRINTF(repl, sizeof(repl),
                   "#elif defined(_MSC_VER)\n#define %s() __assume(0)\n#else",
                   mname);
      rc = cdd_pool_string_safe(tree, repl, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[idx + 1],
                                   CDD_TOKEN_PREPROC_ELSE, pooled,
                                   strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_msvc)
        return CDD_C_SUCCESS;
    }
  }

  if (is_msvc) {
    CDD_SNPRINTF(repl, sizeof(repl), "#define %s() __assume(0)", mname);
  } else if (is_iso_c89) {
    CDD_SNPRINTF(repl, sizeof(repl), "#define %s() ((void)0)", mname);
  } else {
    return CDD_C_SUCCESS;
  }
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                 strlen(pooled));
}

/**
 * @brief Appends `|| defined(_MSC_VER)` under `--with-auto-win-msvc` to
 * `#if defined(__clang__) || defined(__GNUC__)` guards wrapping supported
 * `__builtin_*` intrinsics (`valkey/src/intrinsics.h:7-19`).
 *
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
gnu_widen_awm_builtin_if_guards(cdd_cst_tree_t *tree) {
  size_t i;
  size_t total = tree->base_tokens->size;
  cdd_c_error_t rc;

  for (i = 0; i < total; i++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[i];
    int is_elif;
    char raw[384];
    size_t kw_pos = 1;
    size_t cond_s;
    size_t cond_e;
    size_t k;
    int pp_d = 0;
    int branch_active = 1;
    int saw_sup_bi = 0;
    int bad_branch = 0;

    if (tk->kind != CDD_TOKEN_PREPROC_IFDEF &&
        tk->kind != CDD_TOKEN_PREPROC_ELIF)
      continue;
    if (tk->length >= sizeof(raw) || tk->length < 10)
      continue;
    is_elif = (tk->kind == CDD_TOKEN_PREPROC_ELIF);
    memcpy(raw, tk->start, tk->length);
    raw[tk->length] = '\0';
    if (strstr(raw, "_MSC_VER") != NULL || strstr(raw, "__ELF__") != NULL ||
        strstr(raw, "__SIZEOF_INT128__") != NULL || strstr(raw, "!") != NULL ||
        (strstr(raw, "__GNUC__") == NULL && strstr(raw, "__clang__") == NULL)) {
      continue;
    }

    while (raw[kw_pos] == ' ' || raw[kw_pos] == '\t')
      kw_pos++;
    if (!is_elif && raw[kw_pos + 2] == 'd')
      continue;
    kw_pos += is_elif ? 4u : 2u;
    while (raw[kw_pos] == ' ' || raw[kw_pos] == '\t')
      kw_pos++;
    cond_s = kw_pos;
    cond_e = tk->length;
    /* Strip trailing line/block comment or newline from condition */
    {
      const char *cmt1 = strstr(raw + cond_s, "//");
      const char *cmt2 = strstr(raw + cond_s, "/*");
      if (cmt1)
        cond_e = (size_t)(cmt1 - raw);
      if (cmt2 && (size_t)(cmt2 - raw) < cond_e)
        cond_e = (size_t)(cmt2 - raw);
    }
    while (cond_e > cond_s && isspace((unsigned char)raw[cond_e - 1]))
      cond_e--;
    if (cond_e <= cond_s || strchr(raw + cond_s, '\\') != NULL)
      continue;

    for (k = i + 1; k < total; k++) {
      const cdd_token_t *bt = &tree->base_tokens->tokens[k];
      if (bt->kind == CDD_TOKEN_PREPROC_IFDEF ||
          bt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        pp_d++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_PREPROC_ENDIF) {
        if (pp_d == 0)
          break;
        pp_d--;
        continue;
      }
      if (pp_d == 0 && (bt->kind == CDD_TOKEN_PREPROC_ELIF ||
                        bt->kind == CDD_TOKEN_PREPROC_ELSE)) {
        branch_active = 0;
        if (bt->kind == CDD_TOKEN_PREPROC_ELIF) {
          char eb[384];
          size_t max_ebl = sizeof(eb) - 1u;
          size_t ebl = (size_t)(bt->length < max_ebl) * bt->length +
                       (size_t)(bt->length >= max_ebl) * max_ebl;
          memcpy(eb, bt->start, ebl);
          eb[ebl] = '\0';
          if (strstr(eb, "_MSC_VER") != NULL) {
            bad_branch = 1;
            break;
          }
        }
        continue;
      }
      if (!branch_active)
        continue;
      if (bt->kind == CDD_TOKEN_PREPROC_INCLUDE ||
          bt->kind == CDD_TOKEN_PREPROC_DEFINE) {
        bad_branch = 1;
        break;
      }
      if (bt->kind == CDD_TOKEN_IDENTIFIER) {
        if ((bt->length == 3 && memcmp(bt->start, "asm", 3) == 0) ||
            (bt->length == 5 && memcmp(bt->start, "__asm", 5) == 0) ||
            (bt->length == 7 && memcmp(bt->start, "__asm__", 7) == 0)) {
          bad_branch = 1;
          break;
        }
        if (bt->length > 10 && memcmp(bt->start, "__builtin_", 10) == 0) {
          int sup = 0;
          rc = gnu_is_supported_awm_builtin(bt, &sup);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!sup) {
            bad_branch = 1;
            break;
          }
          saw_sup_bi = 1;
        }
      }
    }

    if (saw_sup_bi && !bad_branch) {
      char rebuilt[512];
      const char *pooled = NULL;
      CDD_SNPRINTF(rebuilt, sizeof(rebuilt), "#%s (%.*s) || defined(_MSC_VER)",
                   is_elif ? "elif" : "if", (int)(cond_e - cond_s),
                   raw + cond_s);
      rc = cdd_pool_string_safe(tree, rebuilt, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, tk, tk->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers GNU `__builtin_*` intrinsics in a CST tree with semantic
 * context and injects portable C89/MSVC inline helper definitions on demand.
 */
cdd_c_error_t
gnu_standardize_builtins_ctx(cdd_cst_tree_t *tree,
                             struct gnu_standardizer_ctx_t *gctx) {
  /** @brief Mapping entry from GCC builtin identifier to portable helper. */
  static const struct {
    const char *src; /**< GCC builtin identifier */
    const char *dst; /**< Portable CDD helper identifier */
    uint64_t flag;   /**< Exact `GNU_SHIM_*` bit flag */
  } k_simple_map[] = {
      {"__builtin_clz", "__cdd_builtin_clz", GNU_SHIM_CLZ},
      {"__builtin_clzl", "__cdd_builtin_clzl", GNU_SHIM_CLZL},
      {"__builtin_clzll", "__cdd_builtin_clzll", GNU_SHIM_CLZLL},
      {"__builtin_ctz", "__cdd_builtin_ctz", GNU_SHIM_CTZ},
      {"__builtin_ctzl", "__cdd_builtin_ctzl", GNU_SHIM_CTZL},
      {"__builtin_ctzll", "__cdd_builtin_ctzll", GNU_SHIM_CTZLL},
      {"__builtin_ffs", "__cdd_builtin_ffs", GNU_SHIM_FFS},
      {"__builtin_ffsl", "__cdd_builtin_ffsl", GNU_SHIM_FFSL},
      {"__builtin_ffsll", "__cdd_builtin_ffsll", GNU_SHIM_FFSLL},
      {"__builtin_popcount", "__cdd_builtin_popcount", GNU_SHIM_POPCOUNT},
      {"__builtin_popcountl", "__cdd_builtin_popcountl", GNU_SHIM_POPCOUNTL},
      {"__builtin_popcountll", "__cdd_builtin_popcountll", GNU_SHIM_POPCOUNTLL},
      {"__builtin_parity", "__cdd_builtin_parity", GNU_SHIM_PARITY},
      {"__builtin_parityl", "__cdd_builtin_parityl", GNU_SHIM_PARITYL},
      {"__builtin_parityll", "__cdd_builtin_parityll", GNU_SHIM_PARITYLL},
      {"__builtin_bswap16", "__cdd_builtin_bswap16", GNU_SHIM_BSWAP16},
      {"__builtin_bswap32", "__cdd_builtin_bswap32", GNU_SHIM_BSWAP32},
      {"__builtin_bswap64", "__cdd_builtin_bswap64", GNU_SHIM_BSWAP64},
      {"__builtin_sadd_overflow", "__cdd_builtin_sadd_overflow",
       GNU_SHIM_SADD_OVF},
      {"__builtin_saddl_overflow", "__cdd_builtin_saddl_overflow",
       GNU_SHIM_SADDL_OVF},
      {"__builtin_saddll_overflow", "__cdd_builtin_saddll_overflow",
       GNU_SHIM_SADDLL_OVF},
      {"__builtin_uadd_overflow", "__cdd_builtin_uadd_overflow",
       GNU_SHIM_UADD_OVF},
      {"__builtin_uaddl_overflow", "__cdd_builtin_uaddl_overflow",
       GNU_SHIM_UADDL_OVF},
      {"__builtin_uaddll_overflow", "__cdd_builtin_uaddll_overflow",
       GNU_SHIM_UADDLL_OVF},
      {"__builtin_ssub_overflow", "__cdd_builtin_ssub_overflow",
       GNU_SHIM_SSUB_OVF},
      {"__builtin_ssubl_overflow", "__cdd_builtin_ssubl_overflow",
       GNU_SHIM_SSUBL_OVF},
      {"__builtin_ssubll_overflow", "__cdd_builtin_ssubll_overflow",
       GNU_SHIM_SSUBLL_OVF},
      {"__builtin_usub_overflow", "__cdd_builtin_usub_overflow",
       GNU_SHIM_USUB_OVF},
      {"__builtin_usubl_overflow", "__cdd_builtin_usubl_overflow",
       GNU_SHIM_USUBL_OVF},
      {"__builtin_usubll_overflow", "__cdd_builtin_usubll_overflow",
       GNU_SHIM_USUBLL_OVF},
      {"__builtin_smul_overflow", "__cdd_builtin_smul_overflow",
       GNU_SHIM_SMUL_OVF},
      {"__builtin_smull_overflow", "__cdd_builtin_smull_overflow",
       GNU_SHIM_SMULL_OVF},
      {"__builtin_smulll_overflow", "__cdd_builtin_smulll_overflow",
       GNU_SHIM_SMULLL_OVF},
      {"__builtin_umul_overflow", "__cdd_builtin_umul_overflow",
       GNU_SHIM_UMUL_OVF},
      {"__builtin_umull_overflow", "__cdd_builtin_umull_overflow",
       GNU_SHIM_UMULL_OVF},
      {"__builtin_umulll_overflow", "__cdd_builtin_umulll_overflow",
       GNU_SHIM_UMULLL_OVF},
      {"__builtin_memcpy", "memcpy", 0},
      {"__builtin_memset", "memset", 0},
      {"__builtin_memmove", "memmove", 0},
      {"__builtin_memcmp", "memcmp", 0},
      {"__builtin_strlen", "strlen", 0},
      {"__builtin_strcmp", "strcmp", 0},
      {"__builtin_strcpy", "strcpy", 0},
      {"__builtin_strncpy", "strncpy", 0}};
  size_t i;
  int is_msvc = 0;
  int is_iso_c89 = 0;
  int with_awm = 0;
  uint64_t local_mask = gctx ? gctx->builtin_shim_mask : 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!tree || !tree->base_tokens)
    return CDD_C_SUCCESS;
  if (gctx && gctx->config) {
    rc = gnu_is_msvc_target(gctx->config, &is_msvc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_is_strict_iso_c89(gctx->config, &is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
    with_awm = (gctx->config->with_auto_win_msvc != 0);
  }

  if (with_awm) {
    rc = gnu_widen_awm_builtin_if_guards(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    size_t m;
    int matched_simple = 0;

    if (tok->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = gnu_rewrite_define_unreachable(tree, i, is_msvc, is_iso_c89,
                                          with_awm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (tok->kind != CDD_TOKEN_IDENTIFIER || tok->length <= 10 ||
        memcmp(tok->start, "__builtin_", 10) != 0) {
      continue;
    }

    for (m = 0; m < sizeof(k_simple_map) / sizeof(k_simple_map[0]); m++) {
      size_t sl = strlen(k_simple_map[m].src);
      if (tok->length == sl &&
          memcmp(tok->start, k_simple_map[m].src, sl) == 0) {
        size_t chosen_m = m;
        if (is_msvc && (k_simple_map[m].flag & GNU_SHIM_BITOPS_L_MASK) != 0 &&
            i + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t rp_l = 0;
          size_t commas_l[8];
          size_t nc_l = 0;
          int found_l = 0;
          rc = gnu_parse_call_args(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i + 1, &rp_l,
                                   commas_l, &nc_l, &found_l);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (found_l && nc_l == 0 && rp_l > i + 2) {
            size_t cidx = 0;
            cdd_cst_node_t *owner = NULL;
            char pt[128];
            int is_tn = 0;
            int ev_ok = 0;
            pt[0] = '\0';
            rc = gnu_opt_find_node(tree->root, tok, &cidx, &owner);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (owner) {
              rc = gnu_opt_eval_type_scoped(
                  gctx, owner, &tree->base_tokens->tokens[i + 2],
                  rp_l - (i + 2), CDD_CST_TYPE_MODE_RVALUE, pt, sizeof(pt),
                  &is_tn, &ev_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (ev_ok &&
                (strstr(pt, "long long") != NULL || strstr(pt, "64") != NULL ||
                 strstr(pt, "size_t") != NULL ||
                 strstr(pt, "ptrdiff_t") != NULL ||
                 strstr(pt, "intptr_t") != NULL ||
                 strstr(pt, "off_t") != NULL)) {
              chosen_m = m + 1;
            }
          }
        }
        local_mask |= k_simple_map[chosen_m].flag;
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     k_simple_map[chosen_m].dst,
                                     strlen(k_simple_map[chosen_m].dst));
        if (rc != CDD_C_SUCCESS)
          return rc;
        matched_simple = 1;
        break;
      }
    }
    if (matched_simple)
      continue;

    if (tok->length == 16 && memcmp(tok->start, "__builtin_alloca", 16) == 0) {
      const char *afn = is_msvc ? "_alloca" : "alloca";
      rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, afn,
                                   strlen(afn));
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (i + 1 >= tree->base_tokens->size ||
        tree->base_tokens->tokens[i + 1].kind != CDD_TOKEN_LPAREN) {
      continue;
    }

    {
      size_t lp = i + 1;
      size_t rp = 0;
      size_t commas[8];
      size_t nc = 0;
      int found = 0;

      rc = gnu_parse_call_args(tree->base_tokens->tokens,
                               tree->base_tokens->size, lp, &rp, commas, &nc,
                               &found);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!found)
        continue;

      /* Generic __builtin_{add,sub,mul}_overflow(a, b, res_ptr) */
      if ((tok->length == 22 &&
           memcmp(tok->start, "__builtin_add_overflow", 22) == 0) ||
          (tok->length == 22 &&
           memcmp(tok->start, "__builtin_sub_overflow", 22) == 0) ||
          (tok->length == 22 &&
           memcmp(tok->start, "__builtin_mul_overflow", 22) == 0)) {
        const char *op = "add";
        size_t op_base = 18;
        int is_uns = 0;
        int width_idx = 0;
        char target_fn[64];
        const char *pooled_fn = NULL;

        if (memcmp(tok->start + 10, "sub", 3) == 0) {
          op = "sub";
          op_base = 24;
        } else if (memcmp(tok->start + 10, "mul", 3) == 0) {
          op = "mul";
          op_base = 30;
        }
        if (nc == 2 && rp > commas[1] + 1) {
          size_t cidx = 0;
          cdd_cst_node_t *owner = NULL;
          char pt[128];
          int is_tn = 0;
          int ev_ok = 0;
          rc = gnu_opt_find_node(tree->root, tok, &cidx, &owner);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (owner) {
            rc = gnu_opt_eval_type_scoped(
                gctx, owner, &tree->base_tokens->tokens[commas[1] + 1],
                rp - (commas[1] + 1), CDD_CST_TYPE_MODE_RVALUE, pt, sizeof(pt),
                &is_tn, &ev_ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (ev_ok) {
            if (strstr(pt, "unsigned") != NULL || strstr(pt, "uint") != NULL ||
                strstr(pt, "size_t") != NULL) {
              is_uns = 1;
            }
            if (strstr(pt, "long long") != NULL || strstr(pt, "64") != NULL)
              width_idx = 2;
            else if (strstr(pt, "long") != NULL || strstr(pt, "size_t") != NULL)
              width_idx = 1;
          }
        }
        local_mask |= (((uint64_t)1u) << (op_base + (size_t)(is_uns ? 3 : 0) +
                                          (size_t)width_idx));
        CDD_SNPRINTF(target_fn, sizeof(target_fn),
                     "__cdd_builtin_%c%s%s_overflow", is_uns ? 'u' : 's', op,
                     width_idx == 2 ? "ll" : (width_idx == 1 ? "l" : ""));
        rc = cdd_pool_string_safe(tree, target_fn, &pooled_fn);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, pooled_fn,
                                     strlen(pooled_fn));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }

      if (tok->length == 21 &&
          memcmp(tok->start, "__builtin_unreachable", 21) == 0) {
        rc = gnu_replace_token_range(tree, i, rp,
                                     is_msvc ? "__assume(0)" : "((void)0)");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 14 && memcmp(tok->start, "__builtin_trap", 14) == 0) {
        if (is_msvc)
          local_mask |= GNU_SHIM_TRAP_MSVC;
        rc = gnu_replace_token_range(tree, i, rp,
                                     is_msvc ? "__debugbreak()" : "abort()");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 18 &&
          memcmp(tok->start, "__builtin_prefetch", 18) == 0) {
        char addr_buf[256];
        char repl[300];
        size_t a0_end = (nc >= 1) ? commas[0] : rp;
        rc = gnu_slice_text(tree->base_tokens->tokens, lp + 1, a0_end, addr_buf,
                            sizeof(addr_buf));
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(repl, sizeof(repl), "((void)(%s))",
                     addr_buf[0] != '\0' ? addr_buf : "0");
        rc = gnu_replace_token_range(tree, i, rp, repl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 20 &&
          memcmp(tok->start, "__builtin_constant_p", 20) == 0) {
        int is_c = 0;
        long cv = 0;
        rc = gnu_eval_const_arg(tree, gctx, tree->base_tokens->tokens, lp + 1,
                                rp, &is_c, &cv);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_replace_token_range(tree, i, rp, is_c ? "1" : "0");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 22 &&
          memcmp(tok->start, "__builtin_cpu_supports", 22) == 0) {
        rc = gnu_replace_token_range(tree, i, rp, "0");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 21 &&
          memcmp(tok->start, "__builtin_choose_expr", 21) == 0 && nc == 2) {
        int is_c = 0;
        long cv = 0;
        char e1[256];
        char e2[256];
        char cexpr[128];
        char repl[768];
        rc = gnu_eval_const_arg(tree, gctx, tree->base_tokens->tokens, lp + 1,
                                commas[0], &is_c, &cv);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_slice_text(tree->base_tokens->tokens, commas[0] + 1, commas[1],
                            e1, sizeof(e1));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_slice_text(tree->base_tokens->tokens, commas[1] + 1, rp, e2,
                            sizeof(e2));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_c) {
          CDD_SNPRINTF(repl, sizeof(repl), "(%s)", cv ? e1 : e2);
        } else {
          rc = gnu_slice_text(tree->base_tokens->tokens, lp + 1, commas[0],
                              cexpr, sizeof(cexpr));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl, sizeof(repl), "((%s) ? (%s) : (%s))", cexpr, e1,
                       e2);
        }
        rc = gnu_replace_token_range(tree, i, rp, repl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 28 &&
          memcmp(tok->start, "__builtin_types_compatible_p", 28) == 0 &&
          nc == 1) {
        size_t cidx = 0;
        cdd_cst_node_t *owner = NULL;
        char t1[128];
        char t2[128];
        int tn1 = 0;
        int tn2 = 0;
        int ok1 = 0;
        int ok2 = 0;
        int compat = 0;
        t1[0] = '\0';
        t2[0] = '\0';
        rc = gnu_opt_find_node(tree->root, tok, &cidx, &owner);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (owner) {
          rc = gnu_opt_eval_type_scoped(
              gctx, owner, &tree->base_tokens->tokens[lp + 1],
              commas[0] - (lp + 1), CDD_CST_TYPE_MODE_UNQUAL, t1, sizeof(t1),
              &tn1, &ok1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (ok1) {
            rc = gnu_opt_eval_type_scoped(
                gctx, owner, &tree->base_tokens->tokens[commas[0] + 1],
                rp - (commas[0] + 1), CDD_CST_TYPE_MODE_UNQUAL, t2, sizeof(t2),
                &tn2, &ok2);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (ok1 && ok2) {
            if (gctx && gctx->sem_env) {
              cdd_cst_symbol_t *s1 = NULL;
              cdd_cst_symbol_t *s2 = NULL;
              rc = gnu_opt_scope_lookup(gctx->sem_env->global_scope, t1,
                                        CDD_CST_SYMBOL_TYPEDEF, &s1);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (s1 && s1->kind == CDD_CST_SYMBOL_TYPEDEF) {
                CDD_SNPRINTF(t1, sizeof(t1), "%s", s1->type_str);
              }
              rc = gnu_opt_scope_lookup(gctx->sem_env->global_scope, t2,
                                        CDD_CST_SYMBOL_TYPEDEF, &s2);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (s2 && s2->kind == CDD_CST_SYMBOL_TYPEDEF) {
                CDD_SNPRINTF(t2, sizeof(t2), "%s", s2->type_str);
              }
            }
            if (t1[0] != '\0' && strcmp(t1, t2) == 0)
              compat = 1;
          }
        }
        rc = gnu_replace_token_range(tree, i, rp, compat ? "1" : "0");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }

      if (tok->length == 18 &&
          memcmp(tok->start, "__builtin_offsetof", 18) == 0 && nc == 1) {
        char ty_s[128];
        char mem_s[128];
        char repl[320];
        rc = gnu_slice_text(tree->base_tokens->tokens, lp + 1, commas[0], ty_s,
                            sizeof(ty_s));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_slice_text(tree->base_tokens->tokens, commas[0] + 1, rp, mem_s,
                            sizeof(mem_s));
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(repl, sizeof(repl), "((size_t)&(((%s *)0)->%s))", ty_s,
                     mem_s);
        rc = gnu_replace_token_range(tree, i, rp, repl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = rp;
        continue;
      }
    }
  }

  if (gctx)
    gctx->builtin_shim_mask = local_mask;
  if (local_mask != 0) {
    rc = gnu_inject_builtin_shims(tree, local_mask);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers GNU `__builtin_*` intrinsics without external context.
 */
cdd_c_error_t gnu_standardize_builtins(cdd_cst_tree_t *tree) {
  return gnu_standardize_builtins_ctx(tree, NULL);
}
