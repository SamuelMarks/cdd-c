/**
 * @file gnulib_inh.c
 * @brief Gnulib `.in.h` `@VAR@` substitution, `# @INCLUDE_NEXT@` elision and
 * lowering, `#if` feature-macro constant folding, and Gnulib marker comment
 * snippet splicing (`c++defs.h`, `arg-nonnull.h`, `warn-on-use.h`).
 */

/* clang-format off */
#include "transformers/gnulib_template/gnulib_template_internal.h"
#include <stdio.h>
#include <string.h>
/* clang-format on */

/** @brief Branch-minimal horizontal ASCII whitespace predicate (`' '` or
 * `'\t'`). */
#define GN_IS_HWS(c) (((c) == ' ') | ((c) == '\t'))

/** @brief Branch-minimal ASCII whitespace predicate (`' '`, `'\t'`, `'\r'`,
 * `'\n'`). */
#define GN_IS_WS(c) (GN_IS_HWS(c) | ((c) == '\r') | ((c) == '\n'))

/**
 * @brief Resolves a Gnulib `@VAR@` placeholder name against `config->at_substs`
 * and optional `--gnulib-default-zero` / `unmatched_at_gnulib_default` rules.
 *
 * @param[in] config Active transformation configuration.
 * @param[in] var_name Placeholder name (without surrounding `@`).
 * @param[in] var_len Length of `var_name` in bytes.
 * @param[out] out_val Resolved replacement string when `*out_found == 1`.
 * @param[out] out_found Set to 1 if resolved, 0 if unmapped.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnulib_resolve_at_var(
    const cdd_transform_config_t *config, const char *var_name, size_t var_len,
    const char **out_val, int *out_found) {
  static const char *const k_zero_prefixes[] = {
      "GNULIB_", "GNULIBHEADERS_", "HAVE_",   "REPLACE_", "USE_", "CXX_",
      "SMALL_",  "UNDEFINE_",      "BROKEN_", "WINDOWS_", "CAN_"};
  static const char *const k_empty_exact[] = {"PRAGMA_SYSTEM_HEADER",
                                              "PRAGMA_COLUMNS", "INCLUDE_NEXT",
                                              "ASM_SYMBOL_PREFIX"};
  static const char *const k_empty_prefixes[] = {"NEXT_", "INCLUDE_NEXT_"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = "";
  *out_found = 0;

  if (config->num_at_substs > 0u) {
    size_t i = config->num_at_substs;
    while (i > 0u) {
      const char *ek;
      size_t ek_len;
      i--;
      ek = config->at_substs[i].key;
      if (!ek)
        continue;
      ek_len = strlen(ek);
      if (ek_len >= 2u && ek[0] == '@' && ek[ek_len - 1u] == '@') {
        ek++;
        ek_len -= 2u;
      }
      if (ek_len == var_len && memcmp(ek, var_name, var_len) == 0) {
        *out_val = config->at_substs[i].value ? config->at_substs[i].value : "";
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
  }

  if (config->gnulib_default_zero) {
    if (var_len == 12u && memcmp(var_name, "GUARD_PREFIX", 12u) == 0) {
      *out_val = "GL";
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
    for (k = 0u; k < sizeof(k_empty_exact) / sizeof(k_empty_exact[0]); k++) {
      size_t elen = strlen(k_empty_exact[k]);
      if (var_len == elen && memcmp(var_name, k_empty_exact[k], elen) == 0) {
        *out_val = "";
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
    for (k = 0u; k < sizeof(k_empty_prefixes) / sizeof(k_empty_prefixes[0]);
         k++) {
      size_t plen = strlen(k_empty_prefixes[k]);
      if (var_len >= plen && memcmp(var_name, k_empty_prefixes[k], plen) == 0) {
        *out_val = "";
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
    if (var_len > 13u &&
        memcmp(var_name + var_len - 13u, "_DLL_VARIABLE", 13u) == 0) {
      *out_val = "";
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
    for (k = 0; k < sizeof(k_zero_prefixes) / sizeof(k_zero_prefixes[0]); k++) {
      size_t plen = strlen(k_zero_prefixes[k]);
      if (var_len > plen && memcmp(var_name, k_zero_prefixes[k], plen) == 0) {
        *out_val = config->unmatched_at_gnulib_default
                       ? config->unmatched_at_gnulib_default
                       : "0";
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
    if (config->unmatched_at_gnulib_default) {
      *out_val = config->unmatched_at_gnulib_default;
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
    return CDD_C_SUCCESS;
  }

  if (config->unmatched_at_gnulib_default) {
    if (var_len > 13u &&
        memcmp(var_name + var_len - 13u, "_DLL_VARIABLE", 13u) == 0) {
      *out_val = "";
    } else {
      *out_val = config->unmatched_at_gnulib_default;
    }
    *out_found = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Splices canonical Gnulib snippet files (`c++defs.h`, `arg-nonnull.h`,
 * `warn-on-use.h`) into matching `TRIVIA_BLOCK_COMMENT` nodes in `tlist`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tlist Trivia chain to inspect.
 * @param[in] snippet_dir Directory containing Gnulib snippet `.h` files.
 * @param[in,out] cache_pooled 3-slot cache of already-loaded pooled snippets.
 * @param[out] io_mutated Set to 1 if any trivia comment was replaced.
 * @return CDD_C_SUCCESS on success, or error code on IO/OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t gnulib_splice_trivia_chain(
    cdd_cst_tree_t *tree, cdd_trivia_t *tlist, const char *snippet_dir,
    const char *cache_pooled[3], int *io_mutated) {
  static const struct {
    const char *marker;
    const char *filename;
  } k_snips[3] = {
      {"The definitions of _GL_FUNCDECL_RPL etc. are copied here.",
       "c++defs.h"},
      {"The definition of _GL_ARG_NONNULL is copied here.", "arg-nonnull.h"},
      {"The definition of _GL_WARN_ON_USE is copied here.", "warn-on-use.h"}};
  cdd_trivia_t *t = tlist;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (t) {
    if (t->kind == TRIVIA_BLOCK_COMMENT && t->length > 40u) {
      size_t si;
      for (si = 0u; si < 3u; si++) {
        size_t mlen = strlen(k_snips[si].marker);
        size_t p;
        int hit = 0;
        for (p = 0u; p + mlen <= t->length; p++) {
          if (memcmp(t->start + p, k_snips[si].marker, mlen) == 0) {
            hit = 1;
            break;
          }
        }
        if (hit) {
          if (!cache_pooled[si]) {
            char *full_path = NULL;
            char *raw_txt = NULL;
            size_t raw_sz = 0u;
            const char *pooled = NULL;
            rc = fs_path_join(snippet_dir, k_snips[si].filename, &full_path);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = read_to_file(full_path, "rb", &raw_txt, &raw_sz);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(full_path);
              return rc;
            }
            C_CDD_FREE(full_path);
            rc = cdd_pool_string_safe(tree, raw_txt, &pooled);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(raw_txt);
              return rc;
            }
            C_CDD_FREE(raw_txt);
            cache_pooled[si] = pooled;
          }
          t->start = (const uint8_t *)cache_pooled[si];
          t->length = strlen(cache_pooled[si]);
          *io_mutated = 1;
          break;
        }
      }
    }
    t = t->next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Substitutes `@VAR@` occurrences inside `src[0..len)` (skipping C
 * comments and string/character literals) and appends the result to `sb`.
 *
 * @param[in] config Active transformation configuration.
 * @param[in] src Source slice.
 * @param[in] len Byte length of `src`.
 * @param[out] sb Destination dynamic string buffer.
 * @param[out] out_changed Set to 1 if any `@VAR@` was substituted.
 * @return CDD_C_SUCCESS on success, or error code on unresolved `@VAR@`/OOM.
 */
static NO_DISCARD cdd_c_error_t gnulib_subst_at_in_slice(
    const cdd_transform_config_t *config, const char *src, size_t len,
    struct c_low_strbuf_t *sb, int *out_changed) {
  size_t p = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_changed = 0;
  while (p < len) {
    if (src[p] == '"' || src[p] == '\'') {
      size_t qend = p;
      rc = c_low_scan_quoted(src, p, len, &qend);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_len(sb, src + p, qend - p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p = qend;
    } else if (p + 1u < len && src[p] == '/' && src[p + 1u] == '*') {
      size_t cs = p;
      p += 2u;
      while (p + 1u < len && !(src[p] == '*' && src[p + 1u] == '/'))
        p++;
      p = (p + 1u < len) ? (p + 2u) : len;
      rc = c_low_sb_append_len(sb, src + cs, p - cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (p + 1u < len && src[p] == '/' && src[p + 1u] == '/') {
      size_t cs = p;
      while (p < len && src[p] != '\n')
        p++;
      rc = c_low_sb_append_len(sb, src + cs, p - cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (src[p] == '@' && p + 2u < len &&
               C_LOW_IS_ID_START(src[p + 1u])) {
      size_t vs = p + 1u;
      size_t ve = vs;
      while (ve < len && C_LOW_IS_ID_CHAR(src[ve]))
        ve++;
      if (ve < len && src[ve] == '@') {
        const char *val = NULL;
        int found = 0;
        rc = gnulib_resolve_at_var(config, src + vs, ve - vs, &val, &found);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (found) {
          rc = c_low_sb_append(sb, val);
          if (rc != CDD_C_SUCCESS)
            return rc;
          *out_changed = 1;
          p = ve + 1u;
          continue;
        }
        return CDD_C_ERROR_INVALID_ARGUMENT;
      }
      rc = c_low_sb_append_len(sb, src + p, 1u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p++;
    } else {
      rc = c_low_sb_append_len(sb, src + p, 1u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p++;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers an active `#include_next <hdr>` or `#include_next "hdr"` into a
 * portable MSVC / OpenWatcom `#include` guard block.
 *
 * @param[in] config Active transformation configuration.
 * @param[in] hdr_arg Trimmed `<hdr.h>` or `"hdr.h"` operand string.
 * @param[out] sb Destination buffer receiving lowered `#include` directive.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t gnulib_lower_active_include_next(
    const cdd_transform_config_t *config, const char *hdr_arg,
    struct c_low_strbuf_t *sb) {
  static const char *const k_vc_hdrs[] = {"limits.h", "stdint.h",  "stddef.h",
                                          "stdarg.h", "stdbool.h", "float.h"};
  char hdr[192];
  size_t hl = 0u;
  char open_ch = hdr_arg[0];
  char close_ch = (open_ch == '<') ? '>' : '"';
  const char *msvc_sub = "../ucrt";
  size_t p = 1u;
  size_t vi;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (open_ch != '<' && open_ch != '"') {
    return c_low_sb_append_n(sb, 2u, "#include_next ", hdr_arg);
  }
  while (hdr_arg[p] != '\0' && hdr_arg[p] != close_ch &&
         hl + 1u < sizeof(hdr)) {
    hdr[hl++] = hdr_arg[p++];
  }
  hdr[hl] = '\0';
  if (hl == 0u) {
    return c_low_sb_append_n(sb, 2u, "#include_next ", hdr_arg);
  }

  if (config->num_include_dirs > 0u) {
    size_t di;
    size_t hits = 0u;
    char first_hit[320];
    char second_hit[320];
    first_hit[0] = '\0';
    second_hit[0] = '\0';
    for (di = 0u; di < config->num_include_dirs; di++) {
      char *cand_path = NULL;
      char *norm_cand = NULL;
      FILE *probe = NULL;
      rc = fs_path_join(config->include_dirs[di], hdr, &cand_path);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = fs_path_normalize(cand_path, &norm_cand);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cand_path);
        return rc;
      }
      C_CDD_FREE(cand_path);
#if defined(_MSC_VER)
      if (fopen_s(&probe, norm_cand, "rb") != 0)
        probe = NULL;
#else
      probe = fopen(norm_cand, "rb");
#endif
      if (probe) {
        fclose(probe);
        hits++;
        if (hits == 1u) {
          CDD_STRCPY(first_hit, sizeof(first_hit), norm_cand);
        } else {
          CDD_STRCPY(second_hit, sizeof(second_hit), norm_cand);
          C_CDD_FREE(norm_cand);
          break;
        }
      }
      C_CDD_FREE(norm_cand);
    }
    if (hits >= 2u || (hits == 1u && strcmp(hdr, "unistd.h") == 0)) {
      const char *chosen = (hits >= 2u) ? second_hit : first_hit;
      return c_low_sb_append_n(sb, 3u, "#include \"", chosen, "\"");
    }
  }

  for (vi = 0u; vi < sizeof(k_vc_hdrs) / sizeof(k_vc_hdrs[0]); vi++) {
    if (strcmp(hdr, k_vc_hdrs[vi]) == 0) {
      msvc_sub = "../include";
      break;
    }
  }

  return c_low_sb_append_n(sb, 9u, "#if defined(_MSC_VER)\n#include <",
                           msvc_sub, "/", hdr,
                           ">\n#elif defined(__WATCOMC__)\n#include <../h/",
                           hdr, ">\n#else\n#include_next <", hdr, ">\n#endif");
}

/**
 * @brief Checks if a macro identifier `id[0..id_len)` is defined (`1`),
 * undefined (`0`), or unconfigured (`-1`) in `config->autoconf_defines` /
 * `config->autoconf_undefs`.
 *
 * @param[in] config Active transformation configuration.
 * @param[in] id Macro identifier slice.
 * @param[in] id_len Byte length of `id`.
 * @param[out] out_state `1` if defined, `0` if undefined, `-1` if untouched.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
gnulib_lookup_feature_macro(const cdd_transform_config_t *config,
                            const char *id, size_t id_len, int *out_state) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_state = -1;
  i = config->num_autoconf_defines;
  while (i > 0u) {
    int eq = 0;
    i--;
    rc = cdd_gnulib_key_matches(config->autoconf_defines[i].key, id, id_len,
                                &eq);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq) {
      *out_state = 1;
      return CDD_C_SUCCESS;
    }
  }
  for (i = 0u; i < config->num_autoconf_undefs; i++) {
    int eq = 0;
    rc = cdd_gnulib_key_matches(config->autoconf_undefs[i], id, id_len, &eq);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq) {
      *out_state = 0;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Folds configured `-D` / `-U` feature macros inside `#if`, `#elif`,
 * `#ifdef`, and `#ifndef` directives (`lib/obstack.in.h`).
 *
 * @param[in] config Active transformation configuration.
 * @param[in] dir_str Preprocessor directive string.
 * @param[in] dir_len Byte length of `dir_str`.
 * @param[out] sb Destination buffer receiving folded directive.
 * @param[out] out_changed Set to 1 if any `defined(...)` / `#ifdef` folded.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t gnulib_fold_pp_feature_macros(
    const cdd_transform_config_t *config, const char *dir_str, size_t dir_len,
    struct c_low_strbuf_t *sb, int *out_changed) {
  size_t p = 1u;
  size_t kw_s;
  size_t kw_len;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_changed = 0;
  rc = c_low_skip_hspace(dir_str, p, dir_len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  kw_s = p;
  while (p < dir_len && C_LOW_IS_ID_CHAR(dir_str[p]))
    p++;
  kw_len = p - kw_s;

  {
    int is_ifdef = 0;
    int is_ifndef = 0;
    int is_if = 0;
    int is_elif = 0;

    rc = cdd_gnulib_key_matches("ifdef", dir_str + kw_s, kw_len, &is_ifdef);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_gnulib_key_matches("ifndef", dir_str + kw_s, kw_len, &is_ifndef);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (is_ifdef | is_ifndef) {
      size_t id_s;
      size_t id_e;
      int st = -1;
      rc = c_low_skip_hspace(dir_str, p, dir_len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      id_s = p;
      while (p < dir_len && C_LOW_IS_ID_CHAR(dir_str[p]))
        p++;
      id_e = p;
      if (id_e > id_s) {
        rc = gnulib_lookup_feature_macro(config, dir_str + id_s, id_e - id_s,
                                         &st);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (st != -1) {
          int val = is_ifndef ? !st : st;
          *out_changed = 1;
          rc = c_low_sb_append(sb, val ? "#if 1" : "#if 0");
          if (rc != CDD_C_SUCCESS)
            return rc;
          return c_low_sb_append_len(sb, dir_str + id_e, dir_len - id_e);
        }
      }
      return c_low_sb_append_len(sb, dir_str, dir_len);
    }

    rc = cdd_gnulib_key_matches("if", dir_str + kw_s, kw_len, &is_if);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_gnulib_key_matches("elif", dir_str + kw_s, kw_len, &is_elif);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!(is_if | is_elif)) {
      return c_low_sb_append_len(sb, dir_str, dir_len);
    }
  }

  rc = c_low_sb_append_len(sb, dir_str, p);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (p < dir_len) {
    if (p + 1u < dir_len && dir_str[p] == '/' && dir_str[p + 1u] == '*') {
      size_t cs = p;
      p += 2u;
      while (p + 1u < dir_len &&
             !(dir_str[p] == '*' && dir_str[p + 1u] == '/')) {
        p++;
      }
      p = (p + 1u < dir_len) ? (p + 2u) : dir_len;
      rc = c_low_sb_append_len(sb, dir_str + cs, p - cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (p + 1u < dir_len && dir_str[p] == '/' &&
               dir_str[p + 1u] == '/') {
      size_t cs = p;
      while (p < dir_len && dir_str[p] != '\n')
        p++;
      rc = c_low_sb_append_len(sb, dir_str + cs, p - cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (C_LOW_IS_ID_START(dir_str[p])) {
      size_t w_s = p;
      while (p < dir_len && C_LOW_IS_ID_CHAR(dir_str[p]))
        p++;
      if (p - w_s == 7u && memcmp(dir_str + w_s, "defined", 7u) == 0) {
        size_t q = p;
        int has_paren = 0;
        size_t id_s;
        size_t id_e;
        rc = c_low_skip_hspace(dir_str, q, dir_len, &q);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (q < dir_len && dir_str[q] == '(') {
          has_paren = 1;
          q++;
          rc = c_low_skip_hspace(dir_str, q, dir_len, &q);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        id_s = q;
        while (q < dir_len && C_LOW_IS_ID_CHAR(dir_str[q]))
          q++;
        id_e = q;
        if (has_paren) {
          rc = c_low_skip_hspace(dir_str, q, dir_len, &q);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (q < dir_len && dir_str[q] == ')') {
            q++;
          } else {
            id_e = id_s;
          }
        }
        if (id_e > id_s) {
          int st = -1;
          rc = gnulib_lookup_feature_macro(config, dir_str + id_s, id_e - id_s,
                                           &st);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (st != -1) {
            *out_changed = 1;
            rc = c_low_sb_append(sb, st ? "1" : "0");
            if (rc != CDD_C_SUCCESS)
              return rc;
            p = q;
            continue;
          }
        }
      }
      rc = c_low_sb_append_len(sb, dir_str + w_s, p - w_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = c_low_sb_append_len(sb, dir_str + p, 1u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p++;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates whether a lowered `#if` / `#elif` condition string is a
 * trivial compile-time zero (`0`, `(0)`, `!1`, `0 && ...`, `0 || 0`).
 *
 * @param[in] dir_str Full `#if ...` or `#elif ...` directive text.
 * @param[in] dir_len Byte length of `dir_str`.
 * @param[out] out_is_zero Set to 1 if condition trivially evaluates to 0.
 * @param[out] out_is_one Set to 1 if condition trivially evaluates to 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnulib_pp_cond_eval_const(const char *dir_str,
                                                          size_t dir_len,
                                                          int *out_is_zero,
                                                          int *out_is_one) {
  size_t p = 1u;
  size_t e = dir_len;
  size_t kw_s;
  size_t kw_len;
  int is_if = 0;
  int is_elif = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_zero = 0;
  *out_is_one = 0;
  rc = c_low_skip_hspace(dir_str, p, e, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  kw_s = p;
  while (p < e && C_LOW_IS_ID_CHAR(dir_str[p]))
    p++;
  kw_len = p - kw_s;
  rc = cdd_gnulib_key_matches("if", dir_str + kw_s, kw_len, &is_if);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_gnulib_key_matches("elif", dir_str + kw_s, kw_len, &is_elif);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!(is_if | is_elif)) {
    return CDD_C_SUCCESS;
  }

  /* Strip trailing comments and whitespace */
  {
    size_t k = p;
    while (k < e) {
      if (k + 1u < e && dir_str[k] == '/' &&
          (dir_str[k + 1u] == '*' || dir_str[k + 1u] == '/')) {
        e = k;
        break;
      }
      k++;
    }
  }
  while (p < e && GN_IS_HWS(dir_str[p]))
    p++;
  while (e > p && GN_IS_WS(dir_str[e - 1u])) {
    e--;
  }
  while (e >= p + 2u && ((dir_str[p] == '(') & (dir_str[e - 1u] == ')'))) {
    size_t k;
    int pd = 0;
    int wraps = 1;
    for (k = p; k < e; k++) {
      if (dir_str[k] == '(')
        pd++;
      else if (dir_str[k] == ')')
        pd--;
      if (pd == 0 && k + 1u < e) {
        wraps = 0;
        break;
      }
    }
    if (!wraps)
      break;
    p++;
    e--;
    while (p < e && GN_IS_HWS(dir_str[p]))
      p++;
    while (e > p && GN_IS_HWS(dir_str[e - 1u]))
      e--;
  }

  if (e - p == 1u && dir_str[p] == '1') {
    *out_is_one = 1;
  } else if (e - p == 1u && dir_str[p] == '0') {
    *out_is_zero = 1;
  } else if (e - p == 2u && memcmp(dir_str + p, "!1", 2u) == 0) {
    *out_is_zero = 1;
  } else if (e > p + 3u && dir_str[p] == '0' &&
             !C_LOW_IS_ID_CHAR(dir_str[p + 1u])) {
    size_t q = p + 1u;
    rc = c_low_skip_hspace(dir_str, q, e, &q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (q + 2u <= e && memcmp(dir_str + q, "&&", 2u) == 0) {
      /* Guard against `0 && x || 1` by requiring zero top-level `||` */
      size_t r = q + 2u;
      int pd = 0;
      int has_or = 0;
      while (r < e) {
        if (dir_str[r] == '(')
          pd++;
        else if (dir_str[r] == ')')
          pd--;
        else if (pd == 0 && r + 1u < e && memcmp(dir_str + r, "||", 2u) == 0) {
          has_or = 1;
          break;
        }
        r++;
      }
      if (!has_or) {
        *out_is_zero = 1;
      }
    } else if (q + 2u < e && memcmp(dir_str + q, "||", 2u) == 0) {
      size_t r = q + 2u;
      rc = c_low_skip_hspace(dir_str, r, e, &r);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (e - r == 1u && dir_str[r] == '0') {
        *out_is_zero = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Instantiates Gnulib `.in.h` `@VAR@` placeholders, lowers/elides
 * `# @INCLUDE_NEXT@`, folds `#if` feature macros, and splices canonical Gnulib
 * snippet marker comments (`c++defs.h`, `arg-nonnull.h`, `warn-on-use.h`).
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_inh_template(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated) {
  const char *snip_cache[3] = {NULL, NULL, NULL};
  cdd_token_t *toks;
  size_t total;
  size_t i;
  int subst_mode;
  int fold_features;
  int *zero_stack = NULL;
  int *had_true_stack;
  size_t pp_d = 0u;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  if (!tree->base_tokens) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;
  subst_mode =
      (config->num_at_substs > 0u || config->gnulib_default_zero != 0 ||
       config->unmatched_at_gnulib_default != NULL);
  fold_features =
      (!config->is_autoconf_config_h &&
       (config->num_autoconf_defines > 0u || config->num_autoconf_undefs > 0u));

  if (config->gnulib_snippet_dir && config->gnulib_snippet_dir[0] != '\0') {
    for (i = 0u; i < total; i++) {
      rc = gnulib_splice_trivia_chain(tree, toks[i].leading_trivia,
                                      config->gnulib_snippet_dir, snip_cache,
                                      out_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnulib_splice_trivia_chain(tree, toks[i].trailing_trivia,
                                      config->gnulib_snippet_dir, snip_cache,
                                      out_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  if (!subst_mode && !fold_features) {
    return CDD_C_SUCCESS;
  }

  zero_stack = (int *)C_CDD_CALLOC((total + 1u) * 2u, sizeof(int));
  if (!zero_stack) {
    return CDD_C_ERROR_MEMORY;
  }
  had_true_stack = zero_stack + (total + 1u);

  for (i = 0u; i < total; i++) {
    cdd_token_t *tk = &toks[i];
    int enclosing_zero = (pp_d > 0u) ? zero_stack[pp_d - 1u] : 0;

    if (tk->length == 0u)
      continue;

    if (tk->start[0] == '#') {
      const char *s = (const char *)tk->start;
      size_t len = tk->length;
      size_t p = 1u;

      rc = c_low_skip_hspace(s, p, len, &p);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      /* Detect `# @INCLUDE_NEXT@ ...` or `# @INCLUDE_NEXT_AS_FIRST_DIRECTIVE@`
       */
      if (subst_mode) {
        size_t kw_at_len = 0u;
        if (p + 14u <= len && memcmp(s + p, "@INCLUDE_NEXT@", 14u) == 0) {
          kw_at_len = 14u;
        } else if (p + 33u <= len &&
                   memcmp(s + p, "@INCLUDE_NEXT_AS_FIRST_DIRECTIVE@", 33u) ==
                       0) {
          kw_at_len = 33u;
        }
        if (kw_at_len > 0u) {
          const char *inc_kw = NULL;
          int kw_found = 0;
          size_t rest_s = p + kw_at_len;
          struct c_low_strbuf_t rest_sb;
          int rest_chg = 0;

          rc = gnulib_resolve_at_var(config, s + p + 1u, kw_at_len - 2u,
                                     &inc_kw, &kw_found);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          if (!kw_found) {
            rc = CDD_C_ERROR_INVALID_ARGUMENT;
            goto cleanup;
          }
          rc = c_low_skip_hspace(s, rest_s, len, &rest_s);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          memset(&rest_sb, 0, sizeof(rest_sb));
          rc = gnulib_subst_at_in_slice(config, s + rest_s, len - rest_s,
                                        &rest_sb, &rest_chg);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&rest_sb));
            goto cleanup;
          }

          /* Trim trailing horizontal whitespace on expanded header target */
          if (rest_sb.len > 0u) {
            size_t re = rest_sb.len;
            while (re > 0u && (rest_sb.data[re - 1u] == ' ' ||
                               rest_sb.data[re - 1u] == '\t' ||
                               rest_sb.data[re - 1u] == '\r')) {
              re--;
            }
            rest_sb.data[re] = '\0';
            rest_sb.len = re;
          }

          if (enclosing_zero || inc_kw[0] == '\0' || rest_sb.len == 0u) {
            rc = c_low_sb_free(&rest_sb);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            tk->start = (const uint8_t *)"";
            tk->length = 0u;
            *out_mutated = 1;
            continue;
          }

          {
            struct c_low_strbuf_t out_sb;
            const char *pooled = NULL;
            int is_msvc_or_watcom =
                ((config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY) |
                 (config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN) |
                 (config->target_profile == CDD_TARGET_PROFILE_WATCOM));
            memset(&out_sb, 0, sizeof(out_sb));
            if (strcmp(inc_kw, "include_next") == 0 && is_msvc_or_watcom) {
              rc = gnulib_lower_active_include_next(config, rest_sb.data,
                                                    &out_sb);
              if (rc != CDD_C_SUCCESS) {
                rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&rest_sb));
                rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&out_sb));
                goto cleanup;
              }
            } else {
              rc = c_low_sb_append_n(&out_sb, 4u, "#", inc_kw, " ",
                                     rest_sb.data);
              if (rc != CDD_C_SUCCESS) {
                rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&rest_sb));
                rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&out_sb));
                goto cleanup;
              }
            }
            rc = cdd_pool_string_safe(tree, out_sb.data, &pooled);
            if (rc != CDD_C_SUCCESS) {
              rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&rest_sb));
              rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&out_sb));
              goto cleanup;
            }
            rc =
                cdd_c_keep_err(c_low_sb_free(&rest_sb), c_low_sb_free(&out_sb));
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            tk->start = (const uint8_t *)pooled;
            tk->length = strlen(pooled);
            *out_mutated = 1;
            continue;
          }
        }
      }

      /* General `#...` directive `@VAR@` expansion + feature-macro folding */
      {
        struct c_low_strbuf_t sb1;
        struct c_low_strbuf_t sb2;
        int chg1 = 0;
        int chg2 = 0;
        const char *eff_s = s;
        size_t eff_len = len;

        memset(&sb1, 0, sizeof(sb1));
        memset(&sb2, 0, sizeof(sb2));

        if (subst_mode) {
          rc = gnulib_subst_at_in_slice(config, eff_s, eff_len, &sb1, &chg1);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb1));
            goto cleanup;
          }
          if (chg1) {
            eff_s = sb1.data;
            eff_len = sb1.len;
          }
        }

        if (fold_features) {
          rc = gnulib_fold_pp_feature_macros(config, eff_s, eff_len, &sb2,
                                             &chg2);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb1));
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb2));
            goto cleanup;
          }
          if (chg2) {
            eff_s = sb2.data;
            eff_len = sb2.len;
          }
        }

        if (chg1 || chg2) {
          const char *pooled = NULL;
          rc = cdd_pool_string_safe(tree, eff_s, &pooled);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb1));
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb2));
            goto cleanup;
          }
          tk->start = (const uint8_t *)pooled;
          tk->length = strlen(pooled);
          *out_mutated = 1;
        }

        /* Update `#if` zero-condition stack */
        if (tk->kind == CDD_TOKEN_PREPROC_IFDEF ||
            tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          int cond_z = 0;
          int cond_one = 0;
          rc = gnulib_pp_cond_eval_const((const char *)tk->start, tk->length,
                                         &cond_z, &cond_one);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb1));
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb2));
            goto cleanup;
          }
          zero_stack[pp_d] = (enclosing_zero || cond_z) ? 1 : 0;
          had_true_stack[pp_d] = (!enclosing_zero && cond_one) ? 1 : 0;
          pp_d++;
        } else if (tk->kind == CDD_TOKEN_PREPROC_ELIF && pp_d > 0u) {
          int parent_z = (pp_d >= 2u) ? zero_stack[pp_d - 2u] : 0;
          int cond_z = 0;
          int cond_one = 0;
          rc = gnulib_pp_cond_eval_const((const char *)tk->start, tk->length,
                                         &cond_z, &cond_one);
          if (rc != CDD_C_SUCCESS) {
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb1));
            rc_free = CDD_C_FIRST_ERR(rc_free, c_low_sb_free(&sb2));
            goto cleanup;
          }
          zero_stack[pp_d - 1u] =
              (parent_z || had_true_stack[pp_d - 1u] || cond_z) ? 1 : 0;
          if (!parent_z && cond_one)
            had_true_stack[pp_d - 1u] = 1;
        } else if (tk->kind == CDD_TOKEN_PREPROC_ELSE && pp_d > 0u) {
          int parent_z = (pp_d >= 2u) ? zero_stack[pp_d - 2u] : 0;
          zero_stack[pp_d - 1u] =
              (parent_z || had_true_stack[pp_d - 1u]) ? 1 : 0;
        } else if (tk->kind == CDD_TOKEN_PREPROC_ENDIF && pp_d > 0u) {
          pp_d--;
        }

        rc = cdd_c_keep_err(c_low_sb_free(&sb1), c_low_sb_free(&sb2));
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        continue;
      }
    }

    /* Non-preprocessor C token `@VAR@` triple substitution */
    if (subst_mode && tk->length == 1u && tk->start[0] == '@' &&
        i + 2u < total && toks[i + 2u].length == 1u &&
        toks[i + 2u].start[0] == '@' && !tk->trailing_trivia &&
        !toks[i + 1u].leading_trivia && !toks[i + 1u].trailing_trivia &&
        !toks[i + 2u].leading_trivia &&
        C_LOW_IS_ID_START(toks[i + 1u].start[0])) {
      const char *val = NULL;
      int found = 0;
      const char *pooled = NULL;
      rc = gnulib_resolve_at_var(config, (const char *)toks[i + 1u].start,
                                 toks[i + 1u].length, &val, &found);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (!found) {
        rc = CDD_C_ERROR_INVALID_ARGUMENT;
        goto cleanup;
      }
      rc = cdd_pool_string_safe(tree, val, &pooled);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      tk->start = (const uint8_t *)pooled;
      tk->length = strlen(pooled);
      tk->trailing_trivia = toks[i + 2u].trailing_trivia;
      toks[i + 2u].trailing_trivia = NULL;
      toks[i + 1u].start = (const uint8_t *)"";
      toks[i + 1u].length = 0u;
      toks[i + 2u].start = (const uint8_t *)"";
      toks[i + 2u].length = 0u;
      *out_mutated = 1;
      i += 2u;
    }
  }

  rc = CDD_C_SUCCESS;

cleanup:;
  C_CDD_FREE(zero_stack);
  return cdd_c_keep_err(rc, rc_free);
}
