/**
 * @file cdd_cst_semantic_eval.c
 * @brief Enum constant evaluation, declaration specifier extraction, and
 * struct/union/enum aggregate analysis for CST semantic info.
 */
/* clang-format off */
#include "cdd_cst_semantic_internal.h"
/* clang-format on */

/* Checks if `tok` matches any string in `table[0..count)`. */
cdd_c_error_t cdd_sem_tok_in_table(const cdd_token_t *tok,
                                   const char *const *table, size_t count,
                                   int *out_match) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  for (i = 0; i < count; i++) {
    size_t len = strlen(table[i]);
    if (tok->length == len && memcmp(tok->start, table[i], len) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/* Checks whether a token starts a C control-flow statement. */
cdd_c_error_t cdd_sem_is_control_kw(const cdd_token_t *tok, int *out_is_ctrl) {
  static const char *const k_ctrl[] = {
      "if",       "else",   "for",     "while", "do",
      "switch",   "case",   "default", "goto",  "break",
      "continue", "return", "__asm__", "__asm", "asm"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind == CDD_TOKEN_KEYWORD_RETURN ||
      tok->kind == CDD_TOKEN_KEYWORD_GOTO ||
      tok->kind == CDD_TOKEN_KEYWORD_CASE ||
      tok->kind == CDD_TOKEN_KEYWORD_DEFAULT) {
    *out_is_ctrl = 1;
    return CDD_C_SUCCESS;
  }
  return cdd_sem_tok_in_table(tok, k_ctrl, sizeof(k_ctrl) / sizeof(k_ctrl[0]),
                              out_is_ctrl);
}

/* Appends a space-separated token spelling into a fixed buffer. */
cdd_c_error_t cdd_sem_buf_append_tok(char *buf, size_t cap, size_t *io_len,
                                     const char *str, size_t len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (*io_len + len + 2 < cap) {
    if (*io_len > 0 && buf[*io_len - 1] != '*' && str[0] != '[') {
      buf[(*io_len)++] = ' ';
    }
    memcpy(buf + *io_len, str, len);
    *io_len += len;
    buf[*io_len] = '\0';
  }
  return CDD_C_SUCCESS;
}

/* Skips `__attribute__((...))`, `__declspec(...)`, `_Pragma(...)`, etc. */
cdd_c_error_t cdd_sem_skip_attr(const cdd_token_t *const *toks, size_t n,
                                size_t *io_idx, int *out_skipped) {
  static const char *const k_attrs[] = {"__attribute__", "__attribute",
                                        "__declspec",    "_Pragma",
                                        "_Alignas",      "__aligned"};
  size_t i = *io_idx;
  int m = 0;
  cdd_c_error_t rc;
  *out_skipped = 0;
  rc = cdd_sem_tok_in_table(toks[i], k_attrs,
                            sizeof(k_attrs) / sizeof(k_attrs[0]), &m);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (m) {
    i++;
    if (i < n && toks[i]->kind == CDD_TOKEN_LPAREN) {
      int depth = 0;
      for (; i < n; i++) {
        if (toks[i]->kind == CDD_TOKEN_LPAREN)
          depth++;
        else if (toks[i]->kind == CDD_TOKEN_RPAREN) {
          depth--;
          if (depth == 0) {
            i++;
            break;
          }
        }
      }
    }
    *io_idx = i;
    *out_skipped = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a constant integer/char/enum enumerator value expression.
 *
 * @param[in] env Active scope environment for prior enum constant lookup.
 * @param[in] toks Token pointer slice of the enumerator value expression.
 * @param[in] n Number of tokens in slice.
 * @param[out] out_val Evaluated integer value.
 * @param[out] out_ok Receives 1 if evaluated, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_eval_enum_expr(cdd_cst_scope_env_t *env,
                                        const cdd_token_t *const *toks,
                                        size_t n, long *out_val, int *out_ok) {
  size_t i = 0;
  int neg = 0;
  int bitnot = 0;
  long raw_v = 0;
  int got_v = 0;
  const cdd_token_t *t;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = 0;
  *out_ok = 0;
  while (i < n && toks[i]->kind == CDD_TOKEN_LPAREN)
    i++;
  if (i < n && toks[i]->kind == CDD_TOKEN_MINUS) {
    neg = 1;
    i++;
  } else if (i < n && toks[i]->kind == CDD_TOKEN_PLUS) {
    i++;
  } else if (i < n && toks[i]->kind == CDD_TOKEN_TILDE) {
    bitnot = 1;
    i++;
  }
  while (i < n && toks[i]->kind == CDD_TOKEN_LPAREN)
    i++;
  if (i >= n)
    return CDD_C_SUCCESS;
  t = toks[i];
  if (t->kind == CDD_TOKEN_NUMBER && t->length < 60) {
    char buf[64];
    long v = 0;
    memcpy(buf, t->start, t->length);
    buf[t->length] = '\0';
    if (t->length > 2 && buf[0] == '0' && (buf[1] == 'b' || buf[1] == 'B')) {
      size_t k;
      for (k = 2; k < t->length && (buf[k] == '0' || buf[k] == '1'); k++) {
        v = (v << 1) | (long)(buf[k] - '0');
      }
    } else {
      v = strtol(buf, NULL, 0);
    }
    raw_v = v;
    got_v = 1;
  } else if (t->kind == CDD_TOKEN_CHAR && t->length >= 3) {
    long v = (unsigned char)t->start[1];
    if (t->start[1] == 92 && t->length >= 4) {
      char esc = (char)t->start[2];
      v = (esc == 'n') ? 10 : (esc == '0' ? 0 : (unsigned char)esc);
    }
    raw_v = v;
    got_v = 1;
  } else if (t->kind == CDD_TOKEN_IDENTIFIER && t->length < 120) {
    char id_buf[128];
    cdd_cst_symbol_t *sym = NULL;
    memcpy(id_buf, t->start, t->length);
    id_buf[t->length] = '\0';
    rc = cdd_sem_try_lookup_symbol(env, id_buf, CDD_CST_SYMBOL_ENUM_CONSTANT,
                                   &sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sym) {
      raw_v = sym->enum_value;
      got_v = 1;
    }
  }
  if (got_v) {
    *out_val = neg ? -raw_v : (bitnot ? ~raw_v : raw_v);
    *out_ok = 1;
  }
  return CDD_C_SUCCESS;
}

/* Collects direct token children of a CST node into a small stack array. */
cdd_c_error_t cdd_sem_collect_direct_tokens(cdd_cst_node_t *node,
                                            const cdd_token_t **out_toks,
                                            size_t cap, size_t *out_count,
                                            cdd_cst_node_t **out_block) {
  size_t i;
  size_t cnt = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_block = NULL;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *t = node->children[i].val.token;
      if (t->length > 0 && cnt < cap) {
        out_toks[cnt++] = t;
      }
    } else if (!*out_block &&
               node->children[i].val.node->kind == CDD_CST_BLOCK) {
      *out_block = node->children[i].val.node;
    }
  }
  *out_count = cnt;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses enum constant definitions inside an `enum { ... }` block.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] enum_block CST block node `{ A = 1, B, ... }`.
 * @param[in] decl_node Optional CST declaration node.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t sem_parse_enum_block(cdd_cst_scope_env_t *env,
                                          cdd_cst_node_t *enum_block,
                                          cdd_cst_node_t *decl_node) {
  const cdd_token_t *toks[256];
  size_t n = 0;
  size_t i;
  long next_val = 0;
  cdd_c_error_t rc;

  for (i = 0; i < enum_block->num_children; i++) {
    if (enum_block->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *t = enum_block->children[i].val.token;
      if (t->kind != CDD_TOKEN_LBRACE && t->kind != CDD_TOKEN_RBRACE &&
          n < 256) {
        toks[n++] = t;
      }
    } else {
      cdd_cst_node_t *sub = enum_block->children[i].val.node;
      cdd_cst_node_t *dummy = NULL;
      size_t sub_n = 0;
      rc =
          cdd_sem_collect_direct_tokens(sub, &toks[n], 256 - n, &sub_n, &dummy);
      if (rc != CDD_C_SUCCESS)
        return rc;
      n += sub_n;
    }
  }

  i = 0;
  while (i < n) {
    size_t comma = n;
    size_t eq = n;
    int depth = 0;
    size_t k;
    for (k = i; k < n; k++) {
      if (toks[k]->kind == CDD_TOKEN_LPAREN)
        depth++;
      else if (toks[k]->kind == CDD_TOKEN_RPAREN && depth > 0)
        depth--;
      else if (depth == 0) {
        if (toks[k]->kind == CDD_TOKEN_COMMA) {
          comma = k;
          break;
        }
        if (toks[k]->kind == CDD_TOKEN_ASSIGN && eq == n)
          eq = k;
      }
    }
    if (toks[i]->kind == CDD_TOKEN_IDENTIFIER && toks[i]->length < 120) {
      char ename[128];
      cdd_cst_symbol_t *esym = NULL;
      memcpy(ename, toks[i]->start, toks[i]->length);
      ename[toks[i]->length] = '\0';
      if (eq < comma && eq + 1 < comma) {
        long eval_v = 0;
        int ok = 0;
        rc = sem_eval_enum_expr(env, &toks[eq + 1], comma - (eq + 1), &eval_v,
                                &ok);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ok)
          next_val = eval_v;
      }
      rc = cdd_sem_register_typed_symbol(
          env, ename, CDD_CST_SYMBOL_ENUM_CONSTANT, "int", decl_node, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      esym->enum_value = next_val;
      esym->has_enum_value = 1;
      next_val++;
    }
    if (comma >= n)
      break;
    i = comma + 1;
  }
  return CDD_C_SUCCESS;
}

/* Extracts base type specifiers from `toks[0..n)` and returns declarator idx.
 */
cdd_c_error_t cdd_sem_extract_decl_specs(cdd_cst_scope_env_t *env,
                                         const cdd_token_t *const *toks,
                                         size_t n, int *out_is_typedef,
                                         char *out_base_type, size_t base_cap,
                                         size_t *out_decl_start) {
  static const char *const k_storage[] = {"extern",
                                          "static",
                                          "auto",
                                          "register",
                                          "inline",
                                          "__inline",
                                          "__inline__",
                                          "__forceinline",
                                          "_Noreturn",
                                          "__extension__",
                                          "_Thread_local",
                                          "thread_local",
                                          "__thread",
                                          "constexpr",
                                          "ALWAYS_INLINE",
                                          "NOINLINE",
                                          "FAST_FUNC",
                                          "INLINE",
                                          "EXTERNALLY_VISIBLE",
                                          "MAIN_EXTERNALLY_VISIBLE",
                                          "INIT_FUNC",
                                          "RETURNS_MALLOC",
                                          "WINAPI",
                                          "WSAAPI",
                                          "STDCALL",
                                          "CDECL",
                                          "__stdcall",
                                          "__cdecl",
                                          "__fastcall",
                                          "C_CDD_EXPORT",
                                          "REDISMODULE_API",
                                          "LIBVALKEY_API",
                                          "LUA_API",
                                          "LUAI_FUNC",
                                          "ffc_inline",
                                          "EXTERN",
                                          "STATIC",
                                          "ARCHIVE_DECL",
                                          "ZEXTERN",
                                          "ZEXPORT",
                                          "__pure",
                                          "__pure2",
                                          "__unused",
                                          "__dead2",
                                          "_GL_ATTRIBUTE_PURE",
                                          "_GL_ATTRIBUTE_CONST",
                                          "_GL_ATTRIBUTE_MALLOC",
                                          "_GL_INLINE",
                                          "_GL_EXTERN_INLINE",
                                          "ATTRIBUTE_MALLOC"};
  static const char *const k_aggr[] = {"union", "enum"};
  static const char *const k_quals[] = {
      "const",        "__const",  "__const__",  "volatile",     "__volatile",
      "__volatile__", "restrict", "__restrict", "__restrict__", "_Atomic"};
  static const char *const k_multi_nouns[] = {"unsigned", "signed", "long",
                                              "short",    "char",   "double"};
  static const char *const k_single_nouns[] = {"void",
                                               "float",
                                               "_Bool",
                                               "bool",
                                               "size_t",
                                               "ssize_t",
                                               "ptrdiff_t",
                                               "intptr_t",
                                               "uintptr_t",
                                               "int8_t",
                                               "int16_t",
                                               "int32_t",
                                               "int64_t",
                                               "uint8_t",
                                               "uint16_t",
                                               "uint32_t",
                                               "uint64_t",
                                               "cdd_int128_t",
                                               "cdd_uint128_t",
                                               "FILE",
                                               "fpos_t",
                                               "va_list",
                                               "time_t",
                                               "clock_t",
                                               "div_t",
                                               "ldiv_t",
                                               "jmp_buf",
                                               "sig_atomic_t",
                                               "wchar_t",
                                               "wint_t",
                                               "mbstate_t",
                                               "wctype_t",
                                               "wctrans_t",
                                               "max_align_t",
                                               "char8_t",
                                               "char16_t",
                                               "char32_t",
                                               "intmax_t",
                                               "uintmax_t",
                                               "lldiv_t",
                                               "imaxdiv_t",
                                               "int_least8_t",
                                               "int_least16_t",
                                               "int_least32_t",
                                               "int_least64_t",
                                               "uint_least8_t",
                                               "uint_least16_t",
                                               "uint_least32_t",
                                               "uint_least64_t",
                                               "int_fast8_t",
                                               "int_fast16_t",
                                               "int_fast32_t",
                                               "int_fast64_t",
                                               "uint_fast8_t",
                                               "uint_fast16_t",
                                               "uint_fast32_t",
                                               "uint_fast64_t",
                                               "DIR",
                                               "mode_t",
                                               "off_t",
                                               "off64_t",
                                               "pid_t",
                                               "uid_t",
                                               "gid_t",
                                               "id_t",
                                               "dev_t",
                                               "ino_t",
                                               "nlink_t",
                                               "blksize_t",
                                               "blkcnt_t",
                                               "fsblkcnt_t",
                                               "fsfilcnt_t",
                                               "useconds_t",
                                               "suseconds_t",
                                               "clockid_t",
                                               "timer_t",
                                               "key_t",
                                               "sigjmp_buf",
                                               "sigset_t",
                                               "locale_t",
                                               "nl_item",
                                               "fd_set",
                                               "socklen_t",
                                               "sa_family_t",
                                               "in_port_t",
                                               "in_addr_t",
                                               "pthread_t",
                                               "pthread_mutex_t",
                                               "pthread_cond_t",
                                               "pthread_key_t",
                                               "pthread_once_t",
                                               "pthread_rwlock_t",
                                               "sem_t",
                                               "regex_t",
                                               "regmatch_t",
                                               "regoff_t",
                                               "atomic_bool",
                                               "atomic_char",
                                               "atomic_schar",
                                               "atomic_uchar",
                                               "atomic_short",
                                               "atomic_ushort",
                                               "atomic_int",
                                               "atomic_uint",
                                               "atomic_long",
                                               "atomic_ulong",
                                               "atomic_llong",
                                               "atomic_ullong",
                                               "atomic_size_t",
                                               "atomic_ptrdiff_t",
                                               "atomic_intptr_t",
                                               "atomic_uintptr_t",
                                               "atomic_intmax_t",
                                               "atomic_uintmax_t",
                                               "atomic_int_least8_t",
                                               "atomic_uint_least8_t",
                                               "atomic_int_least16_t",
                                               "atomic_uint_least16_t",
                                               "atomic_int_least32_t",
                                               "atomic_uint_least32_t",
                                               "atomic_int_least64_t",
                                               "atomic_uint_least64_t",
                                               "atomic_flag"};
  size_t i = 0;
  size_t blen = 0;
  int have_type_noun = 0;
  cdd_c_error_t rc;

  *out_is_typedef = 0;
  out_base_type[0] = '\0';
  *out_decl_start = 0;

  while (i < n) {
    const cdd_token_t *t = toks[i];
    int skipped = 0;
    int m = 0;

    rc = cdd_sem_skip_attr(toks, n, &i, &skipped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped)
      continue;

    if (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) {
      *out_is_typedef = 1;
      i++;
      continue;
    }
    rc = cdd_sem_tok_in_table(t, k_storage,
                              sizeof(k_storage) / sizeof(k_storage[0]), &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!m && t->kind == CDD_TOKEN_IDENTIFIER) {
      int allow_emp =
          (i + 1 < n && (toks[i + 1]->kind == CDD_TOKEN_IDENTIFIER ||
                         toks[i + 1]->kind == CDD_TOKEN_STAR ||
                         toks[i + 1]->kind == CDD_TOKEN_KEYWORD_INT ||
                         toks[i + 1]->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                         toks[i + 1]->kind == CDD_TOKEN_LPAREN));
      rc = cdd_sem_check_qual_macro(env, t, allow_emp, &m);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (m) {
      i++;
      if (t->length == 6 && memcmp(t->start, "extern", 6) == 0 && i < n &&
          toks[i]->kind == CDD_TOKEN_STRING) {
        i++;
      }
      continue;
    }

    rc =
        cdd_sem_tok_in_table(t, k_aggr, sizeof(k_aggr) / sizeof(k_aggr[0]), &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_KEYWORD_STRUCT || m) {
      rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                  (const char *)t->start, t->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      i++;
      if (i < n && toks[i]->kind == CDD_TOKEN_IDENTIFIER) {
        rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                    (const char *)toks[i]->start,
                                    toks[i]->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i++;
      }
      have_type_noun = 1;
      continue;
    }

    if (t->kind == CDD_TOKEN_KEYWORD_INT ||
        t->kind == CDD_TOKEN_KEYWORD___INT128 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL32 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL64 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL128 ||
        t->kind == CDD_TOKEN_KEYWORD___FP16 ||
        t->kind == CDD_TOKEN_KEYWORD__FLOAT16 ||
        t->kind == CDD_TOKEN_KEYWORD___BF16) {
      rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                  (const char *)t->start, t->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      have_type_noun = 1;
      i++;
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      int is_at_lp = (t->length == 7 && memcmp(t->start, "_Atomic", 7) == 0 &&
                      i + 2 < n && toks[i + 1]->kind == CDD_TOKEN_LPAREN);
      if (!is_at_lp) {
        rc = cdd_sem_tok_in_table(t, k_quals,
                                  sizeof(k_quals) / sizeof(k_quals[0]), &m);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (m) {
          rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                      (const char *)t->start, t->length);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i++;
          continue;
        }
      }
      rc = cdd_sem_tok_in_table(
          t, k_multi_nouns, sizeof(k_multi_nouns) / sizeof(k_multi_nouns[0]),
          &m);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!m && !have_type_noun) {
        rc = cdd_sem_tok_in_table(
            t, k_single_nouns,
            sizeof(k_single_nouns) / sizeof(k_single_nouns[0]), &m);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (m) {
        rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                    (const char *)t->start, t->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        have_type_noun = 1;
        i++;
        continue;
      }
      if (!have_type_noun && t->length < 120) {
        char tname[128];
        cdd_cst_symbol_t *tsym = NULL;
        memcpy(tname, t->start, t->length);
        tname[t->length] = '\0';
        rc = cdd_sem_try_lookup_symbol(env, tname, CDD_CST_SYMBOL_TYPEDEF,
                                       &tsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tsym && tsym->kind == CDD_CST_SYMBOL_TYPEDEF) {
          rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen, tname,
                                      t->length);
          if (rc != CDD_C_SUCCESS)
            return rc;
          have_type_noun = 1;
          i++;
          continue;
        }
      }

      /* Parameterized attribute/wrapper macros (`ALIGNED(16) char *p`,
         `LZMA_API(int) lzma_code(...)`, `NCURSES_EXPORT(char *) fn(...)`) */
      if (!have_type_noun && i + 2 < n &&
          toks[i + 1]->kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 1;
        int pd = 0;
        for (; rp < n; rp++) {
          if (toks[rp]->kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp]->kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
        }
        if (rp < n) {
          /* If another type noun follows `)`, `MACRO(...)` is an attribute like
             `ALIGNED(16)` — skip it (except conditional `IF_*(type)` prefixes
             like `IF_DESKTOP(long long) int`). Otherwise unwrap `MACRO(type)`!
           */
          if (!is_at_lp &&
              !(t->length > 3 && memcmp(t->start, "IF_", 3) == 0) &&
              rp + 1 < n) {
            int sub_td = 0;
            char sub_ty[128];
            size_t sub_ds = 0;
            rc = cdd_sem_extract_decl_specs(env, &toks[rp + 1], n - (rp + 1),
                                            &sub_td, sub_ty, sizeof(sub_ty),
                                            &sub_ds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sub_ty[0] != '\0') {
              i = rp + 1;
              continue;
            }
          }
          {
            int in_td = 0;
            char in_ty[128];
            size_t in_ds = 0;
            size_t ik;
            rc = cdd_sem_extract_decl_specs(env, &toks[i + 2], rp - (i + 2),
                                            &in_td, in_ty, sizeof(in_ty),
                                            &in_ds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (in_ty[0] != '\0') {
              if (is_at_lp) {
                rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                            "_Atomic", 7);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen, in_ty,
                                          strlen(in_ty));
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (ik = i + 2 + in_ds; ik < rp; ik++) {
                if (toks[ik]->kind == CDD_TOKEN_STAR) {
                  rc = cdd_sem_buf_append_tok(out_base_type, base_cap, &blen,
                                              "*", 1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              have_type_noun = 1;
              i = rp + 1;
              continue;
            }
          }
        }
      }

      /* Multi-token lookahead: skip unknown leading macro qualifiers
         (`MY_API const char *fn(...)`) when a valid type noun follows before
         declarator punctuation. */
      if (!have_type_noun && i + 1 < n &&
          toks[i + 1]->kind != CDD_TOKEN_LPAREN &&
          toks[i + 1]->kind != CDD_TOKEN_LBRACKET &&
          toks[i + 1]->kind != CDD_TOKEN_ASSIGN &&
          toks[i + 1]->kind != CDD_TOKEN_COMMA &&
          toks[i + 1]->kind != CDD_TOKEN_SEMICOLON &&
          toks[i + 1]->kind != CDD_TOKEN_STAR) {
        size_t lk;
        int later_noun = 0;
        for (lk = i + 1; lk < n && !later_noun; lk++) {
          const cdd_token_t *lt = toks[lk];
          if (lt->kind == CDD_TOKEN_LPAREN || lt->kind == CDD_TOKEN_LBRACKET ||
              lt->kind == CDD_TOKEN_ASSIGN || lt->kind == CDD_TOKEN_COMMA ||
              lt->kind == CDD_TOKEN_SEMICOLON || lt->kind == CDD_TOKEN_STAR) {
            break;
          }
          if (lt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
              lt->kind == CDD_TOKEN_KEYWORD_INT ||
              lt->kind == CDD_TOKEN_KEYWORD___INT128) {
            later_noun = 1;
          } else if (lt->kind == CDD_TOKEN_IDENTIFIER) {
            rc = cdd_sem_tok_in_table(
                lt, k_aggr, sizeof(k_aggr) / sizeof(k_aggr[0]), &later_noun);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!later_noun) {
              rc = cdd_sem_tok_in_table(lt, k_multi_nouns,
                                        sizeof(k_multi_nouns) /
                                            sizeof(k_multi_nouns[0]),
                                        &later_noun);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!later_noun) {
              rc = cdd_sem_tok_in_table(lt, k_single_nouns,
                                        sizeof(k_single_nouns) /
                                            sizeof(k_single_nouns[0]),
                                        &later_noun);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!later_noun && lt->length < 120) {
              char lnm[128];
              cdd_cst_symbol_t *ltsym = NULL;
              memcpy(lnm, lt->start, lt->length);
              lnm[lt->length] = '\0';
              rc = cdd_sem_try_lookup_symbol(env, lnm, CDD_CST_SYMBOL_TYPEDEF,
                                             &ltsym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ltsym)
                later_noun = 1;
            }
          }
        }
        if (later_noun) {
          i++;
          continue;
        }
      }
    }
    break;
  }

  if (!have_type_noun) {
    out_base_type[0] = '\0';
  }
  *out_decl_start = i;
  return CDD_C_SUCCESS;
}

/* Classifies pre-`{` tokens of a candidate aggregate declaration. */
cdd_c_error_t cdd_sem_classify_agg_header(const cdd_token_t *const *pre_toks,
                                          size_t n_pre, int *out_is_typedef,
                                          int *out_agg_kind, char *out_tag,
                                          size_t tag_cap) {
  size_t i;
  cdd_c_error_t rc;

  *out_is_typedef = 0;
  *out_agg_kind = 0;
  out_tag[0] = '\0';

  for (i = 0; i < n_pre; i++) {
    int skipped = 0;
    rc = cdd_sem_skip_attr(pre_toks, n_pre, &i, &skipped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped) {
      i--;
      continue;
    }
    if (pre_toks[i]->kind == CDD_TOKEN_LPAREN) {
      *out_agg_kind = -1;
      return CDD_C_SUCCESS;
    }
    if (pre_toks[i]->length == 7 &&
        memcmp(pre_toks[i]->start, "typedef", 7) == 0) {
      *out_is_typedef = 1;
    } else if (pre_toks[i]->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (pre_toks[i]->length == 5 &&
                memcmp(pre_toks[i]->start, "union", 5) == 0) ||
               (pre_toks[i]->length == 4 &&
                memcmp(pre_toks[i]->start, "enum", 4) == 0)) {
      if (pre_toks[i]->kind == CDD_TOKEN_KEYWORD_STRUCT)
        *out_agg_kind = 1;
      else if (pre_toks[i]->length == 5)
        *out_agg_kind = 2;
      else
        *out_agg_kind = 3;
      if (i + 1 < n_pre && pre_toks[i + 1]->kind == CDD_TOKEN_IDENTIFIER) {
        size_t max_l = tag_cap - 1;
        size_t nl =
            pre_toks[i + 1]->length < max_l ? pre_toks[i + 1]->length : max_l;
        memcpy(out_tag, pre_toks[i + 1]->start, nl);
        out_tag[nl] = '\0';
        i++;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses all member declarations inside a `struct` or `union` block into
 * `tag_sym->fields`.
 *
 * @param[in,out] env Active scope environment.
 * @param[in,out] tag_sym Struct or union tag symbol.
 * @param[in] body_block CST block node `{ ... }` of the struct/union.
 * @param[in,out] ctx Semantic scan state.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
sem_parse_record_fields(cdd_cst_scope_env_t *env, cdd_cst_symbol_t *tag_sym,
                        cdd_cst_node_t *body_block,
                        struct cdd_semantic_scan_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0; i < body_block->num_children; i++) {
    if (body_block->children[i].kind == CDD_CST_CHILD_NODE) {
      cdd_cst_node_t *mem_node = body_block->children[i].val.node;
      const cdd_token_t *mtoks[64] = {0};
      size_t mn = 0;
      cdd_cst_node_t *sub_blk = NULL;
      int is_td = 0;
      char btype[128];
      size_t dstart = 0;

      rc = cdd_sem_collect_direct_tokens(mem_node, mtoks, 64, &mn, &sub_blk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sub_blk != NULL) {
        cdd_cst_node_t *trail_cand = NULL;
        int consumed_next = 0;
        if (i + 1 < body_block->num_children &&
            body_block->children[i + 1].kind == CDD_CST_CHILD_NODE) {
          const cdd_token_t *ntoks[64] = {0};
          size_t nmn = 0;
          cdd_cst_node_t *nsub = NULL;
          int ntd = 0;
          char nbty[128];
          size_t nds = 0;
          rc = cdd_sem_collect_direct_tokens(
              body_block->children[i + 1].val.node, ntoks, 64, &nmn, &nsub);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_sem_extract_decl_specs(env, ntoks, nmn, &ntd, nbty,
                                          sizeof(nbty), &nds);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nsub == NULL && nbty[0] == '\0') {
            trail_cand = body_block->children[i + 1].val.node;
          }
        }
        rc = cdd_sem_analyze_aggregate_into(env, mem_node, trail_cand, tag_sym,
                                            ctx, &consumed_next);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (consumed_next > 0)
          i++;
        continue;
      }
      rc = cdd_sem_extract_decl_specs(env, mtoks, mn, &is_td, btype,
                                      sizeof(btype), &dstart);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (btype[0] == '\0' && mn >= 3 &&
          mtoks[0]->kind == CDD_TOKEN_IDENTIFIER &&
          (mtoks[1]->kind == CDD_TOKEN_STAR ||
           mtoks[1]->kind == CDD_TOKEN_IDENTIFIER)) {
        size_t bl = 0;
        rc = cdd_sem_buf_append_tok(btype, sizeof(btype), &bl,
                                    (const char *)mtoks[0]->start,
                                    mtoks[0]->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        dstart = 1;
      }
      if (btype[0] != '\0' && dstart < mn) {
        rc = cdd_sem_parse_declarator_list(env, btype, 0, tag_sym,
                                           &mtoks[dstart], mn - dstart, NULL);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/* Registers an aggregate tag, its member fields/enumerators, and declarators.
 */
cdd_c_error_t cdd_sem_register_aggregate_body(
    cdd_cst_scope_env_t *env, int is_typedef, int agg_kind, const char *raw_tag,
    cdd_cst_node_t *body_block, const cdd_token_t *const *post_toks,
    size_t n_post, cdd_cst_node_t *rec_decl, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx) {
  char tag_name[128];
  char full_tag_type[160];
  cdd_cst_symbol_t *tag_sym = NULL;
  cdd_c_error_t rc;

  if (raw_tag[0] == '\0') {
    CDD_SNPRINTF(tag_name, sizeof(tag_name), "__cdd_anon_tag_%d",
                 ctx->anon_tag_seq++);
  } else {
    CDD_SNPRINTF(tag_name, sizeof(tag_name), "%s", raw_tag);
  }

  if (agg_kind == 3) {
    rc = cdd_sem_register_typed_symbol(env, tag_name, CDD_CST_SYMBOL_ENUM_TAG,
                                       "int", rec_decl, &tag_sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = sem_parse_enum_block(env, body_block, rec_decl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (raw_tag[0] == '\0') {
      CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "int");
    } else {
      CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "enum %s", tag_name);
    }
  } else {
    int is_union = (agg_kind == 2);
    enum cdd_cst_symbol_kind_t tkind =
        is_union ? CDD_CST_SYMBOL_UNION_TAG : CDD_CST_SYMBOL_STRUCT_TAG;
    CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "%s %s",
                 is_union ? "union" : "struct", tag_name);
    rc = cdd_sem_register_typed_symbol(env, tag_name, tkind, full_tag_type,
                                       rec_decl, &tag_sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = sem_parse_record_fields(env, tag_sym, body_block, ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  {
    cdd_cst_field_info_t *prev_tail = field_owner ? field_owner->fields : NULL;
    while (prev_tail && prev_tail->next)
      prev_tail = prev_tail->next;
    if (n_post > 0) {
      rc = cdd_sem_parse_declarator_list(
          env, full_tag_type, field_owner ? 0 : is_typedef, field_owner,
          post_toks, n_post, rec_decl);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (field_owner != NULL && agg_kind != 3 &&
        (raw_tag[0] == '\0' || strncmp(raw_tag, "_cdd_anon_", 10) == 0 ||
         strncmp(raw_tag, "__cdd_anon_tag_", 15) == 0) &&
        tag_sym->fields != NULL &&
        (prev_tail ? prev_tail->next : field_owner->fields) == NULL) {
      rc = cdd_cst_symbol_add_field(field_owner, "", full_tag_type, 0, 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;
}

/* Analyzes a `struct`/`union`/`enum` aggregate declaration. */
cdd_c_error_t cdd_sem_analyze_aggregate_into(
    cdd_cst_scope_env_t *env, cdd_cst_node_t *node,
    cdd_cst_node_t *trailing_node, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx, int *out_consumed_next) {
  const cdd_token_t *pre_toks[32];
  const cdd_token_t *post_toks[64];
  size_t n_pre = 0;
  size_t n_post = 0;
  cdd_cst_node_t *body_block = NULL;
  size_t i;
  int seen_block = 0;
  int is_typedef = 0;
  int agg_kind = 0;
  char tag_name[121];
  cdd_cst_node_t *rec_decl = ctx->is_external ? NULL : node;
  cdd_c_error_t rc;

  *out_consumed_next = 0;

  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      if (node->children[i].val.node->kind == CDD_CST_BLOCK && !seen_block) {
        body_block = node->children[i].val.node;
        seen_block = 1;
      }
    } else {
      cdd_token_t *t = node->children[i].val.token;
      if (t->length == 0)
        continue;
      if (!seen_block) {
        if (n_pre < 32)
          pre_toks[n_pre++] = t;
      } else if (n_post < 64) {
        post_toks[n_post++] = t;
      }
    }
  }

  rc = cdd_sem_classify_agg_header(pre_toks, n_pre, &is_typedef, &agg_kind,
                                   tag_name, sizeof(tag_name));
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (agg_kind < 0) {
    *out_consumed_next = -1;
    return CDD_C_SUCCESS;
  }
  if (agg_kind == 0)
    return CDD_C_SUCCESS;

  if (n_post == 0 && trailing_node && trailing_node->kind == CDD_CST_UNKNOWN) {
    cdd_cst_node_t *dummy_blk = NULL;
    rc = cdd_sem_collect_direct_tokens(trailing_node, post_toks, 64, &n_post,
                                       &dummy_blk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_consumed_next = 1;
  }

  return cdd_sem_register_aggregate_body(env, is_typedef, agg_kind, tag_name,
                                         body_block, post_toks, n_post,
                                         rec_decl, field_owner, ctx);
}

/* Records formal parameter canonical C types onto `fn_sym->fields`. */
cdd_c_error_t
cdd_sem_record_fn_param_types(cdd_cst_scope_env_t *env,
                              cdd_cst_symbol_t *fn_sym,
                              const cdd_token_t *const *param_toks, size_t n) {
  static const char *const k_quals[] = {"const", "volatile", "restrict",
                                        "__restrict"};
  size_t pos = 0;
  size_t comma = 0;
  cdd_c_error_t rc;

  if (n == 1 && param_toks[0]->length == 4 &&
      memcmp(param_toks[0]->start, "void", 4) == 0) {
    return CDD_C_SUCCESS;
  }

  for (pos = 0; pos < n; pos = comma + 1) {
    size_t comma_pos = n;
    int depth = 0;
    size_t k;
    int is_td = 0;
    char btype[128];
    char ptype[256];
    char pname[128];
    size_t dstart = 0;
    size_t plen = 0;
    int ptr_cnt = 0;

    for (k = pos; k < n; k++) {
      if (param_toks[k]->kind == CDD_TOKEN_LPAREN ||
          param_toks[k]->kind == CDD_TOKEN_LBRACKET)
        depth++;
      else if ((param_toks[k]->kind == CDD_TOKEN_RPAREN ||
                param_toks[k]->kind == CDD_TOKEN_RBRACKET) &&
               depth > 0)
        depth--;
      else if (depth == 0 && param_toks[k]->kind == CDD_TOKEN_COMMA) {
        comma_pos = k;
        break;
      }
    }
    comma = comma_pos;
    if (param_toks[pos]->kind == CDD_TOKEN_DOT)
      break;

    rc = cdd_sem_extract_decl_specs(env, &param_toks[pos], comma - pos, &is_td,
                                    btype, sizeof(btype), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (btype[0] == '\0' && param_toks[pos]->kind == CDD_TOKEN_IDENTIFIER) {
      size_t bl = 0;
      rc = cdd_sem_buf_append_tok(btype, sizeof(btype), &bl,
                                  (const char *)param_toks[pos]->start,
                                  param_toks[pos]->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      dstart = 1;
    }
    if (btype[0] != '\0') {
      int p;
      int pdep = 0;
      pname[0] = '\0';
      ptype[0] = '\0';
      for (k = pos + dstart; k < comma; k++) {
        enum cdd_token_kind_t tk = param_toks[k]->kind;
        if (tk == CDD_TOKEN_LPAREN)
          pdep++;
        else if (tk == CDD_TOKEN_RPAREN && pdep > 0)
          pdep--;
        else if (pdep == 0) {
          if (tk == CDD_TOKEN_STAR) {
            ptr_cnt++;
          } else if (tk == CDD_TOKEN_LBRACKET) {
            ptr_cnt++;
            while (k < comma && param_toks[k]->kind != CDD_TOKEN_RBRACKET)
              k++;
          } else if (tk == CDD_TOKEN_IDENTIFIER) {
            int is_q = 0;
            rc = cdd_sem_tok_in_table(param_toks[k], k_quals,
                                      sizeof(k_quals) / sizeof(k_quals[0]),
                                      &is_q);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_q) {
              size_t plen_raw = param_toks[k]->length;
              size_t plen_max = sizeof(pname) - 1u;
              size_t nl = (size_t)(plen_raw < plen_max) * plen_raw +
                          (size_t)(plen_raw >= plen_max) * plen_max;
              memcpy(pname, param_toks[k]->start, nl);
              pname[nl] = '\0';
            }
          }
        }
      }
      rc = cdd_sem_buf_append_tok(ptype, sizeof(ptype), &plen, btype,
                                  strlen(btype));
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (p = 0; p < ptr_cnt; p++) {
        rc = cdd_sem_buf_append_tok(ptype, sizeof(ptype), &plen, "*", 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = cdd_cst_symbol_add_field(fn_sym, pname, ptype, 0, 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/* Attempts to recognize a function definition signature in `ftoks[0..fn)`. */
cdd_c_error_t cdd_sem_try_register_fn_tokens(cdd_cst_scope_env_t *env,
                                             const cdd_token_t *const *ftoks,
                                             size_t fn,
                                             cdd_cst_node_t *decl_node,
                                             int *out_is_fn, size_t *out_lparen,
                                             size_t *out_rparen) {
  size_t lparen_idx = 0;
  size_t rparen_idx = 0;
  int is_real_fn = 0;
  cdd_c_error_t rc;

  *out_is_fn = 0;
  *out_lparen = 0;
  *out_rparen = 0;

  if (fn >= 3) {
    int is_ctrl = 0;
    int has_eq = 0;
    size_t k;
    rc = cdd_sem_is_control_kw(ftoks[0], &is_ctrl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = 0; k < fn; k++) {
      if (ftoks[k]->kind == CDD_TOKEN_ASSIGN) {
        has_eq = 1;
        break;
      }
    }
    if (!is_ctrl && !has_eq) {
      for (k = 0; k < fn; k++) {
        int is_sk = 0;
        rc = cdd_sem_skip_attr(ftoks, fn, &k, &is_sk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_sk) {
          k--;
          continue;
        }
        if (ftoks[k]->kind == CDD_TOKEN_LPAREN) {
          int depth = 0;
          size_t m;
          size_t cand_rp = 0;
          int prev_is_id =
              (k > 0 && ftoks[k - 1]->kind == CDD_TOKEN_IDENTIFIER);
          for (m = k; m < fn; m++) {
            if (ftoks[m]->kind == CDD_TOKEN_LPAREN)
              depth++;
            else if (ftoks[m]->kind == CDD_TOKEN_RPAREN) {
              depth--;
              if (depth == 0) {
                cand_rp = m;
                break;
              }
            }
          }
          if (cand_rp > k) {
            if (prev_is_id) {
              lparen_idx = k;
              rparen_idx = cand_rp;
              is_real_fn = 1;
            }
            k = cand_rp;
          }
        }
      }
    }
  }
  if (is_real_fn) {
    int is_td = 0;
    char ret_type[128];
    size_t dstart = 0;
    size_t k;
    size_t rlen;
    char fname[128];
    size_t fnl;

    rc = cdd_sem_extract_decl_specs(env, ftoks, lparen_idx - 1, &is_td,
                                    ret_type, sizeof(ret_type), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ret_type[0] == '\0') {
      CDD_SNPRINTF(ret_type, sizeof(ret_type), "int");
    }
    rlen = strlen(ret_type);
    {
      static const char *const k_post_cvr[] = {
          "const",        "__const",  "__const__",  "volatile",    "__volatile",
          "__volatile__", "restrict", "__restrict", "__restrict__"};
      int saw_ptr = (strchr(ret_type, '*') != NULL);
      for (k = dstart; k < lparen_idx - 1; k++) {
        int is_sk = 0;
        rc = cdd_sem_skip_attr(ftoks, lparen_idx - 1, &k, &is_sk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_sk) {
          k--;
          continue;
        }
        if (ftoks[k]->kind == CDD_TOKEN_STAR) {
          rc =
              cdd_sem_buf_append_tok(ret_type, sizeof(ret_type), &rlen, "*", 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          saw_ptr = 1;
        } else if (saw_ptr && ftoks[k]->kind == CDD_TOKEN_IDENTIFIER) {
          int is_cvr = 0;
          rc = cdd_sem_tok_in_table(ftoks[k], k_post_cvr,
                                    sizeof(k_post_cvr) / sizeof(k_post_cvr[0]),
                                    &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cvr) {
            rc = cdd_sem_buf_append_tok(ret_type, sizeof(ret_type), &rlen,
                                        (const char *)ftoks[k]->start,
                                        ftoks[k]->length);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
    fnl = ftoks[lparen_idx - 1]->length < 127 ? ftoks[lparen_idx - 1]->length
                                              : 127;
    memcpy(fname, ftoks[lparen_idx - 1]->start, fnl);
    fname[fnl] = '\0';
    {
      cdd_cst_symbol_t *fsym = NULL;
      rc = cdd_sem_register_typed_symbol(env, fname, CDD_CST_SYMBOL_FUNCTION,
                                         ret_type, decl_node, &fsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rparen_idx > lparen_idx + 1) {
        rc = cdd_sem_record_fn_param_types(env, fsym, &ftoks[lparen_idx + 1],
                                           rparen_idx - lparen_idx - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    *out_is_fn = 1;
    *out_lparen = lparen_idx;
    *out_rparen = rparen_idx;
  }
  return CDD_C_SUCCESS;
}
