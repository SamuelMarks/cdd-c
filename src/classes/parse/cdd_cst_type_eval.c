/**
 * @file cdd_cst_type_eval.c
 * @brief Concrete Syntax Tree (CST) type eval implementation and utilities.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_cst_type_eval.h"
#include "c_cdd_export.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef CDD_BUILD_TESTS
/** @brief Deterministic fault-injection counter for CST type-eval helpers. */
C_CDD_EXPORT int g_cdd_te_fail_step = 0;
#endif

/*
 * @brief Evaluates the byte size and alignment of a C primitive type under a
 * target ABI model.
 *
 * @param[in] type_name Canonical C primitive type name string.
 * @param[in] abi Target ABI data model (ILP32, LLP64, LP64).
 * @param[out] out_info Output structure receiving size and alignment in bytes.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_NOT_FOUND if unknown, or
 * CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
cdd_c_error_t cdd_cst_eval_primitive_type(const char *type_name,
                                          enum cdd_cst_abi_model_t abi,
                                          cdd_cst_type_info_t *out_info) {
  C_CDD_LOG_DEBUG("eval_primitive_type called with: %s", type_name);
  if (!type_name || !out_info)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (strcmp(type_name, "char") == 0 || strcmp(type_name, "signed char") == 0 ||
      strcmp(type_name, "unsigned char") == 0 ||
      strcmp(type_name, "_Bool") == 0 || strcmp(type_name, "bool") == 0) {
    out_info->size = 1;
    out_info->alignment = 1;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "short") == 0 ||
      strcmp(type_name, "unsigned short") == 0) {
    out_info->size = 2;
    out_info->alignment = 2;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "int") == 0 || strcmp(type_name, "unsigned int") == 0) {
    out_info->size = 4;
    out_info->alignment = 4;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "long") == 0 ||
      strcmp(type_name, "unsigned long") == 0) {
    if (abi == CDD_CST_ABI_ILP32 || abi == CDD_CST_ABI_LLP64) {
      out_info->size = 4;
      out_info->alignment = 4;
    } else {
      out_info->size = 8;
      out_info->alignment = 8;
    }
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "long long") == 0 ||
      strcmp(type_name, "unsigned long long") == 0) {
    out_info->size = 8;
    out_info->alignment = 8;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "float") == 0) {
    out_info->size = 4;
    out_info->alignment = 4;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "double") == 0) {
    out_info->size = 8;
    out_info->alignment = 8;
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "long double") == 0) {
    if (abi == CDD_CST_ABI_ILP32) {
      out_info->size = 8;
      out_info->alignment = 4;
    } else if (abi == CDD_CST_ABI_LLP64) {
      out_info->size = 8;
      out_info->alignment = 8;
    } else {
      out_info->size = 16;
      out_info->alignment = 16;
    }
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "void *") == 0 || strcmp(type_name, "ptr") == 0) {
    if (abi == CDD_CST_ABI_ILP32) {
      out_info->size = 4;
      out_info->alignment = 4;
    } else {
      out_info->size = 8;
      out_info->alignment = 8;
    }
    return CDD_C_SUCCESS;
  }

  if (strcmp(type_name, "__int128") == 0 ||
      strcmp(type_name, "unsigned __int128") == 0 ||
      strcmp(type_name, "cdd_int128_t") == 0 ||
      strcmp(type_name, "cdd_uint128_t") == 0) {
    out_info->size = 16;
    out_info->alignment = 16;
    return CDD_C_SUCCESS;
  }

  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Non-fatal primitive evaluation helper setting `*out_matched = 1` when
 * `type_name` is a known C primitive.
 *
 * @param[in] type_name Candidate primitive type string.
 * @param[in] abi Target ABI model.
 * @param[out] out_info Output size and alignment when matched.
 * @param[out] out_matched Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t te_try_eval_primitive(const char *type_name,
                                           enum cdd_cst_abi_model_t abi,
                                           cdd_cst_type_info_t *out_info,
                                           int *out_matched) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_matched = 0;
  rc = cdd_cst_eval_primitive_type(type_name, abi, out_info);
  if (rc == CDD_C_SUCCESS) {
    *out_matched = 1;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Non-fatal scope environment lookup setting `*out_sym = NULL` when
 * absent.
 *
 * @param[in] env Scope environment.
 * @param[in] name Symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[out] out_sym Receives found symbol pointer, or NULL if absent.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t te_try_lookup_env(cdd_cst_scope_env_t *env,
                                       const char *name,
                                       enum cdd_cst_symbol_kind_t kind,
                                       cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  rc = cdd_cst_scope_lookup_symbol(env, name, kind, out_sym);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_sym = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Non-fatal lexical scope lookup setting `*out_sym = NULL` when absent.
 *
 * @param[in] scope Starting lexical scope (may be NULL).
 * @param[in] name Symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[out] out_sym Receives found symbol pointer, or NULL if absent.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t te_try_lookup_scope(const cdd_cst_scope_t *scope,
                                         const char *name,
                                         enum cdd_cst_symbol_kind_t kind,
                                         cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  if (!scope)
    return CDD_C_SUCCESS;
  rc = cdd_cst_scope_lookup_in_scope(scope, name, kind, out_sym);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_sym = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves a type name (or typedef chain) to its primitive/pointer ABI
 * size and alignment.
 *
 * @param[in] env Non-null active scope environment.
 * @param[in] type_name Non-null type name to evaluate.
 * @param[in] is_pointer Non-zero if explicit pointer declarator was present.
 * @param[in] abi Target ABI model.
 * @param[out] out_info Evaluated size and alignment.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t eval_named_or_typedef(cdd_cst_scope_env_t *env,
                                           const char *type_name,
                                           int is_pointer,
                                           enum cdd_cst_abi_model_t abi,
                                           cdd_cst_type_info_t *out_info) {
  const char *cur = type_name;
  int hops = 0;
  cdd_c_error_t rc;

  if (is_pointer) {
    return cdd_cst_eval_primitive_type("ptr", abi, out_info);
  }
  while (hops < 8) {
    size_t len = strlen(cur);
    cdd_cst_symbol_t *sym = NULL;
    int matched = 0;
    if (cur[len - 1] == '*') {
      return cdd_cst_eval_primitive_type("ptr", abi, out_info);
    }
    rc = te_try_eval_primitive(cur, abi, out_info, &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched)
      return CDD_C_SUCCESS;

    rc = te_try_lookup_env(env, cur, CDD_CST_SYMBOL_TYPEDEF, &sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sym && sym->kind == CDD_CST_SYMBOL_TYPEDEF && sym->type_str) {
      cur = sym->type_str;
      hops++;
      continue;
    }
    break;
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Extracts the normalized type name and pointer indicator from a CST
 * type node.
 *
 * @param[in] node CST node representing the type specifier.
 * @param[out] out_name Pointer to receive the allocated type name string.
 * @param[out] is_pointer Pointer to receive 1 if pointer declarator `*` is
 * present, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t extract_type_name(cdd_cst_node_t *node, char **out_name,
                                       int *is_pointer) {
  size_t i;
  char buf[256];
  size_t buf_len = 0;
  int ptr_count = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  buf[0] = '\0';
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *tok = node->children[i].val.token;
      if (tok->kind == CDD_TOKEN_STAR) {
        ptr_count++;
      } else if (tok->kind == CDD_TOKEN_IDENTIFIER ||
                 tok->kind == CDD_TOKEN_KEYWORD_INT ||
                 tok->kind == CDD_TOKEN_KEYWORD___INT128) {
        if (buf_len > 0 && buf_len + 1 < sizeof(buf)) {
          buf[buf_len++] = ' ';
          buf[buf_len] = '\0';
        }
        if (buf_len + tok->length < sizeof(buf)) {
          memcpy(buf + buf_len, tok->start, tok->length);
          buf_len += tok->length;
          buf[buf_len] = '\0';
        }
      }
    }
  }

  *is_pointer = (ptr_count > 0) ? 1 : 0;

  if (buf_len > 0) {
    char *ret = (char *)C_CDD_MALLOC(buf_len + 1);
    if (!ret) {
      C_CDD_LOG_DEBUG("ENOMEM: OOM");
      return CDD_C_ERROR_MEMORY;
    }
    memcpy(ret, buf, buf_len + 1);
    *out_name = ret;
    return CDD_C_SUCCESS;
  }

  return CDD_C_ERROR_NOT_FOUND;
}

/*
 * @brief Evaluates `sizeof` for a CST type node under the specified ABI model.
 *
 * @param[in] env Active lexical scope environment.
 * @param[in] type_node CST node representing the type specifier.
 * @param[in] abi Target ABI data model.
 * @param[out] out_size Output pointer receiving the evaluated byte size.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_eval_sizeof(cdd_cst_scope_env_t *env,
                                  cdd_cst_node_t *type_node,
                                  enum cdd_cst_abi_model_t abi,
                                  size_t *out_size) {
  char *name = NULL;
  int is_pointer = 0;
  cdd_c_error_t rc;
  cdd_cst_type_info_t info;

  if (!env || !type_node || !out_size)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = extract_type_name(type_node, &name, &is_pointer);
  if (rc != CDD_C_SUCCESS) {
    *out_size = 0;
    return rc;
  }

  rc = eval_named_or_typedef(env, name, is_pointer, abi, &info);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(name);
    *out_size = 0;
    return rc;
  }
  C_CDD_FREE(name);

  *out_size = info.size;
  return CDD_C_SUCCESS;
}

/*
 * @brief Evaluates `alignof` for a CST type node under the specified ABI model.
 *
 * @param[in] env Active lexical scope environment.
 * @param[in] type_node CST node representing the type specifier.
 * @param[in] abi Target ABI data model.
 * @param[out] out_align Output pointer receiving the evaluated byte alignment.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_eval_alignof(cdd_cst_scope_env_t *env,
                                   cdd_cst_node_t *type_node,
                                   enum cdd_cst_abi_model_t abi,
                                   size_t *out_align) {
  char *name = NULL;
  int is_pointer = 0;
  cdd_c_error_t rc;
  cdd_cst_type_info_t info;

  if (!env || !type_node || !out_align)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = extract_type_name(type_node, &name, &is_pointer);
  if (rc != CDD_C_SUCCESS) {
    *out_align = 0;
    return rc;
  }

  rc = eval_named_or_typedef(env, name, is_pointer, abi, &info);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(name);
    *out_align = 0;
    return rc;
  }
  C_CDD_FREE(name);

  *out_align = info.alignment;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` matches any string in `table[0..count)`.
 *
 * @param[in] tok Token to compare.
 * @param[in] table Array of null-terminated strings.
 * @param[in] count Number of entries in `table`.
 * @param[out] out_eq Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_tok_in_table(const cdd_token_t *tok,
                                     const char *const *table, size_t count,
                                     int *out_eq) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_eq = 0;
  for (i = 0; i < count; i++) {
    size_t l = strlen(table[i]);
    if (tok->length == l && memcmp(tok->start, table[i], l) == 0) {
      *out_eq = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Copies a null-terminated string safely into `dst[0..cap)`.
 *
 * @param[out] dst Non-null destination buffer (`cap > 0`).
 * @param[in] cap Buffer capacity.
 * @param[in] src Non-null source string.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_copy_str(char *dst, size_t cap, const char *src) {
  size_t len = strlen(src);
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len >= cap)
    len = cap - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes a C type string according to `mode` (stripping top-level
 * qualifiers and/or decaying array `[N]` bounds to `*`).
 *
 * @param[in,out] type_buf Buffer containing the C type string to normalize.
 * @param[in] cap Capacity of `type_buf`.
 * @param[in] mode Evaluation mode (`cdd_cst_type_eval_mode_t`).
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_normalize_type_mode(char *type_buf, size_t cap,
                                            int mode) {
  static const char *const k_cvr_pre[] = {"const ", "volatile ", "restrict ",
                                          "__restrict "};
  size_t len;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (mode == CDD_CST_TYPE_MODE_EXACT)
    return CDD_C_SUCCESS;

  len = strlen(type_buf);
  if (mode == CDD_CST_TYPE_MODE_RVALUE && len > 2 && type_buf[len - 1] == ']') {
    char *lb = strchr(type_buf, '[');
    if (lb && (size_t)(lb - type_buf) + 3 < cap) {
      size_t p_len = (size_t)(lb - type_buf);
      type_buf[p_len] = ' ';
      type_buf[p_len + 1] = '*';
      type_buf[p_len + 2] = '\0';
    }
  }

  /* Strip top-level cvr qualifiers only when not qualifying a pointee */
  if (strchr(type_buf, '*') == NULL) {
    int changed = 1;
    while (changed) {
      size_t q;
      changed = 0;
      for (q = 0; q < sizeof(k_cvr_pre) / sizeof(k_cvr_pre[0]); q++) {
        size_t ql = strlen(k_cvr_pre[q]);
        if (strncmp(type_buf, k_cvr_pre[q], ql) == 0) {
          memmove(type_buf, type_buf + ql, strlen(type_buf + ql) + 1);
          changed = 1;
          break;
        }
      }
    }
  } else if (strlen(type_buf) > 6 &&
             strcmp(type_buf + strlen(type_buf) - 6, " const") == 0) {
    type_buf[strlen(type_buf) - 6] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tokens[0..n)` forms a valid C type-name (`int`, `char *`,
 * `struct S`, `my_typedef_t`, `int[4]`) rather than a value expression.
 *
 * @param[in] scope Active lexical scope for typedef lookup.
 * @param[in] tokens Token pointer slice (`n > 0`).
 * @param[in] n Number of tokens.
 * @param[out] out_type Buffer receiving the formatted type if matched.
 * @param[in] cap Buffer capacity.
 * @param[out] out_matched Receives 1 if `tokens` is a type name, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_try_parse_type_name(const cdd_cst_scope_t *scope,
                                            const cdd_token_t *const *tokens,
                                            size_t n, char *out_type,
                                            size_t cap, int *out_matched) {
  static const char *const k_type_words[] = {"void",
                                             "char",
                                             "short",
                                             "int",
                                             "long",
                                             "float",
                                             "double",
                                             "signed",
                                             "unsigned",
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
                                             "__int128",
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
  static const char *const k_quals[] = {
      "const",        "__const",  "__const__",  "volatile",     "__volatile",
      "__volatile__", "restrict", "__restrict", "__restrict__", "_Atomic"};
  static const char *const k_aggr[] = {"union", "enum"};
  size_t i = 0;
  int has_noun = 0;
  size_t blen = 0;
  cdd_c_error_t rc;

  *out_matched = 0;
  out_type[0] = '\0';

  while (i < n) {
    const cdd_token_t *t = tokens[i];
    int m = 0;

    rc = te_tok_in_table(t, k_aggr, sizeof(k_aggr) / sizeof(k_aggr[0]), &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_KEYWORD_STRUCT || m) {
      if (i + 1 >= n || tokens[i + 1]->kind != CDD_TOKEN_IDENTIFIER)
        return CDD_C_SUCCESS;
      if (blen > 0 && blen + 1 < cap)
        out_type[blen++] = ' ';
      if (blen + t->length + 1 + tokens[i + 1]->length < cap) {
        memcpy(out_type + blen, t->start, t->length);
        blen += t->length;
        out_type[blen++] = ' ';
        memcpy(out_type + blen, tokens[i + 1]->start, tokens[i + 1]->length);
        blen += tokens[i + 1]->length;
        out_type[blen] = '\0';
      }
      has_noun = 1;
      i += 2;
      continue;
    }

    if (t->kind == CDD_TOKEN_KEYWORD_INT ||
        t->kind == CDD_TOKEN_KEYWORD___INT128 ||
        t->kind == CDD_TOKEN_IDENTIFIER) {
      int matched_word = 0;
      rc = te_tok_in_table(t, k_quals, sizeof(k_quals) / sizeof(k_quals[0]),
                           &matched_word);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!matched_word) {
        rc = te_tok_in_table(t, k_type_words,
                             sizeof(k_type_words) / sizeof(k_type_words[0]),
                             &matched_word);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (matched_word)
          has_noun = 1;
      }
      if (!matched_word && !has_noun && scope && t->length < 120) {
        char idbuf[128];
        cdd_cst_symbol_t *tsym = NULL;
        memcpy(idbuf, t->start, t->length);
        idbuf[t->length] = '\0';
        rc = te_try_lookup_scope(scope, idbuf, CDD_CST_SYMBOL_TYPEDEF, &tsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tsym && tsym->kind == CDD_CST_SYMBOL_TYPEDEF) {
          matched_word = 1;
          has_noun = 1;
        }
      }
      if (matched_word) {
        if (blen > 0 && blen + 1 < cap)
          out_type[blen++] = ' ';
        if (blen + t->length < cap) {
          memcpy(out_type + blen, t->start, t->length);
          blen += t->length;
          out_type[blen] = '\0';
        }
        i++;
        continue;
      }
    }

    if (has_noun && t->kind == CDD_TOKEN_STAR) {
      if (blen > 0 && out_type[blen - 1] != '*' && blen + 1 < cap)
        out_type[blen++] = ' ';
      if (blen + 1 < cap) {
        out_type[blen++] = '*';
        out_type[blen] = '\0';
      }
      i++;
      continue;
    }

    if (has_noun && t->kind == CDD_TOKEN_LBRACKET) {
      while (i < n) {
        if (blen + tokens[i]->length < cap) {
          memcpy(out_type + blen, tokens[i]->start, tokens[i]->length);
          blen += tokens[i]->length;
          out_type[blen] = '\0';
        }
        if (tokens[i]->kind == CDD_TOKEN_RBRACKET) {
          i++;
          break;
        }
        i++;
      }
      continue;
    }

    return CDD_C_SUCCESS;
  }

  if (has_noun)
    *out_matched = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates the type of a single numeric literal token.
 *
 * @param[in] tok Numeric literal token.
 * @param[out] out_type Destination buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_eval_number_literal(const cdd_token_t *tok,
                                            char *out_type, size_t cap) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t j;
  int is_hex = (len > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'));
  int is_flt = 0;
  int has_u = 0;
  int l_cnt = 0;

  for (j = 0; j < len; j++) {
    char c = s[j];
    if (c == '.' || (is_hex && (c == 'p' || c == 'P')) ||
        (!is_hex && (c == 'e' || c == 'E'))) {
      is_flt = 1;
    }
  }
  if (is_flt) {
    char last = s[len - 1];
    if (last == 'f' || last == 'F') {
      return te_copy_str(out_type, cap, "float");
    }
    if (last == 'l' || last == 'L') {
      return te_copy_str(out_type, cap, "long double");
    }
    return te_copy_str(out_type, cap, "double");
  }
  for (j = len; j > 0; j--) {
    char c = s[j - 1];
    if (c == 'u' || c == 'U')
      has_u = 1;
    else if (c == 'l' || c == 'L')
      l_cnt++;
    else
      break;
  }
  if (l_cnt >= 2) {
    return te_copy_str(out_type, cap,
                       has_u ? "unsigned long long" : "long long");
  }
  if (l_cnt == 1) {
    return te_copy_str(out_type, cap, has_u ? "unsigned long" : "long");
  }
  return te_copy_str(out_type, cap, has_u ? "unsigned int" : "int");
}

/**
 * @brief Ranks arithmetic types for C usual arithmetic conversions.
 *
 * @param[in] t Canonical C type string.
 * @param[out] out_rank Numeric conversion rank.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_arith_rank(const char *t, int *out_rank) {
  static const struct {
    const char *name;
    int rank;
  } k_ranks[] = {{"long double", 100},
                 {"double", 90},
                 {"float", 80},
                 {"cdd_uint128_t", 75},
                 {"cdd_int128_t", 70},
                 {"unsigned long long", 65},
                 {"unsigned __int64", 65},
                 {"uint64_t", 65},
                 {"uintptr_t", 65},
                 {"long long", 60},
                 {"__int64", 60},
                 {"int64_t", 60},
                 {"intptr_t", 60},
                 {"size_t", 55},
                 {"ssize_t", 55},
                 {"ptrdiff_t", 55},
                 {"off_t", 55},
                 {"unsigned long", 55},
                 {"long", 50},
                 {"unsigned int", 45}};
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_rank = 40;
  for (i = 0; i < sizeof(k_ranks) / sizeof(k_ranks[0]); i++) {
    if (strcmp(t, k_ranks[i].name) == 0) {
      *out_rank = k_ranks[i].rank;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up a symbol matching an exact `cdd_cst_symbol_kind_t` walking
 * outward from `scope`, bypassing same-named symbols of other kinds (such as a
 * local variable shadowing a global `typedef`).
 *
 * @param[in] scope Starting lexical scope (may be NULL).
 * @param[in] name Exact symbol identifier.
 * @param[in] kind Exact symbol kind to match.
 * @param[out] out_sym Receives matching symbol pointer, or NULL if absent.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_lookup_exact_kind_scope(const cdd_cst_scope_t *scope,
                                                const char *name,
                                                enum cdd_cst_symbol_kind_t kind,
                                                cdd_cst_symbol_t **out_sym) {
  const cdd_cst_scope_t *curr = scope;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  while (curr) {
    cdd_cst_symbol_t *sym = curr->symbols;
    while (sym) {
      if (sym->kind == kind && strcmp(sym->name, name) == 0) {
        *out_sym = sym;
        return CDD_C_SUCCESS;
      }
      sym = sym->next;
    }
    curr = curr->parent;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Searches `tsym->fields` for `fname`, recursing into unnamed C11
 * anonymous `struct`/`union` member aggregates (`fi->name[0] == '\0'`).
 *
 * @param[in] scope Active lexical scope for resolving anonymous aggregate tags.
 * @param[in] tsym Aggregate tag symbol (`struct` or `union`).
 * @param[in] fname Target member field identifier.
 * @param[out] out_type Destination buffer receiving member C type on match.
 * @param[in] cap Destination buffer capacity.
 * @param[out] out_found Set to 1 if member was found, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_find_field_in_tag(const cdd_cst_scope_t *scope,
                                          const cdd_cst_symbol_t *tsym,
                                          const char *fname, char *out_type,
                                          size_t cap, int *out_found) {
  const cdd_cst_field_info_t *fi;
  cdd_c_error_t rc;

  *out_found = 0;
  for (fi = tsym->fields; fi != NULL; fi = fi->next) {
    if (fi->name[0] != '\0' && strcmp(fi->name, fname) == 0) {
      *out_found = 1;
      return te_copy_str(out_type, cap, fi->type_str);
    }
  }
  for (fi = tsym->fields; fi != NULL; fi = fi->next) {
    if (fi->name[0] == '\0' && (strncmp(fi->type_str, "struct ", 7) == 0 ||
                                strncmp(fi->type_str, "union ", 6) == 0)) {
      int sub_un = (strncmp(fi->type_str, "union ", 6) == 0);
      const char *sub_tag = fi->type_str + (sub_un ? 6 : 7);
      enum cdd_cst_symbol_kind_t sub_tk =
          sub_un ? CDD_CST_SYMBOL_UNION_TAG : CDD_CST_SYMBOL_STRUCT_TAG;
      cdd_cst_symbol_t *sub_sym = NULL;
      rc = te_lookup_exact_kind_scope(scope, sub_tag, sub_tk, &sub_sym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sub_sym != NULL) {
        rc = te_find_field_in_tag(scope, sub_sym, fname, out_type, cap,
                                  out_found);
        if (rc != CDD_C_SUCCESS || *out_found)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves member access (`cur_type.field` or `cur_type->field`) using
 * struct/union layouts in `env` / `scope`.
 *
 * @param[in] env Scope environment.
 * @param[in] scope Active scope.
 * @param[in,out] cur_type Buffer holding current base type; updated to member
 * type on match.
 * @param[in] cap Buffer capacity.
 * @param[in] field_tok Identifier token of member field.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_resolve_member(const cdd_cst_scope_env_t *env,
                                       const cdd_cst_scope_t *scope,
                                       char *cur_type, size_t cap,
                                       const cdd_token_t *field_tok) {
  char work[160];
  char fname[128];
  size_t flen;
  int hops = 0;
  cdd_c_error_t rc;

  if (!env || field_tok->length >= 127) {
    return te_copy_str(cur_type, cap, "int");
  }

  flen = field_tok->length;
  memcpy(fname, field_tok->start, flen);
  fname[flen] = '\0';
  rc = te_copy_str(work, sizeof(work), cur_type);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (hops < 8) {
    size_t wl = strlen(work);
    while (wl > 0 && (work[wl - 1] == '*' || work[wl - 1] == ' '))
      work[--wl] = '\0';
    if (strncmp(work, "const ", 6) == 0)
      memmove(work, work + 6, strlen(work + 6) + 1);

    if (strncmp(work, "struct ", 7) == 0 || strncmp(work, "union ", 6) == 0) {
      int is_un = (strncmp(work, "union ", 6) == 0);
      const char *tag = work + (is_un ? 6 : 7);
      enum cdd_cst_symbol_kind_t tk =
          is_un ? CDD_CST_SYMBOL_UNION_TAG : CDD_CST_SYMBOL_STRUCT_TAG;
      cdd_cst_symbol_t *tsym = NULL;
      rc = te_try_lookup_scope(scope, tag, tk, &tsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (tsym) {
        int found = 0;
        rc = te_find_field_in_tag(scope, tsym, fname, cur_type, cap, &found);
        if (rc != CDD_C_SUCCESS || found)
          return rc;
      }
      break;
    } else {
      cdd_cst_symbol_t *td = NULL;
      rc = te_try_lookup_scope(scope, work, CDD_CST_SYMBOL_TYPEDEF, &td);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!td || td->kind != CDD_CST_SYMBOL_TYPEDEF) {
        rc = te_lookup_exact_kind_scope(scope, work, CDD_CST_SYMBOL_TYPEDEF,
                                        &td);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (td && td->type_str) {
        rc = te_copy_str(work, sizeof(work), td->type_str);
        if (rc != CDD_C_SUCCESS)
          return rc;
        hops++;
        continue;
      }
      break;
    }
  }
  return te_copy_str(cur_type, cap, "int");
}

/**
 * @brief Strips one pointer/array indirection level from `type_buf`.
 *
 * @param[in,out] type_buf Canonical C type buffer.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_deref_type(char *type_buf) {
  size_t len = strlen(type_buf);
#ifdef CDD_BUILD_TESTS
  if (g_cdd_te_fail_step > 0 && --g_cdd_te_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len > 2 && type_buf[len - 1] == ']') {
    char *lb = strrchr(type_buf, '[');
    if (lb)
      *lb = '\0';
    return CDD_C_SUCCESS;
  }
  if (len > 0 && type_buf[len - 1] == '*') {
    type_buf[--len] = '\0';
    while (len > 0 && type_buf[len - 1] == ' ')
      type_buf[--len] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursive expression type evaluator on `tokens[0..n)`.
 *
 * @param[in] env Optional semantic scope environment.
 * @param[in] scope Active lexical scope.
 * @param[in] tokens Slice of token pointers.
 * @param[in] n Number of tokens in `tokens`.
 * @param[out] out_type Buffer receiving evaluated C type.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t te_eval_expr_rec(const cdd_cst_scope_env_t *env,
                                      const cdd_cst_scope_t *scope,
                                      const cdd_token_t *const *tokens,
                                      size_t n, char *out_type, size_t cap) {
  static const char *const k_sizeof_ops[] = {"sizeof", "_Alignof",
                                             "__alignof__", "__alignof"};
  static const char *const k_voidp_fns[] = {
      "malloc",           "calloc",  "realloc", "alloca",    "_alloca",
      "__builtin_alloca", "memcpy",  "mempcpy", "memmove",   "memset",
      "memchr",           "memrchr", "memmem",  "bsearch",   "mmap",
      "dlopen",           "dlsym",   "fopen",   "fdopen",    "freopen",
      "tmpfile",          "opendir", "readdir", "newlocale", "duplocale",
      "uselocale"};
  static const char *const k_charp_fns[] = {
      "strchr",  "strrchr",       "strstr",   "strpbrk",   "strcasestr",
      "strsep",  "strchrnul",     "strdup",   "_strdup",   "strndup",
      "stpcpy",  "stpncpy",       "strcpy",   "strncpy",   "strcat",
      "strncat", "strtok",        "strtok_r", "strerror",  "strsignal",
      "getenv",  "secure_getenv", "getcwd",   "realpath",  "basename",
      "dirname", "fgets",         "fgetln",   "setlocale", "dlerror",
      "ttyname", "mkdtemp",       "mktemp"};
  static const char *const k_wcharp_fns[] = {"wcschr", "wcsrchr", "wcsstr",
                                             "wmemchr"};
  size_t i;
  int depth;
  cdd_c_error_t rc;

  if (n == 0) {
    return te_copy_str(out_type, cap, "void");
  }

  /* 1. Unwrap balanced outer parentheses `( expr )` or C cast `(Type)expr` */
  if (tokens[0]->kind == CDD_TOKEN_LPAREN) {
    int d = 0;
    size_t match_rp = n;
    for (i = 0; i < n; i++) {
      if (tokens[i]->kind == CDD_TOKEN_LPAREN)
        d++;
      else if (tokens[i]->kind == CDD_TOKEN_RPAREN) {
        d--;
        if (d == 0) {
          match_rp = i;
          break;
        }
      }
    }
    if (match_rp == n - 1) {
      return te_eval_expr_rec(env, scope, tokens + 1, n - 2, out_type, cap);
    }
    if (match_rp < n - 1 && match_rp > 1) {
      char cast_t[160];
      int is_tn = 0;
      rc = te_try_parse_type_name(scope, tokens + 1, match_rp - 1, cast_t,
                                  sizeof(cast_t), &is_tn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tn) {
        return te_copy_str(out_type, cap, cast_t);
      }
    }
  }

  /* 2. Top-level comma, assignment, ternary `?:`, logical, and binary ops */
  depth = 0;
  {
    size_t last_comma = n;
    size_t q_idx = n;
    size_t colon_idx = n;
    size_t assign_idx = n;
    size_t logic_idx = n;
    size_t bin_idx = n;
    enum cdd_token_kind_t bin_op = CDD_TOKEN_EOF;

    for (i = 0; i < n; i++) {
      const cdd_token_t *ti = tokens[i];
      enum cdd_token_kind_t k = ti->kind;
      char ch = ti->length == 1 ? (char)ti->start[0] : '\0';
      char nxt_ch = (i + 1 < n && tokens[i + 1]->length == 1)
                        ? (char)tokens[i + 1]->start[0]
                        : '\0';

      if (k == CDD_TOKEN_LPAREN || k == CDD_TOKEN_LBRACKET ||
          k == CDD_TOKEN_LBRACE)
        depth++;
      else if ((k == CDD_TOKEN_RPAREN || k == CDD_TOKEN_RBRACKET ||
                k == CDD_TOKEN_RBRACE) &&
               depth > 0)
        depth--;
      else if (depth == 0) {
        if (k == CDD_TOKEN_COMMA) {
          last_comma = i;
        } else if (ch == '?' && q_idx == n) {
          q_idx = i;
        } else if (k == CDD_TOKEN_COLON && q_idx < n && colon_idx == n) {
          colon_idx = i;
        } else if (k == CDD_TOKEN_EQ || k == CDD_TOKEN_NEQ ||
                   (ch == '|' && nxt_ch == '|') ||
                   (ch == '&' && nxt_ch == '&')) {
          logic_idx = i;
          if (nxt_ch == '|' || nxt_ch == '&')
            i++;
        } else if ((k == CDD_TOKEN_LT && nxt_ch == '<') ||
                   (k == CDD_TOKEN_GT && nxt_ch == '>')) {
          if (i + 2 < n && tokens[i + 2]->kind == CDD_TOKEN_ASSIGN) {
            assign_idx = i;
            i += 2;
          } else {
            bin_idx = i;
            bin_op = (k == CDD_TOKEN_LT) ? CDD_TOKEN_LSHIFT : CDD_TOKEN_RSHIFT;
            i++;
          }
        } else if (k == CDD_TOKEN_LT || k == CDD_TOKEN_GT) {
          logic_idx = i;
          if (nxt_ch == '=')
            i++;
        } else if ((ch == '+' && nxt_ch == '+') ||
                   (ch == '-' && nxt_ch == '-')) {
          i++;
        } else if ((ch == '+' || ch == '-' || ch == '*' || ch == '/' ||
                    ch == '%' || ch == '&' || ch == '|' || ch == '^') &&
                   nxt_ch == '=') {
          assign_idx = i;
          i++;
        } else if (k == CDD_TOKEN_ASSIGN && assign_idx == n) {
          assign_idx = i;
        } else if ((ch == '+' || ch == '-' || ch == '*' || ch == '/' ||
                    ch == '%' || ch == '&' || ch == '|' || ch == '^') &&
                   i > 0) {
          enum cdd_token_kind_t pk = tokens[i - 1]->kind;
          if (pk == CDD_TOKEN_IDENTIFIER || pk == CDD_TOKEN_NUMBER ||
              pk == CDD_TOKEN_CHAR || pk == CDD_TOKEN_STRING ||
              pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_RBRACKET) {
            bin_idx = i;
            bin_op = k;
          }
        }
      }
    }

    if (last_comma < n && last_comma + 1 < n) {
      return te_eval_expr_rec(env, scope, tokens + last_comma + 1,
                              n - last_comma - 1, out_type, cap);
    }
    if (assign_idx < n && assign_idx > 0) {
      return te_eval_expr_rec(env, scope, tokens, assign_idx, out_type, cap);
    }
    if (q_idx < n && colon_idx < n && colon_idx + 1 < n) {
      char lt[160];
      char rt[160];
      int rl = 0, rr = 0;
      size_t l_start = (colon_idx > q_idx + 1) ? (q_idx + 1) : 0;
      size_t l_len = (colon_idx > q_idx + 1) ? (colon_idx - q_idx - 1) : q_idx;
      rc =
          te_eval_expr_rec(env, scope, tokens + l_start, l_len, lt, sizeof(lt));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = te_eval_expr_rec(env, scope, tokens + colon_idx + 1,
                            n - colon_idx - 1, rt, sizeof(rt));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = te_normalize_type_mode(lt, sizeof(lt), CDD_CST_TYPE_MODE_RVALUE);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = te_normalize_type_mode(rt, sizeof(rt), CDD_CST_TYPE_MODE_RVALUE);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (strchr(lt, '*') != NULL && strcmp(lt, "void *") != 0) {
        return te_copy_str(out_type, cap, lt);
      }
      if (strchr(rt, '*') != NULL) {
        return te_copy_str(out_type, cap, rt);
      }
      rc = te_arith_rank(lt, &rl);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = te_arith_rank(rt, &rr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return te_copy_str(out_type, cap, rl >= rr ? lt : rt);
    }
    if (logic_idx < n) {
      return te_copy_str(out_type, cap, "int");
    }
    if (bin_idx < n) {
      size_t rhs_off =
          (bin_op == CDD_TOKEN_LSHIFT || bin_op == CDD_TOKEN_RSHIFT) ? 2 : 1;
      if (bin_idx + rhs_off < n) {
        char lt[160];
        char rt[160];
        int l_ptr, r_ptr, rl = 0, rr = 0;
        rc = te_eval_expr_rec(env, scope, tokens, bin_idx, lt, sizeof(lt));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_eval_expr_rec(env, scope, tokens + bin_idx + rhs_off,
                              n - bin_idx - rhs_off, rt, sizeof(rt));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_normalize_type_mode(lt, sizeof(lt), CDD_CST_TYPE_MODE_RVALUE);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_normalize_type_mode(rt, sizeof(rt), CDD_CST_TYPE_MODE_RVALUE);
        if (rc != CDD_C_SUCCESS)
          return rc;
        l_ptr = (strchr(lt, '*') != NULL);
        r_ptr = (strchr(rt, '*') != NULL);
        if (l_ptr && r_ptr && bin_op == CDD_TOKEN_MINUS) {
          return te_copy_str(out_type, cap, "long");
        }
        if (l_ptr) {
          return te_copy_str(out_type, cap, lt);
        }
        if (r_ptr && bin_op == CDD_TOKEN_PLUS) {
          return te_copy_str(out_type, cap, rt);
        }
        if (bin_op == CDD_TOKEN_LSHIFT || bin_op == CDD_TOKEN_RSHIFT) {
          return te_copy_str(out_type, cap, lt);
        }
        rc = te_arith_rank(lt, &rl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_arith_rank(rt, &rr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        return te_copy_str(out_type, cap, rl >= rr ? lt : rt);
      }
    }
  }

  /* 3. Prefix unary operators */
  if (tokens[0]->length == 1 && tokens[0]->start[0] == '!') {
    return te_copy_str(out_type, cap, "int");
  }
  {
    int is_sz = 0;
    rc =
        te_tok_in_table(tokens[0], k_sizeof_ops,
                        sizeof(k_sizeof_ops) / sizeof(k_sizeof_ops[0]), &is_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_sz) {
      cdd_cst_symbol_t *sz_sym = NULL;
      rc =
          te_try_lookup_scope(scope, "size_t", CDD_CST_SYMBOL_TYPEDEF, &sz_sym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sz_sym) {
        return te_copy_str(out_type, cap, "size_t");
      }
      return te_copy_str(out_type, cap, "unsigned long");
    }
  }
  if (n >= 2 && tokens[0]->kind == CDD_TOKEN_STAR) {
    char sub[160];
    rc = te_eval_expr_rec(env, scope, tokens + 1, n - 1, sub, sizeof(sub));
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = te_deref_type(sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return te_copy_str(out_type, cap, sub);
  }
  if (n >= 2 && tokens[0]->length == 1 && tokens[0]->start[0] == '&') {
    char sub[168];
    size_t sl;
    rc = te_eval_expr_rec(env, scope, tokens + 1, n - 1, sub, sizeof(sub) - 4);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = te_normalize_type_mode(sub, sizeof(sub) - 4, CDD_CST_TYPE_MODE_UNQUAL);
    if (rc != CDD_C_SUCCESS)
      return rc;
    sl = strlen(sub);
    if (sl > 2 && sub[sl - 1] == ']') {
      char *lb = strchr(sub, '[');
      if (lb)
        *lb = '\0';
      sl = strlen(sub);
    }
    if (sl > 0 && sub[sl - 1] != '*')
      sub[sl++] = ' ';
    sub[sl++] = '*';
    sub[sl] = '\0';
    return te_copy_str(out_type, cap, sub);
  }
  if (n >= 3 && ((tokens[0]->kind == CDD_TOKEN_PLUS &&
                  tokens[1]->kind == CDD_TOKEN_PLUS) ||
                 (tokens[0]->kind == CDD_TOKEN_MINUS &&
                  tokens[1]->kind == CDD_TOKEN_MINUS))) {
    return te_eval_expr_rec(env, scope, tokens + 2, n - 2, out_type, cap);
  }
  if (n >= 2 && (tokens[0]->kind == CDD_TOKEN_PLUS ||
                 tokens[0]->kind == CDD_TOKEN_MINUS ||
                 tokens[0]->kind == CDD_TOKEN_TILDE)) {
    return te_eval_expr_rec(env, scope, tokens + 1, n - 1, out_type, cap);
  }

  /* 4. Primary expression + Postfix chain */
  {
    char cur[160];
    size_t pos = 0;

    if (tokens[0]->kind == CDD_TOKEN_LPAREN) {
      int d = 0;
      size_t rp = n;
      for (pos = 0; pos < n; pos++) {
        if (tokens[pos]->kind == CDD_TOKEN_LPAREN)
          d++;
        else if (tokens[pos]->kind == CDD_TOKEN_RPAREN) {
          d--;
          if (d == 0) {
            rp = pos;
            break;
          }
        }
      }
      if (rp < n && rp > 1) {
        rc = te_eval_expr_rec(env, scope, tokens + 1, rp - 1, cur, sizeof(cur));
        if (rc != CDD_C_SUCCESS)
          return rc;
        pos = rp + 1;
      } else {
        return te_copy_str(out_type, cap, "int");
      }
    } else if (tokens[0]->kind == CDD_TOKEN_STRING) {
      rc = te_copy_str(cur, sizeof(cur), "const char *");
      if (rc != CDD_C_SUCCESS)
        return rc;
      pos = 1;
      while (pos < n && tokens[pos]->kind == CDD_TOKEN_STRING)
        pos++;
    } else if (tokens[0]->kind == CDD_TOKEN_CHAR) {
      rc = te_copy_str(cur, sizeof(cur), "int");
      if (rc != CDD_C_SUCCESS)
        return rc;
      pos = 1;
    } else if (tokens[0]->kind == CDD_TOKEN_NUMBER) {
      rc = te_eval_number_literal(tokens[0], cur, sizeof(cur));
      if (rc != CDD_C_SUCCESS)
        return rc;
      pos = 1;
    } else if (tokens[0]->kind == CDD_TOKEN_IDENTIFIER &&
               tokens[0]->length < 127) {
      char idbuf[128];
      memcpy(idbuf, tokens[0]->start, tokens[0]->length);
      idbuf[tokens[0]->length] = '\0';

      if (n >= 2 && tokens[1]->kind == CDD_TOKEN_LPAREN) {
        cdd_cst_symbol_t *fsym = NULL;
        int d = 0;
        int m_vp = 0, m_cp = 0, m_wp = 0;
        for (pos = 1; pos < n; pos++) {
          if (tokens[pos]->kind == CDD_TOKEN_LPAREN)
            d++;
          else if (tokens[pos]->kind == CDD_TOKEN_RPAREN) {
            d--;
            if (d == 0) {
              pos++;
              break;
            }
          }
        }
        rc = te_tok_in_table(tokens[0], k_voidp_fns,
                             sizeof(k_voidp_fns) / sizeof(k_voidp_fns[0]),
                             &m_vp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_tok_in_table(tokens[0], k_charp_fns,
                             sizeof(k_charp_fns) / sizeof(k_charp_fns[0]),
                             &m_cp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_tok_in_table(tokens[0], k_wcharp_fns,
                             sizeof(k_wcharp_fns) / sizeof(k_wcharp_fns[0]),
                             &m_wp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = te_try_lookup_scope(scope, idbuf, CDD_CST_SYMBOL_FUNCTION, &fsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fsym && fsym->type_str) {
          rc = te_copy_str(cur, sizeof(cur), fsym->type_str);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (m_vp) {
          rc = te_copy_str(cur, sizeof(cur), "void *");
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (m_cp) {
          rc = te_copy_str(cur, sizeof(cur), "char *");
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (m_wp) {
          rc = te_copy_str(cur, sizeof(cur), "wchar_t *");
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = te_copy_str(cur, sizeof(cur), "int");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else {
        cdd_cst_symbol_t *vsym = NULL;
        pos = 1;
        rc = te_try_lookup_scope(scope, idbuf, CDD_CST_SYMBOL_VARIABLE, &vsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (vsym && vsym->type_str) {
          rc = te_copy_str(cur, sizeof(cur), vsym->type_str);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (strcmp(idbuf, "NULL") == 0 ||
                   strcmp(idbuf, "nullptr") == 0) {
          rc = te_copy_str(cur, sizeof(cur), "void *");
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = te_copy_str(cur, sizeof(cur), "int");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else {
      return te_copy_str(out_type, cap, "int");
    }

    /* Walk postfix chain `[...]`, `.field`, `->field`, `++`, `--` */
    while (pos < n) {
      if (tokens[pos]->kind == CDD_TOKEN_LBRACKET) {
        int d = 0;
        for (; pos < n; pos++) {
          if (tokens[pos]->kind == CDD_TOKEN_LBRACKET)
            d++;
          else if (tokens[pos]->kind == CDD_TOKEN_RBRACKET) {
            d--;
            if (d == 0) {
              pos++;
              break;
            }
          }
        }
        rc = te_deref_type(cur);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((tokens[pos]->kind == CDD_TOKEN_DOT ||
                  tokens[pos]->kind == CDD_TOKEN_ARROW) &&
                 pos + 1 < n && tokens[pos + 1]->kind == CDD_TOKEN_IDENTIFIER) {
        rc = te_resolve_member(env, scope, cur, sizeof(cur), tokens[pos + 1]);
        if (rc != CDD_C_SUCCESS)
          return rc;
        pos += 2;
      } else if (pos + 1 < n && ((tokens[pos]->kind == CDD_TOKEN_PLUS &&
                                  tokens[pos + 1]->kind == CDD_TOKEN_PLUS) ||
                                 (tokens[pos]->kind == CDD_TOKEN_MINUS &&
                                  tokens[pos + 1]->kind == CDD_TOKEN_MINUS))) {
        rc = te_normalize_type_mode(cur, sizeof(cur), CDD_CST_TYPE_MODE_RVALUE);
        if (rc != CDD_C_SUCCESS)
          return rc;
        pos += 2;
      } else {
        break;
      }
    }

    return te_copy_str(out_type, cap, cur);
  }
}

/*
 * @brief Evaluates the canonical C type of a token-pointer expression or type
 * name within a lexical scope.
 *
 * @param[in] env Optional semantic scope environment.
 * @param[in] scope Optional active lexical scope.
 * @param[in] tokens Array of token pointers forming the expression or type.
 * @param[in] num_tokens Number of entries in `tokens`.
 * @param[in] mode Qualifier/decay mode (`cdd_cst_type_eval_mode_t`).
 * @param[out] out_type Destination buffer receiving canonical C type string.
 * @param[in] out_cap Byte capacity of `out_type`.
 * @param[out] out_is_type_expr Optional flag set to 1 if `tokens` is a type
 * name, 0 if value expression.
 * @return CDD_C_SUCCESS on success, or error code.
 */
cdd_c_error_t cdd_cst_eval_token_ptrs_type(const cdd_cst_scope_env_t *env,
                                           const cdd_cst_scope_t *scope,
                                           const cdd_token_t *const *tokens,
                                           size_t num_tokens, int mode,
                                           char *out_type, size_t out_cap,
                                           int *out_is_type_expr) {
  const cdd_cst_scope_t *eff_scope;
  int is_type = 0;
  cdd_c_error_t rc;

  if (!tokens || num_tokens == 0 || !out_type || out_cap == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (out_is_type_expr)
    *out_is_type_expr = 0;

  eff_scope = scope ? scope : (env ? env->global_scope : NULL);

  rc = te_try_parse_type_name(eff_scope, tokens, num_tokens, out_type, out_cap,
                              &is_type);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_type) {
    if (out_is_type_expr)
      *out_is_type_expr = 1;
    return te_normalize_type_mode(out_type, out_cap, mode);
  }

  rc = te_eval_expr_rec(env, eff_scope, tokens, num_tokens, out_type, out_cap);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return te_normalize_type_mode(out_type, out_cap, mode);
}

/*
 * @brief Evaluates the canonical C type of a contiguous token slice within a
 * lexical scope.
 *
 * @param[in] env Optional semantic scope environment.
 * @param[in] scope Optional active lexical scope.
 * @param[in] tokens Contiguous array of tokens.
 * @param[in] num_tokens Number of tokens in `tokens`.
 * @param[in] mode Qualifier/decay mode (`cdd_cst_type_eval_mode_t`).
 * @param[out] out_type Destination buffer receiving canonical C type string.
 * @param[in] out_cap Byte capacity of `out_type`.
 * @param[out] out_is_type_expr Optional flag set to 1 if `tokens` is a type
 * name, 0 if value expression.
 * @return CDD_C_SUCCESS on success, or error code.
 */
cdd_c_error_t cdd_cst_eval_tokens_type(const cdd_cst_scope_env_t *env,
                                       const cdd_cst_scope_t *scope,
                                       const cdd_token_t *tokens,
                                       size_t num_tokens, int mode,
                                       char *out_type, size_t out_cap,
                                       int *out_is_type_expr) {
  const cdd_token_t *stack_ptrs[64];
  const cdd_token_t **ptrs;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  if (!tokens || num_tokens == 0 || !out_type || out_cap == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (num_tokens <= 64) {
    for (i = 0; i < num_tokens; i++) {
      stack_ptrs[i] = &tokens[i];
    }
    return cdd_cst_eval_token_ptrs_type(env, scope, stack_ptrs, num_tokens,
                                        mode, out_type, out_cap,
                                        out_is_type_expr);
  }

  ptrs = (const cdd_token_t **)C_CDD_MALLOC(num_tokens *
                                            sizeof(const cdd_token_t *));
  if (!ptrs)
    return CDD_C_ERROR_MEMORY;
  for (i = 0; i < num_tokens; i++) {
    ptrs[i] = &tokens[i];
  }
  rc = cdd_cst_eval_token_ptrs_type(env, scope, ptrs, num_tokens, mode,
                                    out_type, out_cap, out_is_type_expr);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE((void *)ptrs);
    return rc;
  }
  C_CDD_FREE((void *)ptrs);
  return CDD_C_SUCCESS;
}
