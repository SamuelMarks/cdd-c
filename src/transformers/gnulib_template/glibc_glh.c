/**
 * @file glibc_glh.c
 * @brief Glibc-shared header and skeleton lowering engine (`--glibc-to-gnulib`
 * inside `CDD_PASS_GNULIB`).
 */

/* clang-format off */
#include "transformers/gnulib_template/gnulib_template_internal.h"
#include <string.h>
/* clang-format on */

/**
 * @brief Mapping entry from a Glibc internal macro identifier to its portable
 * Gnulib equivalent.
 */
struct glibc_id_map_t {
  const char *glibc_name;  /**< Glibc internal macro identifier */
  size_t glibc_len;        /**< Length of `glibc_name` in bytes */
  const char *gnulib_repl; /**< Portable Gnulib replacement text */
};

/** @brief Lookup table of Glibc internal attribute and branch-hint macros. */
static const struct glibc_id_map_t k_glibc_id_map[] = {
    {"__always_inline", 15u, "inline _GL_ATTRIBUTE_ALWAYS_INLINE"},
    {"__glibc_likely", 14u, "_GL_LIKELY"},
    {"__glibc_unlikely", 16u, "_GL_UNLIKELY"},
    {"__attribute_maybe_unused__", 26u, "_GL_ATTRIBUTE_MAYBE_UNUSED"},
    {"__attribute_nonnull__", 21u, "_GL_ATTRIBUTE_NONNULL"},
    {"__attribute_warn_unused_result__", 32u, "_GL_ATTRIBUTE_NODISCARD"},
    {"__attribute_pure__", 18u, "_GL_ATTRIBUTE_PURE"},
    {"__attribute_const__", 19u, "_GL_ATTRIBUTE_CONST"},
    {"__attribute_malloc__", 20u, "_GL_ATTRIBUTE_MALLOC"},
    {"__attribute_deprecated__", 24u, "_GL_ATTRIBUTE_DEPRECATED"},
    {"__attribute_format_arg__", 24u, "_GL_ATTRIBUTE_FORMAT_ARG"},
    {"__attribute_alloc_size__", 24u, "_GL_ATTRIBUTE_ALLOC_SIZE"}};

/** @brief Top-level Glibc ELF hidden-visibility declaration macros to strip. */
static const char *const k_libc_hidden_names[] = {
    "libc_hidden_proto",      "libc_hidden_def",
    "libc_hidden_weak",       "libc_hidden_ver",
    "libc_hidden_data_def",   "libc_hidden_data_weak",
    "libc_hidden_data_ver",   "libc_hidden_tls_proto",
    "libc_hidden_tls_def",    "libc_hidden_builtin_proto",
    "libc_hidden_builtin_def"};

/**
 * @brief Checks whether identifier slice `s[0..len)` matches a Glibc internal
 * attribute/likely macro, returning its Gnulib replacement when matched.
 *
 * @param[in] s Identifier start bytes.
 * @param[in] len Identifier byte length.
 * @param[out] out_repl Receives replacement string pointer, or NULL if none.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t glibc_lookup_ident_repl(const char *s,
                                                        size_t len,
                                                        const char **out_repl) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_repl = NULL;
  for (k = 0; k < sizeof(k_glibc_id_map) / sizeof(k_glibc_id_map[0]); k++) {
    if (k_glibc_id_map[k].glibc_len == len &&
        memcmp(s, k_glibc_id_map[k].glibc_name, len) == 0) {
      *out_repl = k_glibc_id_map[k].gnulib_repl;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether token `tok` is a `libc_hidden_*` macro name.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_match Set to 1 if `tok` matches a `libc_hidden_*` name.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t glibc_is_libc_hidden_tok(const cdd_token_t *tok,
                                                         int *out_match) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (tok->length < 15u) {
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < sizeof(k_libc_hidden_names) / sizeof(k_libc_hidden_names[0]);
       k++) {
    size_t nlen = strlen(k_libc_hidden_names[k]);
    if (tok->length == nlen &&
        memcmp(tok->start, k_libc_hidden_names[k], nlen) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `<malloc/dynarray.h>`, `<malloc/scratch_buffer.h>`, and
 * `<malloc/dynarray-skeleton.c>` include targets to `.gl.h` inside `#include`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#include` preprocessor token.
 * @param[out] io_mutated Set to 1 when `tok` is rewritten.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t glibc_rewrite_malloc_include(
    cdd_cst_tree_t *tree, cdd_token_t *tok, int *io_mutated) {
  static const struct {
    const char *needle;
    const char *repl;
  } k_inc_map[] = {
      {"malloc/dynarray.h", "malloc/dynarray.gl.h"},
      {"malloc/scratch_buffer.h", "malloc/scratch_buffer.gl.h"},
      {"malloc/dynarray-skeleton.c", "malloc/dynarray-skeleton.gl.h"}};
  const char *src = (const char *)tok->start;
  size_t len = tok->length;
  size_t m;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (m = 0; m < sizeof(k_inc_map) / sizeof(k_inc_map[0]); m++) {
    size_t nlen = strlen(k_inc_map[m].needle);
    size_t p;
    for (p = 0; p + nlen < len; p++) {
      char open_ch = (p > 0) ? src[p - 1] : '\0';
      char close_ch = src[p + nlen];
      if (((open_ch == '<' && close_ch == '>') ||
           (open_ch == '"' && close_ch == '"')) &&
          memcmp(src + p, k_inc_map[m].needle, nlen) == 0) {
        struct c_low_strbuf_t sb;
        const char *pooled = NULL;
        memset(&sb, 0, sizeof(sb));
        rc = c_low_sb_append_len(&sb, src, p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = c_low_sb_append(&sb, k_inc_map[m].repl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = c_low_sb_append_len(&sb, src + p + nlen, len - (p + nlen));
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = cdd_pool_string_safe(tree, sb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = c_low_sb_free(&sb);
        tok->start = (const uint8_t *)pooled;
        tok->length = strlen(pooled);
        *io_mutated = 1;
        return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites Glibc internal attribute and branch-hint identifiers inside a
 * `#define` replacement body while preserving comments, strings, and signature.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#define` preprocessor token.
 * @param[out] io_mutated Set to 1 if `tok` was modified.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t glibc_rewrite_define_body(cdd_cst_tree_t *tree,
                                                          cdd_token_t *tok,
                                                          int *io_mutated) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 1u;
  struct c_low_strbuf_t sb;
  int changed = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_skip_hspace(s, p, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p += 6u;
  rc = c_low_skip_hspace(s, p, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;
  if (p < len && s[p] == '(') {
    p++;
    while (p < len && s[p] != ')') {
      p++;
    }
    if (p < len) {
      p++;
    }
  }

  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_len(&sb, s, p);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  while (p < len) {
    if (s[p] == '"' || s[p] == '\'') {
      size_t qend = p;
      rc = c_low_scan_quoted(s, p, len, &qend);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = c_low_sb_append_len(&sb, s + p, qend - p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p = qend;
    } else if (p + 1u < len && s[p] == '/' && s[p + 1u] == '*') {
      size_t cstart = p;
      p += 2u;
      while (p + 1u < len && !(s[p] == '*' && s[p + 1u] == '/'))
        p++;
      p = (p + 1u < len) ? (p + 2u) : len;
      rc = c_low_sb_append_len(&sb, s + cstart, p - cstart);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else if (p + 1u < len && s[p] == '/' && s[p + 1u] == '/') {
      size_t cstart = p;
      while (p < len && s[p] != '\n')
        p++;
      rc = c_low_sb_append_len(&sb, s + cstart, p - cstart);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else if (C_LOW_IS_ID_START(s[p])) {
      size_t id_s = p;
      const char *repl = NULL;
      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      rc = glibc_lookup_ident_repl(s + id_s, p - id_s, &repl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (repl) {
        changed = 1;
        rc = c_low_sb_append(&sb, repl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      } else {
        rc = c_low_sb_append_len(&sb, s + id_s, p - id_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
    } else {
      rc = c_low_sb_append_len(&sb, s + p, 1u);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p++;
    }
  }

  if (changed) {
    const char *pooled = NULL;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    tok->start = (const uint8_t *)pooled;
    tok->length = strlen(pooled);
    *io_mutated = 1;
    return rc;
  }
  return c_low_sb_free(&sb);
}

/**
 * @brief Frees and zeroes a singly linked trivia chain.
 *
 * @param[in,out] io_head Pointer to trivia list head to release and zero.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t glibc_clear_trivia_free(cdd_trivia_t **io_head) {
  cdd_trivia_t *cur = *io_head;
  while (cur) {
    cdd_trivia_t *nxt = cur->next;
    C_CDD_FREE(cur);
    cur = nxt;
  }
  *io_head = NULL;
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers Glibc-shared `.h` / `-skeleton.c` templates into Gnulib `.gl.h`
 * headers.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_glibc_glh(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated) {
  cdd_token_t *toks;
  size_t total;
  size_t i;
  int brace_depth = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  if (!config->glibc_to_gnulib || !tree->base_tokens) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  for (i = 0; i < total; i++) {
    cdd_token_t *tk = &toks[i];
    if (tk->length == 0)
      continue;

    if (tk->kind == CDD_TOKEN_LBRACE) {
      brace_depth++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (brace_depth > 0)
        brace_depth--;
      continue;
    }

    if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      rc = glibc_rewrite_malloc_include(tree, tk, out_mutated);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      continue;
    }

    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = glibc_rewrite_define_body(tree, tk, out_mutated);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      continue;
    }

    if (brace_depth == 0 && tk->kind == CDD_TOKEN_IDENTIFIER) {
      int is_hidden = 0;
      rc = glibc_is_libc_hidden_tok(tk, &is_hidden);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      if (is_hidden) {
        size_t lp = 0;
        rc = c_low_next_nz(toks, i + 1u, total, &lp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        if (lp < total && toks[lp].kind == CDD_TOKEN_LPAREN) {
          size_t rp = 0;
          rc = c_low_find_matching_delim(toks, lp, total, &rp);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          if (rp < total) {
            size_t end_tok = rp;
            size_t after = 0;
            size_t w;
            rc = c_low_next_nz(toks, rp + 1u, total, &after);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, rc_free);
            }
            if (after < total && toks[after].kind == CDD_TOKEN_SEMICOLON) {
              end_tok = after;
            }
            for (w = i; w <= end_tok; w++) {
              if (w > i) {
                rc_free = CDD_C_FIRST_ERR(
                    rc_free, glibc_clear_trivia_free(&toks[w].leading_trivia));
              }
              rc_free = CDD_C_FIRST_ERR(
                  rc_free, glibc_clear_trivia_free(&toks[w].trailing_trivia));
              toks[w].start = (const uint8_t *)"";
              toks[w].length = 0u;
            }
            *out_mutated = 1;
            i = end_tok;
            continue;
          }
        }
      }
    }

    if (tk->kind == CDD_TOKEN_IDENTIFIER) {
      const char *repl = NULL;
      rc = glibc_lookup_ident_repl((const char *)tk->start, tk->length, &repl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      if (repl) {
        const char *pooled = NULL;
        rc = cdd_pool_string_safe(tree, repl, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        tk->start = (const uint8_t *)pooled;
        tk->length = strlen(pooled);
        *out_mutated = 1;
      }
    }
  }

  return rc_free;
}
