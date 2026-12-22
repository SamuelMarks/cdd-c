/**
 * @file autoconf_config.c
 * @brief Autoconf `config_h.in` `#undef` lowering, `AC_INIT` /
 * `.tarball-version` `PACKAGE*` extraction, outer include guard, and
 * `CDD_PASS_GNULIB` dispatcher.
 */

/* clang-format off */
#include "transformers/gnulib_template/gnulib_template_internal.h"
#include <string.h>
/* clang-format on */

/** @brief Branch-minimal ASCII whitespace predicate (`' '`, `'\t'`, `'\r'`,
 * `'\n'`). */
#define AC_IS_WS(c)                                                            \
  (((c) == ' ') | ((c) == '\t') | ((c) == '\r') | ((c) == '\n'))

/** @brief Branch-minimal Autoconf tarname lowercase/digit/`_` keep predicate.
 */
#define AC_IS_TAR_KEEP(uc)                                                     \
  ((((uc) >= 'a') & ((uc) <= 'z')) | (((uc) >= '0') & ((uc) <= '9')) |         \
   ((uc) == '_'))

/*
 * @brief Checks whether NUL-terminated `key` equals `slice[0..slice_len)`.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_key_matches(const char *key,
                                                const char *slice,
                                                size_t slice_len, int *out_eq) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_eq = (key != NULL && strlen(key) == slice_len &&
             memcmp(key, slice, slice_len) == 0)
                ? 1
                : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Frees a heap-allocated `cdd_key_val_t` array whose `key` and `value`
 * strings are also heap-allocated.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_key_vals_free(cdd_key_val_t *defs,
                                                  size_t num_defs) {
  size_t i;
  if (!defs) {
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < num_defs; i++) {
    if (defs[i].key) {
      C_CDD_FREE((void *)(uintptr_t)defs[i].key);
    }
    if (defs[i].value) {
      C_CDD_FREE((void *)(uintptr_t)defs[i].value);
    }
  }
  C_CDD_FREE(defs);
  return CDD_C_SUCCESS;
}

/**
 * @brief Duplicates `src[0..len)` as a NUL-terminated heap string.
 *
 * @param[in] src Source character bytes.
 * @param[in] len Number of bytes to copy.
 * @param[out] out_dup Receives newly allocated string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t autoconf_strndup(const char *src, size_t len,
                                                 char **out_dup) {
  char *d;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  d = (char *)C_CDD_MALLOC(len + 1u);
  if (!d) {
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(d, src, len);
  d[len] = '\0';
  *out_dup = d;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a C-string-literal quoted `(key, "\"val\"")` entry onto a
 * heap-allocated `cdd_key_val_t` vector.
 *
 * @param[in,out] io_arr Pointer to dynamic `cdd_key_val_t` array.
 * @param[in,out] io_count Current entry count in `*io_arr`.
 * @param[in] key Macro name string.
 * @param[in] raw_val Unquoted string value to wrap in `"..."`.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t
autoconf_append_quoted_kv(cdd_key_val_t **io_arr, size_t *io_count,
                          const char *key, const char *raw_val) {
  struct c_low_strbuf_t qsb;
  char *kdup = NULL;
  char *vdup = NULL;
  cdd_key_val_t *narr;
  size_t i;
  size_t rlen = strlen(raw_val);
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&qsb, 0, sizeof(qsb));
  rc = c_low_sb_append(&qsb, "\"");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
  }
  for (i = 0; i < rlen; i++) {
    if (raw_val[i] == '"' || raw_val[i] == '\\') {
      rc = c_low_sb_append(&qsb, "\\");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
      }
    }
    rc = c_low_sb_append_len(&qsb, raw_val + i, 1u);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
    }
  }
  rc = c_low_sb_append(&qsb, "\"");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
  }

  rc = autoconf_strndup(key, strlen(key), &kdup);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
  }
  rc = autoconf_strndup(qsb.data, qsb.len, &vdup);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(kdup);
    return cdd_c_keep_err(rc, c_low_sb_free(&qsb));
  }
  rc = c_low_sb_free(&qsb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(kdup);
    C_CDD_FREE(vdup);
    return rc;
  }

  narr = (cdd_key_val_t *)C_CDD_REALLOC(*io_arr, (*io_count + 1u) *
                                                     sizeof(cdd_key_val_t));
  if (!narr) {
    C_CDD_FREE(kdup);
    C_CDD_FREE(vdup);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_count].key = kdup;
  narr[*io_count].value = vdup;
  *io_arr = narr;
  *io_count += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Trims leading/trailing ASCII whitespace and outer M4 `[...]` brackets
 * from `src[s..e)` into `*out_s` and `*out_e`.
 *
 * @param[in] src Buffer containing M4 argument slice.
 * @param[in] s Inclusive start index.
 * @param[in] e Exclusive end index.
 * @param[out] out_s Trimmed inclusive start index.
 * @param[out] out_e Trimmed exclusive end index.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t autoconf_trim_m4_arg(const char *src, size_t s,
                                                     size_t e, size_t *out_s,
                                                     size_t *out_e) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (s < e && AC_IS_WS(src[s])) {
    s++;
  }
  while (e > s && AC_IS_WS(src[e - 1u])) {
    e--;
  }
  if (e >= s + 2u && src[s] == '[' && src[e - 1u] == ']') {
    size_t k;
    int bd = 0;
    int wraps_all = 1;
    for (k = s; k < e; k++) {
      if (src[k] == '[')
        bd++;
      else if (src[k] == ']')
        bd--;
      if (bd == 0 && k + 1u < e) {
        wraps_all = 0;
        break;
      }
    }
    if (wraps_all) {
      s++;
      e--;
    }
  }
  *out_s = s;
  *out_e = e;
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates the active (non-commented) `AC_INIT(` invocation in `ac_text`
 * and splits up to 5 M4 arguments.
 *
 * @param[in] ac_text Null-terminated `configure.ac` source buffer.
 * @param[out] args_s Array of 5 argument start offsets.
 * @param[out] args_e Array of 5 argument end offsets.
 * @param[out] out_nargs Number of parsed `AC_INIT` arguments (`1..5`).
 * @return CDD_C_SUCCESS on match, or CDD_C_ERROR_INVALID_ARGUMENT if missing.
 */
static NO_DISCARD cdd_c_error_t autoconf_parse_ac_init_args(const char *ac_text,
                                                            size_t args_s[5],
                                                            size_t args_e[5],
                                                            size_t *out_nargs) {
  size_t len = strlen(ac_text);
  size_t p = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_nargs = 0u;
  while (p < len) {
    if (ac_text[p] == '#') {
      while (p < len && ac_text[p] != '\n')
        p++;
      continue;
    }
    if (p + 3u <= len && memcmp(ac_text + p, "dnl", 3u) == 0 &&
        (p == 0u || !C_LOW_IS_ID_CHAR(ac_text[p - 1u])) &&
        !C_LOW_IS_ID_CHAR(ac_text[p + 3u])) {
      while (p < len && ac_text[p] != '\n')
        p++;
      continue;
    }
    if (p + 7u <= len && memcmp(ac_text + p, "AC_INIT", 7u) == 0 &&
        (p == 0u || !C_LOW_IS_ID_CHAR(ac_text[p - 1u])) &&
        !C_LOW_IS_ID_CHAR(ac_text[p + 7u])) {
      size_t q = p + 7u;
      while (q < len && (ac_text[q] == ' ' || ac_text[q] == '\t'))
        q++;
      if (q < len && ac_text[q] == '(') {
        size_t cur_s = q + 1u;
        size_t k = q + 1u;
        int pd = 1;
        int bd = 0;
        size_t nargs = 0u;
        while (k < len) {
          char ch = ac_text[k];
          if (ch == '[') {
            bd++;
          } else if (ch == ']' && bd > 0) {
            bd--;
          } else if (bd == 0) {
            if (ch == '(') {
              pd++;
            } else if (ch == ')') {
              pd--;
              if (pd == 0) {
                if (nargs < 5u) {
                  rc = autoconf_trim_m4_arg(ac_text, cur_s, k, &args_s[nargs],
                                            &args_e[nargs]);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  nargs++;
                }
                break;
              }
            } else if (ch == ',' && pd == 1) {
              if (nargs < 5u) {
                rc = autoconf_trim_m4_arg(ac_text, cur_s, k, &args_s[nargs],
                                          &args_e[nargs]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                nargs++;
              }
              cur_s = k + 1u;
            }
          }
          k++;
        }
        if (pd == 0) {
          *out_nargs = nargs;
          return CDD_C_SUCCESS;
        }
      }
    }
    p++;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/*
 * @brief Extracts `PACKAGE*` and `VERSION` macro definitions from an Autoconf
 * `configure.ac` buffer (`AC_INIT`) and optional `.tarball-version` override.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_extract_ac_init_text(
    const char *ac_text, const char *tarball_ver, cdd_key_val_t **out_defs,
    size_t *out_num_defs) {
  cdd_key_val_t *defs = NULL;
  size_t ndefs = 0u;
  char ver_buf[128];
  size_t vlen = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_defs || !out_num_defs || (!ac_text && !tarball_ver)) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_defs = NULL;
  *out_num_defs = 0u;

  ver_buf[0] = '\0';
  if (tarball_ver) {
    size_t vs = 0u;
    size_t ve = strlen(tarball_ver);
    while (vs < ve && (tarball_ver[vs] == ' ' || tarball_ver[vs] == '\t' ||
                       tarball_ver[vs] == '\r' || tarball_ver[vs] == '\n')) {
      vs++;
    }
    {
      size_t nl = vs;
      while (nl < ve && tarball_ver[nl] != '\r' && tarball_ver[nl] != '\n')
        nl++;
      ve = nl;
    }
    while (ve > vs &&
           (tarball_ver[ve - 1u] == ' ' || tarball_ver[ve - 1u] == '\t')) {
      ve--;
    }
    vlen = ve - vs;
    if (vlen >= sizeof(ver_buf)) {
      vlen = sizeof(ver_buf) - 1u;
    }
    if (vlen > 0u) {
      memcpy(ver_buf, tarball_ver + vs, vlen);
    }
    ver_buf[vlen] = '\0';
  }

  if (!ac_text) {
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_VERSION", ver_buf);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "VERSION", ver_buf);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    *out_defs = defs;
    *out_num_defs = ndefs;
    return CDD_C_SUCCESS;
  }

  {
    size_t args_s[5] = {0u, 0u, 0u, 0u, 0u};
    size_t args_e[5] = {0u, 0u, 0u, 0u, 0u};
    size_t nargs = 0u;
    char pkg_name[128];
    char pkg_ver[128];
    char pkg_bug[192];
    char pkg_tar[128];
    char pkg_url[256];
    char pkg_str[256];
    int is_gnu_pkg = 0;
    size_t n;

    rc = autoconf_parse_ac_init_args(ac_text, args_s, args_e, &nargs);
    if (rc != CDD_C_SUCCESS)
      return rc;

    n = args_e[0] - args_s[0];
    if (n >= sizeof(pkg_name))
      n = sizeof(pkg_name) - 1u;
    if (n > 0u)
      memcpy(pkg_name, ac_text + args_s[0], n);
    pkg_name[n] = '\0';

    if ((pkg_name[0] == 'G' || pkg_name[0] == 'g') &&
        (pkg_name[1] == 'N' || pkg_name[1] == 'n') &&
        (pkg_name[2] == 'U' || pkg_name[2] == 'u') && pkg_name[3] == ' ') {
      is_gnu_pkg = 1;
    }

    if (vlen > 0u) {
      memcpy(pkg_ver, ver_buf, vlen + 1u);
    } else if (nargs >= 2u) {
      size_t vn = args_e[1] - args_s[1];
      if (vn >= sizeof(pkg_ver))
        vn = sizeof(pkg_ver) - 1u;
      if (vn > 0u)
        memcpy(pkg_ver, ac_text + args_s[1], vn);
      pkg_ver[vn] = '\0';
      if (strstr(pkg_ver, "m4_esyscmd") != NULL) {
        pkg_ver[0] = '\0';
      }
    } else {
      pkg_ver[0] = '\0';
    }

    if (nargs >= 3u) {
      size_t bn = args_e[2] - args_s[2];
      if (bn >= sizeof(pkg_bug))
        bn = sizeof(pkg_bug) - 1u;
      if (bn > 0u)
        memcpy(pkg_bug, ac_text + args_s[2], bn);
      pkg_bug[bn] = '\0';
    } else {
      pkg_bug[0] = '\0';
    }

    if (nargs >= 4u && args_e[3] > args_s[3]) {
      size_t tn = args_e[3] - args_s[3];
      if (tn >= sizeof(pkg_tar))
        tn = sizeof(pkg_tar) - 1u;
      memcpy(pkg_tar, ac_text + args_s[3], tn);
      pkg_tar[tn] = '\0';
    } else {
      const char *base_nm = is_gnu_pkg ? (pkg_name + 4) : pkg_name;
      size_t ti = 0u;
      size_t bi;
      for (bi = 0u; base_nm[bi] != '\0'; bi++) {
        unsigned char uc = (unsigned char)base_nm[bi];
        if (((uc >= 'A') & (uc <= 'Z')) != 0) {
          pkg_tar[ti++] = (char)(uc + ('a' - 'A'));
        } else if (AC_IS_TAR_KEEP(uc)) {
          pkg_tar[ti++] = (char)uc;
        } else {
          pkg_tar[ti++] = '-';
        }
      }
      pkg_tar[ti] = '\0';
    }

    if (nargs >= 5u && args_e[4] > args_s[4]) {
      size_t un = args_e[4] - args_s[4];
      if (un >= sizeof(pkg_url))
        un = sizeof(pkg_url) - 1u;
      memcpy(pkg_url, ac_text + args_s[4], un);
      pkg_url[un] = '\0';
    } else if (is_gnu_pkg && pkg_tar[0] != '\0') {
      CDD_STRCPY(pkg_url, sizeof(pkg_url), "https://www.gnu.org/software/");
      CDD_STRCAT(pkg_url, sizeof(pkg_url), pkg_tar);
      CDD_STRCAT(pkg_url, sizeof(pkg_url), "/");
    } else {
      pkg_url[0] = '\0';
    }

    if (pkg_name[0] != '\0' && pkg_ver[0] != '\0') {
      CDD_STRCPY(pkg_str, sizeof(pkg_str), pkg_name);
      CDD_STRCAT(pkg_str, sizeof(pkg_str), " ");
      CDD_STRCAT(pkg_str, sizeof(pkg_str), pkg_ver);
    } else if (pkg_name[0] != '\0') {
      CDD_STRCPY(pkg_str, sizeof(pkg_str), pkg_name);
    } else {
      CDD_STRCPY(pkg_str, sizeof(pkg_str), pkg_ver);
    }

    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE", pkg_tar);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_NAME", pkg_name);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_TARNAME", pkg_tar);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_VERSION", pkg_ver);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_STRING", pkg_str);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_BUGREPORT", pkg_bug);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "PACKAGE_URL", pkg_url);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
    rc = autoconf_append_quoted_kv(&defs, &ndefs, "VERSION", pkg_ver);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_gnulib_key_vals_free(defs, ndefs));
    }
  }

  *out_defs = defs;
  *out_num_defs = ndefs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a formatted `#include` line for `hdr` onto `sb`.
 *
 * @param[in,out] sb Target string buffer.
 * @param[in] hdr Header specification (`<foo.h>`, `"foo.h"`, or bare `foo.h`).
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
autoconf_sb_append_include_line(struct c_low_strbuf_t *sb, const char *hdr) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (hdr[0] == '<' || hdr[0] == '"') {
    rc = c_low_sb_append_n(sb, 3u, "#include ", hdr, "\n");
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = c_low_sb_append_n(sb, 3u, "#include <", hdr, ">\n");
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `needle` already occurs in any preprocessor token of
 * `tree->base_tokens`.
 *
 * @param[in] tree Target CST tree.
 * @param[in] needle Substring to search for.
 * @param[out] out_found Set to 1 if `needle` is present, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t autoconf_tree_has_pp_substr(
    const cdd_cst_tree_t *tree, const char *needle, int *out_found) {
  size_t nlen = strlen(needle);
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  if (!tree->base_tokens)
    return CDD_C_SUCCESS;
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    if (tk->length >= nlen && tk->start[0] == '#') {
      size_t p;
      for (p = 0; p + nlen <= tk->length; p++) {
        if (memcmp(tk->start + p, needle, nlen) == 0) {
          *out_found = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a raw C/preprocessor snippet node at the end of `tree->root`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] snippet Null-terminated C/preprocessor text to append.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t autoconf_append_root(cdd_cst_tree_t *tree,
                                                     const char *snippet) {
  cdd_cst_node_t *tail_node = NULL;
  cdd_cst_builder_t bld;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &tail_node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cst_builder_init(&bld, tree, tail_node);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_node_free(tail_node));
  }
  rc = cdd_cst_bld_snippet(&bld, snippet);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_node_free(tail_node),
                                             cdd_cst_builder_free(&bld)));
  }
  rc = cdd_cst_insert_child_node_at(tree->root, tree->root->num_children,
                                    tail_node);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_node_free(tail_node),
                                             cdd_cst_builder_free(&bld)));
  }
  return cdd_cst_builder_free(&bld);
}

/*
 * @brief Lowers Autoconf `config_h.in` `#undef` directives, outer header
 * guards, and prepended/appended `#include` directives in `tree`.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_autoconf_config(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated) {
  size_t i;
  int need_guard = 0;
  struct c_low_strbuf_t top_sb;
  struct c_low_strbuf_t bot_sb;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;

  if (tree->base_tokens &&
      (config->is_autoconf_config_h || config->num_autoconf_defines > 0u ||
       config->num_autoconf_undefs > 0u)) {
    cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;

    for (i = 0; i < total; i++) {
      cdd_token_t *tk = &toks[i];
      const char *s;
      size_t len;
      size_t p;
      size_t key_s;
      size_t key_len;
      int matched_def = 0;
      const char *def_val = NULL;
      int matched_undef = 0;
      int is_def_dir = 0;

      if (tk->length < 6u || tk->start[0] != '#')
        continue;
      s = (const char *)tk->start;
      len = tk->length;
      p = 1u;
      rc = c_low_skip_hspace(s, p, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p + 5u < len && memcmp(s + p, "undef", 5u) == 0 &&
          (s[p + 5u] == ' ' || s[p + 5u] == '\t')) {
        p += 5u;
      } else if (config->is_autoconf_config_h && p + 6u < len &&
                 memcmp(s + p, "define", 6u) == 0 &&
                 (s[p + 6u] == ' ' || s[p + 6u] == '\t')) {
        is_def_dir = 1;
        p += 6u;
      } else {
        continue;
      }
      rc = c_low_skip_hspace(s, p, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p >= len || !C_LOW_IS_ID_START(s[p]))
        continue;
      key_s = p;
      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      key_len = p - key_s;
      if (is_def_dir) {
        if (p < len && s[p] == '(')
          continue;
        while (p < len && !(p + 1u < len && s[p] == '/' && s[p + 1u] == '*'))
          p++;
        if (p < len && (s[p - 1u] == ' ' || s[p - 1u] == '\t'))
          p--;
      }

      {
        size_t di = config->num_autoconf_defines;
        while (di > 0u) {
          int eq = 0;
          di--;
          rc = cdd_gnulib_key_matches(config->autoconf_defines[di].key,
                                      s + key_s, key_len, &eq);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq) {
            matched_def = 1;
            def_val = config->autoconf_defines[di].value
                          ? config->autoconf_defines[di].value
                          : "1";
            break;
          }
        }
      }

      if (!matched_def) {
        size_t ui;
        for (ui = 0u; ui < config->num_autoconf_undefs; ui++) {
          int eq = 0;
          rc = cdd_gnulib_key_matches(config->autoconf_undefs[ui], s + key_s,
                                      key_len, &eq);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq) {
            matched_undef = 1;
            break;
          }
        }
      }

      if (matched_def || matched_undef ||
          (!is_def_dir && config->is_autoconf_config_h)) {
        struct c_low_strbuf_t rsb;
        const char *pooled = NULL;
        memset(&rsb, 0, sizeof(rsb));
        if (matched_def) {
          rc = c_low_sb_append(&rsb, "#define ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          rc = c_low_sb_append_len(&rsb, s + key_s, key_len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          if (def_val[0] != '\0') {
            rc = c_low_sb_append_n(&rsb, 2u, " ", def_val);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
            }
          }
        } else {
          rc = c_low_sb_append(&rsb, "/* #undef ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          rc = c_low_sb_append_len(&rsb, s + key_s, key_len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          rc = c_low_sb_append(&rsb, " */");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
        }
        if (p < len) {
          rc = c_low_sb_append_len(&rsb, s + p, len - p);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
        }
        rc = cdd_pool_string_safe(tree, rsb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
        rc = c_low_sb_free(&rsb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tk->start = (const uint8_t *)pooled;
        tk->length = strlen(pooled);
        *out_mutated = 1;
      }
    }
  }

  if (config->config_guard && config->config_guard[0] != '\0') {
    int has_guard = 0;
    rc = autoconf_tree_has_pp_substr(tree, config->config_guard, &has_guard);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!has_guard) {
      need_guard = 1;
    }
  }

  memset(&top_sb, 0, sizeof(top_sb));
  memset(&bot_sb, 0, sizeof(bot_sb));

  if (need_guard) {
    rc = c_low_sb_append_n(&top_sb, 5u, "#ifndef ", config->config_guard,
                           "\n#define ", config->config_guard, " 1\n");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&top_sb), c_low_sb_free(&bot_sb)));
    }
  }

  if (config->num_prepend_includes > 0u) {
    for (i = 0; i < config->num_prepend_includes; i++) {
      const char *hdr = config->prepend_includes[i];
      if (hdr && hdr[0] != '\0') {
        int already = 0;
        rc = autoconf_tree_has_pp_substr(tree, hdr, &already);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&top_sb),
                                                   c_low_sb_free(&bot_sb)));
        }
        if (!already) {
          rc = autoconf_sb_append_include_line(&top_sb, hdr);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&top_sb),
                                                     c_low_sb_free(&bot_sb)));
          }
        }
      }
    }
  }

  if (config->num_append_includes > 0u) {
    for (i = 0; i < config->num_append_includes; i++) {
      const char *hdr = config->append_includes[i];
      if (hdr && hdr[0] != '\0') {
        int already = 0;
        rc = autoconf_tree_has_pp_substr(tree, hdr, &already);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&top_sb),
                                                   c_low_sb_free(&bot_sb)));
        }
        if (!already) {
          if (bot_sb.len == 0u) {
            rc = c_low_sb_append(&bot_sb, "\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&top_sb),
                                                       c_low_sb_free(&bot_sb)));
            }
          }
          rc = autoconf_sb_append_include_line(&bot_sb, hdr);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&top_sb),
                                                     c_low_sb_free(&bot_sb)));
          }
        }
      }
    }
  }

  if (need_guard) {
    if (bot_sb.len == 0u) {
      rc = c_low_sb_append(&bot_sb, "\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&top_sb), c_low_sb_free(&bot_sb)));
      }
    }
    rc = c_low_sb_append_n(&bot_sb, 3u, "#endif /* ", config->config_guard,
                           " */\n");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&top_sb), c_low_sb_free(&bot_sb)));
    }
  }

  if (top_sb.len > 0u) {
    rc = c_low_prepend_root(tree, top_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&top_sb), c_low_sb_free(&bot_sb)));
    }
    *out_mutated = 1;
  }

  if (bot_sb.len > 0u) {
    rc = autoconf_append_root(tree, bot_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&top_sb), c_low_sb_free(&bot_sb)));
    }
    *out_mutated = 1;
  }

  rc = c_low_sb_free(&top_sb);
  return cdd_c_keep_err(rc, c_low_sb_free(&bot_sb));
}

/*
 * @brief Instantiates Autoconf `config_h.in`, Gnulib `.in.h`, and Glibc `.gl.h`
 * templates at the CST level (`CDD_PASS_GNULIB`).
 */
NO_DISCARD cdd_c_error_t cdd_transform_gnulib(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int mutated = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config) {
    return CDD_C_SUCCESS;
  }

  rc = cdd_gnulib_apply_autoconf_config(tree, config, &mutated);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (mutated) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  mutated = 0;
  rc = cdd_gnulib_apply_inh_template(tree, config, &mutated);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (mutated) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  mutated = 0;
  rc = cdd_gnulib_apply_glibc_glh(tree, config, &mutated);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (mutated) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}
