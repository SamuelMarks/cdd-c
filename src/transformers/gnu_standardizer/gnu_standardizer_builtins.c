/**
 * @file gnu_standardizer_builtins.c
 * @brief GNU builtin intrinsics and GCC inline assembly lowering pass.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

/** @brief Exact per-variant bitmask flags for portable builtin/intrinsic shims.
 */
#define GNU_SHIM_CLZ (((uint64_t)1u) << 0)
/** @brief Bitmask flag for `__cdd_builtin_clzl`. */
#define GNU_SHIM_CLZL (((uint64_t)1u) << 1)
/** @brief Bitmask flag for `__cdd_builtin_clzll`. */
#define GNU_SHIM_CLZLL (((uint64_t)1u) << 2)
/** @brief Bitmask flag for `__cdd_builtin_ctz`. */
#define GNU_SHIM_CTZ (((uint64_t)1u) << 3)
/** @brief Bitmask flag for `__cdd_builtin_ctzl`. */
#define GNU_SHIM_CTZL (((uint64_t)1u) << 4)
/** @brief Bitmask flag for `__cdd_builtin_ctzll`. */
#define GNU_SHIM_CTZLL (((uint64_t)1u) << 5)
/** @brief Bitmask flag for `__cdd_builtin_ffs`. */
#define GNU_SHIM_FFS (((uint64_t)1u) << 6)
/** @brief Bitmask flag for `__cdd_builtin_ffsl`. */
#define GNU_SHIM_FFSL (((uint64_t)1u) << 7)
/** @brief Bitmask flag for `__cdd_builtin_ffsll`. */
#define GNU_SHIM_FFSLL (((uint64_t)1u) << 8)
/** @brief Bitmask flag for `__cdd_builtin_popcount`. */
#define GNU_SHIM_POPCOUNT (((uint64_t)1u) << 9)
/** @brief Bitmask flag for `__cdd_builtin_popcountl`. */
#define GNU_SHIM_POPCOUNTL (((uint64_t)1u) << 10)
/** @brief Bitmask flag for `__cdd_builtin_popcountll`. */
#define GNU_SHIM_POPCOUNTLL (((uint64_t)1u) << 11)
/** @brief Bitmask flag for `__cdd_builtin_parity`. */
#define GNU_SHIM_PARITY (((uint64_t)1u) << 12)
/** @brief Bitmask flag for `__cdd_builtin_parityl`. */
#define GNU_SHIM_PARITYL (((uint64_t)1u) << 13)
/** @brief Bitmask flag for `__cdd_builtin_parityll`. */
#define GNU_SHIM_PARITYLL (((uint64_t)1u) << 14)
/** @brief Bitmask flag for `__cdd_builtin_bswap16`. */
#define GNU_SHIM_BSWAP16 (((uint64_t)1u) << 15)
/** @brief Bitmask flag for `__cdd_builtin_bswap32`. */
#define GNU_SHIM_BSWAP32 (((uint64_t)1u) << 16)
/** @brief Bitmask flag for `__cdd_builtin_bswap64`. */
#define GNU_SHIM_BSWAP64 (((uint64_t)1u) << 17)
/** @brief Bitmask flag for `__cdd_builtin_sadd_overflow`. */
#define GNU_SHIM_SADD_OVF (((uint64_t)1u) << 18)
/** @brief Bitmask flag for `__cdd_builtin_saddl_overflow`. */
#define GNU_SHIM_SADDL_OVF (((uint64_t)1u) << 19)
/** @brief Bitmask flag for `__cdd_builtin_saddll_overflow`. */
#define GNU_SHIM_SADDLL_OVF (((uint64_t)1u) << 20)
/** @brief Bitmask flag for `__cdd_builtin_uadd_overflow`. */
#define GNU_SHIM_UADD_OVF (((uint64_t)1u) << 21)
/** @brief Bitmask flag for `__cdd_builtin_uaddl_overflow`. */
#define GNU_SHIM_UADDL_OVF (((uint64_t)1u) << 22)
/** @brief Bitmask flag for `__cdd_builtin_uaddll_overflow`. */
#define GNU_SHIM_UADDLL_OVF (((uint64_t)1u) << 23)
/** @brief Bitmask flag for `__cdd_builtin_ssub_overflow`. */
#define GNU_SHIM_SSUB_OVF (((uint64_t)1u) << 24)
/** @brief Bitmask flag for `__cdd_builtin_ssubl_overflow`. */
#define GNU_SHIM_SSUBL_OVF (((uint64_t)1u) << 25)
/** @brief Bitmask flag for `__cdd_builtin_ssubll_overflow`. */
#define GNU_SHIM_SSUBLL_OVF (((uint64_t)1u) << 26)
/** @brief Bitmask flag for `__cdd_builtin_usub_overflow`. */
#define GNU_SHIM_USUB_OVF (((uint64_t)1u) << 27)
/** @brief Bitmask flag for `__cdd_builtin_usubl_overflow`. */
#define GNU_SHIM_USUBL_OVF (((uint64_t)1u) << 28)
/** @brief Bitmask flag for `__cdd_builtin_usubll_overflow`. */
#define GNU_SHIM_USUBLL_OVF (((uint64_t)1u) << 29)
/** @brief Bitmask flag for `__cdd_builtin_smul_overflow`. */
#define GNU_SHIM_SMUL_OVF (((uint64_t)1u) << 30)
/** @brief Bitmask flag for `__cdd_builtin_smull_overflow`. */
#define GNU_SHIM_SMULL_OVF (((uint64_t)1u) << 31)
/** @brief Bitmask flag for `__cdd_builtin_smulll_overflow`. */
#define GNU_SHIM_SMULLL_OVF (((uint64_t)1u) << 32)
/** @brief Bitmask flag for `__cdd_builtin_umul_overflow`. */
#define GNU_SHIM_UMUL_OVF (((uint64_t)1u) << 33)
/** @brief Bitmask flag for `__cdd_builtin_umull_overflow`. */
#define GNU_SHIM_UMULL_OVF (((uint64_t)1u) << 34)
/** @brief Bitmask flag for `__cdd_builtin_umulll_overflow`. */
#define GNU_SHIM_UMULLL_OVF (((uint64_t)1u) << 35)
/** @brief Bitmask flag for `_ReadWriteBarrier` shim. */
#define GNU_SHIM_ASM_BARRIER (((uint64_t)1u) << 36)
/** @brief Bitmask flag for `_mm_pause` shim. */
#define GNU_SHIM_ASM_PAUSE (((uint64_t)1u) << 37)
/** @brief Bitmask flag for `__rdtsc` shim. */
#define GNU_SHIM_ASM_RDTSC (((uint64_t)1u) << 38)
/** @brief Bitmask flag for `__cpuid` shim. */
#define GNU_SHIM_ASM_CPUID (((uint64_t)1u) << 39)
/** @brief Bitmask flag for `__debugbreak` shim. */
#define GNU_SHIM_TRAP_MSVC (((uint64_t)1u) << 40)
/** @brief Group bitmask of all bit-manipulation `l`-width shims. */
#define GNU_SHIM_BITOPS_L_MASK                                                 \
  (GNU_SHIM_CLZL | GNU_SHIM_CTZL | GNU_SHIM_FFSL | GNU_SHIM_POPCOUNTL |        \
   GNU_SHIM_PARITYL)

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

/**
 * @brief Finds the matching `)` and top-level `,` argument boundaries for a
 * call starting at `lparen_idx`.
 *
 * @param[in] toks Base token array.
 * @param[in] n Total token count.
 * @param[in] lparen_idx Index of opening `(`.
 * @param[out] out_rparen Receives index of matching `)`.
 * @param[out] out_commas Array of up to 8 top-level comma token indices.
 * @param[out] out_num_commas Number of commas recorded.
 * @param[out] out_found Receives 1 if matching `)` was found.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_parse_call_args(const cdd_token_t *toks, size_t n,
                                         size_t lparen_idx, size_t *out_rparen,
                                         size_t out_commas[8],
                                         size_t *out_num_commas,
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

/**
 * @brief Extracts the token text covered by `toks[s..e_excl)`.
 *
 * @param[in] toks Token array.
 * @param[in] s Start token index (inclusive).
 * @param[in] e_excl End token index (exclusive).
 * @param[out] buf Output buffer.
 * @param[in] cap Output buffer capacity.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_slice_text(const cdd_token_t *toks, size_t s,
                                    size_t e_excl, char *buf, size_t cap) {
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

/**
 * @brief Replaces token span `toks[start_idx..end_idx]` inclusive with a single
 * pooled replacement string on `toks[start_idx]` and wipes the rest.
 *
 * @param[in,out] tree CST tree.
 * @param[in] start_idx First token index.
 * @param[in] end_idx Last token index (inclusive).
 * @param[in] repl Null-terminated replacement string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_replace_token_range(cdd_cst_tree_t *tree,
                                             size_t start_idx, size_t end_idx,
                                             const char *repl) {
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

/**
 * @brief Advances `*io_p` across horizontal spaces, tabs, and backslash-newline
 * line continuations inside a preprocessor `#define` string.
 *
 * @param[in] s Raw `#define` string bytes.
 * @param[in] len Byte length of `s`.
 * @param[in,out] io_p Cursor position to advance.
 * @return CDD_C_SUCCESS or error code on fault injection.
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
 * @brief Rewrites `asm [volatile] ("" : ... : "memory")` memory barrier idioms
 * inside `#define` directives to `_ReadWriteBarrier()` on MSVC and `((void)0)`
 * on non-MSVC targets.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok `CDD_TOKEN_PREPROC_DEFINE` token to inspect.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_rewrite_define_asm_barrier(cdd_cst_tree_t *tree, cdd_token_t *tok,
                               int is_msvc,
                               struct gnu_standardizer_ctx_t *gctx) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  size_t body_s;
  char *out = NULL;
  size_t out_cap;
  size_t w = 0;
  int changed = 0;
  const char *repl = is_msvc ? "_ReadWriteBarrier()" : "((void)0)";
  size_t rlen = strlen(repl);
  const char *pooled = NULL;
  cdd_c_error_t rc;

  if (len < 16 || s[0] != '#')
    return CDD_C_SUCCESS;
  p = 1;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p + 6 < len && memcmp(s + p, "define", 6) == 0)
    p += 6;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && (isalnum((unsigned char)s[p]) || s[p] == '_'))
    p++;
  if (p < len && s[p] == '(') {
    p++;
    while (p < len && s[p] != ')')
      p++;
    if (p < len)
      p++;
  }
  body_s = p;
  if (body_s >= len)
    return CDD_C_SUCCESS;

  out_cap = len * 2 + 128;
  rc = gnu_malloc(out_cap, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(out, s, body_s);
  w = body_s;

  while (p < len) {
    size_t asm_end = 0;
    int prev_id =
        (p > body_s && (isalnum((unsigned char)s[p - 1]) || s[p - 1] == '_'));
    if (!prev_id) {
      if (p + 3 <= len && memcmp(s + p, "asm", 3) == 0 &&
          (p + 3 == len ||
           !(isalnum((unsigned char)s[p + 3]) || s[p + 3] == '_'))) {
        asm_end = p + 3;
      } else if (p + 5 <= len && memcmp(s + p, "__asm", 5) == 0 &&
                 (p + 5 == len ||
                  !(isalnum((unsigned char)s[p + 5]) || s[p + 5] == '_'))) {
        asm_end = p + 5;
      } else if (p + 7 <= len && memcmp(s + p, "__asm__", 7) == 0 &&
                 (p + 7 == len ||
                  !(isalnum((unsigned char)s[p + 7]) || s[p + 7] == '_'))) {
        asm_end = p + 7;
      }
    }
    if (asm_end > 0) {
      size_t q = asm_end;
      size_t vol_len = 0;
      rc = gnu_skip_def_ws(s, len, &q);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out);
        return rc;
      }
      if (q + 8 <= len && memcmp(s + q, "volatile", 8) == 0 &&
          !(isalnum((unsigned char)s[q + 8]) || s[q + 8] == '_')) {
        vol_len = 8;
      } else if (q + 10 <= len && memcmp(s + q, "__volatile", 10) == 0 &&
                 !(isalnum((unsigned char)s[q + 10]) || s[q + 10] == '_')) {
        vol_len = 10;
      } else if (q + 12 <= len && memcmp(s + q, "__volatile__", 12) == 0 &&
                 !(isalnum((unsigned char)s[q + 12]) || s[q + 12] == '_')) {
        vol_len = 12;
      }
      if (vol_len > 0) {
        q += vol_len;
        rc = gnu_skip_def_ws(s, len, &q);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
      }
      if (q < len && s[q] == '(') {
        size_t t = q + 1;
        rc = gnu_skip_def_ws(s, len, &t);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (t + 2 < len && s[t] == '"' && s[t + 1] == '"') {
          size_t k = t + 2;
          int saw_colon_or_mem = 0;
          int ok_bar = 1;
          while (k < len && s[k] != ')') {
            rc = gnu_skip_def_ws(s, len, &k);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(out);
              return rc;
            }
            if (k >= len || s[k] == ')')
              break;
            if (s[k] == ':' || s[k] == ',') {
              if (s[k] == ':')
                saw_colon_or_mem = 1;
              k++;
            } else if (k + 8 <= len && memcmp(s + k, "\"memory\"", 8) == 0) {
              saw_colon_or_mem = 1;
              k += 8;
            } else {
              ok_bar = 0;
              break;
            }
          }
          if (ok_bar && saw_colon_or_mem && k < len) {
            memcpy(out + w, repl, rlen);
            w += rlen;
            p = k + 1;
            changed = 1;
            continue;
          }
        }
      }
    }
    out[w++] = s[p++];
  }
  out[w] = '\0';

  if (!changed) {
    C_CDD_FREE(out);
    return CDD_C_SUCCESS;
  }
  if (is_msvc) {
    gctx->builtin_shim_mask |= GNU_SHIM_ASM_BARRIER;
  }
  rc = cdd_pool_string_safe(tree, out, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(out);
    return rc;
  }
  C_CDD_FREE(out);
  return replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                 w);
}

/**
 * @brief Lowers GCC inline assembly (`__asm__`, `__asm`, `asm`) idioms in a CST
 * tree (`memory` barrier, `pause`, `cpuid`, `rdtsc`, `bswap`) and guards
 * unrecognized blocks for MSVC/ISO C89.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_asm_ctx(cdd_cst_tree_t *tree,
                                      struct gnu_standardizer_ctx_t *gctx) {
  size_t i;
  int is_msvc = 0;
  int is_iso_c89 = 0;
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
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    if (tok->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = gnu_rewrite_define_asm_barrier(tree, tok, is_msvc, gctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (tok->kind == CDD_TOKEN_IDENTIFIER &&
        ((tok->length == 3 && memcmp(tok->start, "asm", 3) == 0) ||
         (tok->length == 5 && memcmp(tok->start, "__asm", 5) == 0) ||
         (tok->length == 7 && memcmp(tok->start, "__asm__", 7) == 0))) {
      size_t lp = i + 1;
      size_t rp = 0;
      size_t commas[8];
      size_t nc = 0;
      int found = 0;
      while (lp < tree->base_tokens->size &&
             (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_KEYWORD_GOTO ||
              (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_IDENTIFIER &&
               ((tree->base_tokens->tokens[lp].length == 8 &&
                 memcmp(tree->base_tokens->tokens[lp].start, "volatile", 8) ==
                     0) ||
                (tree->base_tokens->tokens[lp].length == 12 &&
                 memcmp(tree->base_tokens->tokens[lp].start, "__volatile__",
                        12) == 0))))) {
        lp++;
      }
      if (lp >= tree->base_tokens->size ||
          tree->base_tokens->tokens[lp].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = gnu_parse_call_args(tree->base_tokens->tokens,
                               tree->base_tokens->size, lp, &rp, commas, &nc,
                               &found);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!found || rp <= lp + 1)
        continue;

      {
        char tmpl[256];
        int has_mem_clobber = 0;
        size_t colons[4];
        size_t num_colons = 0;
        size_t k;
        int d = 0;
        size_t end_tok = rp;
        tmpl[0] = '\0';

        if (tree->base_tokens->tokens[lp + 1].kind == CDD_TOKEN_STRING &&
            tree->base_tokens->tokens[lp + 1].length >= 2) {
          size_t sl = tree->base_tokens->tokens[lp + 1].length - 2;
          if (sl >= sizeof(tmpl))
            sl = sizeof(tmpl) - 1;
          memcpy(tmpl, tree->base_tokens->tokens[lp + 1].start + 1, sl);
          tmpl[sl] = '\0';
        }

        for (k = lp + 1; k < rp; k++) {
          cdd_token_t *tk = &tree->base_tokens->tokens[k];
          if (tk->kind == CDD_TOKEN_LPAREN)
            d++;
          else if (tk->kind == CDD_TOKEN_RPAREN && d > 0)
            d--;
          else if (d == 0 && tk->kind == CDD_TOKEN_COLON && num_colons < 4)
            colons[num_colons++] = k;
          if (tk->kind == CDD_TOKEN_STRING && tk->length == 8 &&
              memcmp(tk->start, "\"memory\"", 8) == 0) {
            has_mem_clobber = 1;
          }
        }

        if (tmpl[0] == '\0' && (has_mem_clobber || num_colons >= 1)) {
          if (is_msvc)
            gctx->builtin_shim_mask |= GNU_SHIM_ASM_BARRIER;
          rc = gnu_replace_token_range(
              tree, i, rp, is_msvc ? "_ReadWriteBarrier()" : "((void)0)");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
          continue;
        }
        if (strcmp(tmpl, "pause") == 0 || strcmp(tmpl, "rep; nop") == 0 ||
            strcmp(tmpl, "rep;nop") == 0 || strcmp(tmpl, "yield") == 0) {
          if (is_msvc)
            gctx->builtin_shim_mask |= GNU_SHIM_ASM_PAUSE;
          rc = gnu_replace_token_range(tree, i, rp,
                                       is_msvc ? "_mm_pause()" : "((void)0)");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
          continue;
        }
        if (strncmp(tmpl, "rdtsc", 5) == 0 && is_msvc) {
          char out0[64];
          char out1[64];
          char repl[320];
          out0[0] = '\0';
          out1[0] = '\0';
          if (num_colons >= 1) {
            size_t o_end = (num_colons >= 2) ? colons[1] : rp;
            size_t p_idx = 0;
            for (k = colons[0] + 1; k + 2 < o_end; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t close_p = k + 1;
                while (close_p < o_end &&
                       tree->base_tokens->tokens[close_p].kind !=
                           CDD_TOKEN_RPAREN)
                  close_p++;
                if (close_p > k + 1) {
                  if (p_idx == 0) {
                    rc = gnu_slice_text(tree->base_tokens->tokens, k + 1,
                                        close_p, out0, sizeof(out0));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else if (p_idx == 1) {
                    rc = gnu_slice_text(tree->base_tokens->tokens, k + 1,
                                        close_p, out1, sizeof(out1));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  p_idx++;
                  k = close_p;
                }
              }
            }
          }
          gctx->builtin_shim_mask |= GNU_SHIM_ASM_RDTSC;
          if (out0[0] != '\0' && out1[0] != '\0') {
            if (rp + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
              end_tok = rp + 1;
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ unsigned __int64 __cdd_tsc = __rdtsc(); (%s) = "
                "(unsigned int)__cdd_tsc; (%s) = (unsigned int)(__cdd_tsc >> "
                "32); }",
                out0, out1);
            rc = gnu_replace_token_range(tree, i, end_tok, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = gnu_replace_token_range(tree, i, rp, "__rdtsc()");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = end_tok;
          continue;
        }
        if (strstr(tmpl, "cpuid") != NULL && is_msvc) {
          char outs[4][64];
          char leaf[64];
          char repl[512];
          size_t oi = 0;
          memset(outs, 0, sizeof(outs));
          CDD_SNPRINTF(leaf, sizeof(leaf), "0");
          if (num_colons >= 1) {
            size_t o_end = (num_colons >= 2) ? colons[1] : rp;
            for (k = colons[0] + 1; k + 2 < o_end && oi < 4; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t cp = k + 1;
                while (cp < o_end &&
                       tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                  cp++;
                if (cp > k + 1) {
                  rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                      outs[oi++], sizeof(outs[0]));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  k = cp;
                }
              }
            }
          }
          if (num_colons >= 2) {
            size_t in_end = (num_colons >= 3) ? colons[2] : rp;
            for (k = colons[1] + 1; k + 2 < in_end; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t cp = k + 1;
                while (cp < in_end &&
                       tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                  cp++;
                if (cp > k + 1) {
                  rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                      leaf, sizeof(leaf));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  break;
                }
              }
            }
          }
          gctx->builtin_shim_mask |= GNU_SHIM_ASM_CPUID;
          if (rp + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
            end_tok = rp + 1;
          if (oi == 4) {
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ int __cdd_cpui[4]; __cpuid(__cdd_cpui, (int)(%s)); (%s) = "
                "__cdd_cpui[0]; (%s) = __cdd_cpui[1]; (%s) = __cdd_cpui[2]; "
                "(%s) = __cdd_cpui[3]; }",
                leaf, outs[0], outs[1], outs[2], outs[3]);
          } else {
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ int __cdd_cpui[4]; __cpuid(__cdd_cpui, (int)(%s)); }", leaf);
          }
          rc = gnu_replace_token_range(tree, i, end_tok, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = end_tok;
          continue;
        }
        if (strncmp(tmpl, "bswap", 5) == 0 && num_colons >= 1) {
          char op_var[64];
          int is_64 = (tmpl[5] == 'q');
          op_var[0] = '\0';
          for (k = colons[0] + 1; k + 2 < rp; k++) {
            if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
              size_t cp = k + 1;
              while (cp < rp &&
                     tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                cp++;
              if (cp > k + 1) {
                rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                    op_var, sizeof(op_var));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                break;
              }
            }
          }
          if (op_var[0] != '\0') {
            char repl[192];
            if (gctx) {
              gctx->builtin_shim_mask |=
                  is_64 ? GNU_SHIM_BSWAP64 : GNU_SHIM_BSWAP32;
            }
            CDD_SNPRINTF(repl, sizeof(repl), "(%s) = %s(%s)", op_var,
                         is_64 ? "__cdd_builtin_bswap64"
                               : "__cdd_builtin_bswap32",
                         op_var);
            rc = gnu_replace_token_range(tree, i, rp, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = rp;
            continue;
          }
        }

        /* Unrecognized inline assembly: guard on MSVC / strict ISO C89 */
        if (is_msvc || is_iso_c89) {
          char pre_buf[64];
          const char *p_pre = NULL;
          if (rp + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
            end_tok = rp + 1;
          CDD_SNPRINTF(pre_buf, sizeof(pre_buf), "\n%s\n%.*s",
                       is_msvc ? "#if !defined(_MSC_VER)"
                               : "#if defined(__GNUC__)",
                       (int)tok->length, (const char *)tok->start);
          rc = cdd_pool_string_safe(tree, pre_buf, &p_pre);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, tok->kind, p_pre,
                                       strlen(p_pre));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (end_tok == rp + 1) {
            rc = replace_token_with_text(tree,
                                         &tree->base_tokens->tokens[end_tok],
                                         CDD_TOKEN_SEMICOLON, ";\n#endif\n", 9);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[rp],
                                         CDD_TOKEN_RPAREN, ")\n#endif\n", 9);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = end_tok;
        }
      }
    }
  }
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
  nl = (nm_e - nm_s) < sizeof(mname) - 1 ? (nm_e - nm_s) : sizeof(mname) - 1;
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
    size_t if_l =
        ift->length < sizeof(if_b) - 1 ? ift->length : sizeof(if_b) - 1;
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
          size_t ebl =
              bt->length < sizeof(eb) - 1 ? bt->length : sizeof(eb) - 1;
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
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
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

/**
 * @brief Lowers GNU `__builtin_*` intrinsics without external context.
 *
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_builtins(cdd_cst_tree_t *tree) {
  return gnu_standardize_builtins_ctx(tree, NULL);
}
