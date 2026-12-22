/**
 * @file cli_cst_runner.c
 * @brief Out-of-tree staging, local header discovery, C89/C++ special-source
 * detection, file transformation execution, and Ninja/Make depfile emission.
 */
/* clang-format off */
#include "routes/parse/cli_cst_internal.h"
/* clang-format on */

/* Checks whether a canonicalized path `norm_cand` is strictly contained
 * inside canonicalized directory `norm_root`. */
cdd_c_error_t cdd_cli_path_is_under_root(const char *norm_root,
                                         const char *norm_cand, int *out_inside,
                                         const char **out_rel_tail) {
  size_t rlen;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_inside = 0;
  *out_rel_tail = NULL;
  if (strcmp(norm_root, ".") == 0) {
    if (norm_cand[0] != '/' && strchr(norm_cand, ':') == NULL &&
        strncmp(norm_cand, "..", 2) != 0) {
      *out_inside = 1;
      *out_rel_tail = norm_cand;
    }
    return CDD_C_SUCCESS;
  }
  rlen = strlen(norm_root);
  if (strncmp(norm_cand, norm_root, rlen) == 0 && norm_cand[rlen] == '/') {
    *out_inside = 1;
    *out_rel_tail = norm_cand + rlen + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a deterministic staging output path inside
 * `<out_dir>/__cdd_escaped/...` for a relative include `norm_cand` that escaped
 * above `norm_root`.
 *
 * @param[in] norm_root Canonicalized `--root-dir` path.
 * @param[in] out_dir Destination `--out-dir` path.
 * @param[in] norm_cand Canonicalized escaped header path.
 * @param[out] out_staged Newly allocated staged destination file path.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_resolve_escaped_stage_path(const char *norm_root, const char *out_dir,
                               const char *norm_cand, char **out_staged) {
  size_t common_slash = 0;
  size_t i = 0;
  const char *tail;
  char *esc_base = NULL;
  cdd_c_error_t rc;

  while (norm_root[i] != '\0' && norm_root[i] == norm_cand[i]) {
    if (norm_cand[i] == '/')
      common_slash = i + 1;
    i++;
  }
  tail = norm_cand + common_slash;
  while (strncmp(tail, "../", 3) == 0)
    tail += 3;

  rc = fs_path_join(out_dir, "__cdd_escaped", &esc_base);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = fs_path_join(esc_base, tail, out_staged);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(esc_base);
    return rc;
  }
  C_CDD_FREE(esc_base);
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a normalized relative `#include` path (`/` separators) from
 * `dirname(from_dest_file)` to `to_dest_file`.
 *
 * @param[in] from_dest_file Destination file path containing the `#include`.
 * @param[in] to_dest_file Staged destination file path of the target header.
 * @param[out] out_rel Newly allocated relative path string.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_compute_relative_include(
    const char *from_dest_file, const char *to_dest_file, char **out_rel) {
  char *from_dir_raw = NULL;
  char *norm_from = NULL;
  char *norm_to = NULL;
  size_t common_len = 0;
  size_t up_count = 0;
  const char *rem_from;
  const char *rem_to;
  char *buf = NULL;
  size_t cap;
  size_t w = 0;
  size_t u;
  cdd_c_error_t rc;

  rc = get_dirname(from_dest_file, &from_dir_raw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = fs_path_normalize(from_dir_raw, &norm_from);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(from_dir_raw);
    return rc;
  }
  C_CDD_FREE(from_dir_raw);
  rc = fs_path_normalize(to_dest_file, &norm_to);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_from);
    return rc;
  }

  if (strcmp(norm_from, ".") == 0) {
    C_CDD_FREE(norm_from);
    *out_rel = norm_to;
    return CDD_C_SUCCESS;
  }

  {
    size_t i = 0;
    while (norm_from[i] != '\0' && norm_from[i] == norm_to[i]) {
      if (norm_from[i] == '/')
        common_len = i;
      i++;
    }
    if (norm_from[i] == '\0' && norm_to[i] == '/')
      common_len = i;
  }

  rem_from = norm_from + common_len;
  if (*rem_from == '/')
    rem_from++;
  rem_to = norm_to + common_len;
  if (*rem_to == '/')
    rem_to++;

  if (*rem_from != '\0') {
    const char *s = rem_from;
    up_count = 1;
    while (*s != '\0') {
      if (*s == '/')
        up_count++;
      s++;
    }
  }

  cap = up_count * 3u + strlen(rem_to) + 2u;
  buf = (char *)C_CDD_MALLOC(cap);
  if (!buf) {
    C_CDD_FREE(norm_to);
    C_CDD_FREE(norm_from);
    return CDD_C_ERROR_MEMORY;
  }
  for (u = 0; u < up_count; u++) {
    memcpy(buf + w, "../", 3);
    w += 3;
  }
  {
    size_t tlen = strlen(rem_to);
    memcpy(buf + w, rem_to, tlen);
    w += tlen;
  }
  buf[w] = '\0';

  C_CDD_FREE(norm_to);
  C_CDD_FREE(norm_from);
  *out_rel = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the destination path for `-o <file>` or `--out-dir <dir>`.
 *
 * @param[in] filepath Input file path (or `"-"` for stdin).
 * @param[in] opts Parsed CLI options.
 * @param[out] out_resolved Newly allocated output file path string.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t resolve_output_filepath(
    const char *filepath, const struct cli_cst_options_t *opts,
    char **out_resolved) {
  char *base = NULL;
  cdd_c_error_t rc;

  if (opts->out_file) {
    return c_cdd_strdup(opts->out_file, out_resolved);
  }

  if (!opts->is_flat && opts->root_dir) {
    char *norm_root = NULL;
    char *norm_fp = NULL;
    int is_inside = 0;
    const char *rel_tail = NULL;
    rc = fs_path_normalize(opts->root_dir, &norm_root);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_path_normalize(filepath, &norm_fp);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(norm_root);
      return rc;
    }
    rc = cdd_cli_path_is_under_root(norm_root, norm_fp, &is_inside, &rel_tail);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return rc;
    }
    if (is_inside) {
      rc = fs_path_join(opts->out_dir, rel_tail, out_resolved);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_fp);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return CDD_C_SUCCESS;
    }
    if (opts->rewrite_escaped_includes) {
      rc = cli_resolve_escaped_stage_path(norm_root, opts->out_dir, norm_fp,
                                          out_resolved);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_fp);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return CDD_C_SUCCESS;
    }
    C_CDD_FREE(norm_fp);
    C_CDD_FREE(norm_root);
  }

  if (!opts->is_flat && filepath[0] != '/' && filepath[0] != '\\' &&
      strstr(filepath, "..") == NULL && strchr(filepath, ':') == NULL) {
    return fs_path_join(opts->out_dir, filepath, out_resolved);
  }

  rc = get_basename(filepath, &base);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = fs_path_join(opts->out_dir, base, out_resolved);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(base);
    return rc;
  }
  C_CDD_FREE(base);
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes transformed output atomically to an explicit out-of-tree file
 * path, creating parent directories if needed and preserving mtimes when
 * unchanged.
 *
 * @param[in] dest_path Target file path to write.
 * @param[in] content Null-terminated emitted C source.
 * @param[in] is_dry_run Non-zero to print dry-run notice without writing.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t write_out_of_tree_file(const char *dest_path,
                                                       const char *content,
                                                       int is_dry_run) {
  cdd_c_error_t rc;

  if (is_dry_run) {
    fprintf(stdout, "Would write %s (dry run).\n", dest_path);
    return CDD_C_SUCCESS;
  }
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_IO;
#endif
  rc = fs_atomic_write_file(dest_path, content);
  if (rc != CDD_C_SUCCESS) {
    if (rc == CDD_C_ERROR_INVALID_ARGUMENT) {
      fprintf(stderr, "Error opening %s for writing\n", dest_path);
    }
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Balances any unclosed `(`, `[`, or `{` delimiters and open `#if` /
 * `#ifdef` / `#ifndef` preprocessor conditionals at the end of a parent
 * translation-unit prefix `raw[0..len)` in-place inside `buf` (which has
 * capacity `len + 320`) so mid-function `#include "..."` templates (including
 * includes nested inside `#ifdef ... #else ... #endif` blocks) parse cleanly.
 *
 * @param[in,out] buf Mutable NUL-terminated prefix buffer (`len` bytes).
 * @param[in] len Initial prefix length.
 * @param[out] out_unclosed_depth Receives initial unclosed delimiter depth.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
cli_balance_preproc_ctx(char *buf, size_t len, int *out_unclosed_depth) {
  char stack[60];
  size_t pp_saved_depth[16];
  unsigned char pp_is_cxx[16];
  size_t depth = 0;
  size_t pp_depth = 0;
  size_t i = 0;
  size_t w = len;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  while (i < len) {
    char c = buf[i];
    if (c == '/' && buf[i + 1] == '*') {
      i += 2;
      while (!(buf[i] == '*' && buf[i + 1] == '/'))
        i++;
      i += 2;
      continue;
    }
    if (c == '/' && buf[i + 1] == '/') {
      while (buf[i] != '\n')
        i++;
      continue;
    }
    if (c == '"' || c == '\'') {
      char q = c;
      i++;
      while (buf[i] != q) {
        if (buf[i] == '\\')
          i++;
        i++;
      }
      i++;
      continue;
    }
    if (c == '#') {
      size_t k = i + 1;
      size_t kl = 0;
      char kw[9];
      while (buf[k] == ' ' || buf[k] == '\t')
        k++;
      while (kl < 8 && buf[k + kl] >= 'a' && buf[k + kl] <= 'z') {
        kw[kl] = buf[k + kl];
        kl++;
      }
      kw[kl] = '\0';
      if (strcmp(kw, "if") == 0 || strcmp(kw, "ifdef") == 0 ||
          strcmp(kw, "ifndef") == 0) {
        if (pp_depth < 16) {
          size_t m = k + kl;
          int has_cxx = 0;
          int has_neg_or = 0;
          while (buf[m] != '\n') {
            if (buf[m] == '!' || buf[m] == '|')
              has_neg_or = 1;
            else if (strncmp(buf + m, "__cplusplus", 11) == 0)
              has_cxx = 1;
            m++;
          }
          pp_is_cxx[pp_depth] =
              (unsigned char)(kw[2] != 'n' && has_cxx && !has_neg_or);
          pp_saved_depth[pp_depth++] = depth;
        }
      } else if (strcmp(kw, "else") == 0 || strcmp(kw, "elif") == 0 ||
                 strcmp(kw, "elifdef") == 0 || strcmp(kw, "elifndef") == 0) {
        if (pp_depth > 0) {
          depth = pp_saved_depth[pp_depth - 1];
          pp_is_cxx[pp_depth - 1] = 0;
        }
      } else if (strcmp(kw, "endif") == 0) {
        if (pp_depth > 0) {
          pp_depth--;
          if (pp_is_cxx[pp_depth])
            depth = pp_saved_depth[pp_depth];
        }
      }
      while (buf[i] != '\n') {
        if (buf[i] == '\\' && buf[i + 1] == '\n')
          i++;
        i++;
      }
      continue;
    }
    if (c == '(' || c == '[' || c == '{') {
      if (depth < sizeof(stack)) {
        stack[depth++] = (c == '(') ? ')' : ((c == '[') ? ']' : '}');
      }
    } else if (c == ')' || c == ']' || c == '}') {
      if (depth > 0 && stack[depth - 1] == c)
        depth--;
    }
    i++;
  }

  *out_unclosed_depth = (int)depth;
  if (depth > 0 || pp_depth > 0) {
    buf[w++] = '\n';
    while (pp_depth > 0) {
      size_t target_d = pp_saved_depth[--pp_depth];
      while (depth > target_d) {
        char cl = stack[--depth];
        if (cl == '}')
          buf[w++] = ';';
        buf[w++] = cl;
      }
      memcpy(buf + w, "\n#endif\n", 8);
      w += 8;
    }
    while (depth > 0) {
      char cl = stack[--depth];
      if (cl == '}')
        buf[w++] = ';';
      buf[w++] = cl;
    }
    buf[w] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `filepath` ends with a textual-fragment suffix
 * (`.inc`, `.def`, `.tab`, or `.src.h`).
 *
 * @param[in] filepath File path to inspect.
 * @param[out] out_is_frag_ext Set to 1 if matching fragment suffix, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cli_has_fragment_suffix(const char *filepath,
                                                        int *out_is_frag_ext) {
  size_t len = strlen(filepath);
  const char *ext = strrchr(filepath, '.');
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len >= 6 && strcmp(filepath + len - 6, ".src.h") == 0) {
    *out_is_frag_ext = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_frag_ext =
      (ext != NULL && (strcmp(ext, ".inc") == 0 || strcmp(ext, ".def") == 0 ||
                       strcmp(ext, ".tab") == 0));
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `#include "<rel>"` directives in `emitted_in` whose target
 * escaped outside `opts->root_dir` so they point via relative path from
 * `dest_path` to their staged destination under `<out_dir>/__cdd_escaped/...`.
 *
 * @param[in] filepath Original input file path.
 * @param[in] dest_path Resolved destination file path for `filepath`.
 * @param[in] emitted_in Emitted C source buffer (transferred or freed).
 * @param[in] opts Active CLI options.
 * @param[out] out_final Receives rewritten buffer (or `emitted_in` unchanged).
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_rewrite_escaped_includes_in_text(
    const char *filepath, const char *dest_path, char *emitted_in,
    const struct cli_cst_options_t *opts, char **out_final) {
  char *cur_dir = NULL;
  char *norm_root = NULL;
  char *buf = NULL;
  size_t cap;
  size_t w = 0;
  const char *p = emitted_in;
  cdd_c_error_t rc;

  *out_final = emitted_in;
  if (!opts->out_dir || !opts->root_dir)
    return CDD_C_SUCCESS;

  rc = fs_path_normalize(opts->root_dir, &norm_root);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = get_dirname(filepath, &cur_dir);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_root);
    return rc;
  }

  cap = 64u;
  buf = (char *)C_CDD_MALLOC(cap);
  if (!buf) {
    C_CDD_FREE(cur_dir);
    C_CDD_FREE(norm_root);
    return CDD_C_ERROR_MEMORY;
  }

  while (*p != '\0') {
    const char *line_s = p;
    const char *scan = p;
    const char *q_open = NULL;
    const char *q_close = NULL;

    while (*scan == ' ' || *scan == '\t')
      scan++;
    if (*scan == '#') {
      scan++;
      while (*scan == ' ' || *scan == '\t')
        scan++;
      if (strncmp(scan, "include", 7) == 0 &&
          (scan[7] == ' ' || scan[7] == '\t' || scan[7] == '"')) {
        scan += 7;
        while (*scan == ' ' || *scan == '\t')
          scan++;
        if (*scan == '"') {
          q_open = scan;
          scan++;
          while (*scan != '\0' && *scan != '\n' && *scan != '"')
            scan++;
          if (*scan == '"' && scan > q_open + 1)
            q_close = scan;
        }
      }
    }

    if (q_close) {
      size_t rl = (size_t)(q_close - (q_open + 1));
      char *rel = (char *)C_CDD_MALLOC(rl + 1u);
      char *raw_cand = NULL;
      char *cand = NULL;
      int is_inside = 0;
      const char *tail = NULL;
      if (!rel) {
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return CDD_C_ERROR_MEMORY;
      }
      memcpy(rel, q_open + 1, rl);
      rel[rl] = '\0';
      rc = fs_path_join(cur_dir, rel, &raw_cand);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(rel);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(rel);
      rc = fs_path_normalize(raw_cand, &cand);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(raw_cand);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(raw_cand);
      rc = cdd_cli_path_is_under_root(norm_root, cand, &is_inside, &tail);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cand);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      if (!is_inside) {
        FILE *pf = NULL;
#if defined(_MSC_VER)
        if (fopen_s(&pf, cand, "rb") != 0)
          pf = NULL;
#else
        pf = fopen(cand, "rb");
#endif
        if (pf != NULL) {
          char *staged_dest = NULL;
          char *new_rel = NULL;
          size_t pfx_bytes = (size_t)((q_open + 1) - line_s);
          size_t nlen;
          fclose(pf);
          rc = cli_resolve_escaped_stage_path(norm_root, opts->out_dir, cand,
                                              &staged_dest);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cand);
            C_CDD_FREE(buf);
            C_CDD_FREE(cur_dir);
            C_CDD_FREE(norm_root);
            return rc;
          }
          rc = cli_compute_relative_include(dest_path, staged_dest, &new_rel);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(staged_dest);
            C_CDD_FREE(cand);
            C_CDD_FREE(buf);
            C_CDD_FREE(cur_dir);
            C_CDD_FREE(norm_root);
            return rc;
          }
          C_CDD_FREE(staged_dest);
          nlen = strlen(new_rel);
          if (w + pfx_bytes + nlen + 64u > cap) {
            char *nb;
            cap = (w + pfx_bytes + nlen + 256u) * 2u;
            nb = (char *)C_CDD_REALLOC(buf, cap);
            if (!nb) {
              C_CDD_FREE(new_rel);
              C_CDD_FREE(cand);
              C_CDD_FREE(buf);
              C_CDD_FREE(cur_dir);
              C_CDD_FREE(norm_root);
              return CDD_C_ERROR_MEMORY;
            }
            buf = nb;
          }
          memcpy(buf + w, line_s, pfx_bytes);
          w += pfx_bytes;
          memcpy(buf + w, new_rel, nlen);
          w += nlen;
          C_CDD_FREE(new_rel);
          C_CDD_FREE(cand);
          p = q_close;
          continue;
        }
      }
      C_CDD_FREE(cand);
    }

    {
      const char *line_e = p;
      size_t chunk;
      while (*line_e != '\0' && *line_e != '\n')
        line_e++;
      if (*line_e == '\n')
        line_e++;
      chunk = (size_t)(line_e - line_s);
      if (w + chunk + 2u > cap) {
        char *nb;
        cap = (w + chunk + 256u) * 2u;
        nb = (char *)C_CDD_REALLOC(buf, cap);
        if (!nb) {
          C_CDD_FREE(buf);
          C_CDD_FREE(cur_dir);
          C_CDD_FREE(norm_root);
          return CDD_C_ERROR_MEMORY;
        }
        buf = nb;
      }
      memcpy(buf + w, line_s, chunk);
      w += chunk;
      p = line_e;
    }
  }

  buf[w] = '\0';
  C_CDD_FREE(cur_dir);
  C_CDD_FREE(norm_root);
  C_CDD_FREE(emitted_in);
  *out_final = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively discovers and transforms `#include "..."` local headers
 * residing under `opts->root_dir` into `opts->out_dir`.
 *
 * @param[in] filepath Current input file path.
 * @param[in] src_text Raw source text of `filepath`.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts CLI options owning `visited_hdrs`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t transform_reachable_local_headers(
    const char *filepath, const char *src_text, cdd_pass_fn_t transform_fn,
    struct cli_cst_options_t *opts) {
  const char *p = src_text;
  char *cur_dir = NULL;
  char *norm_root = NULL;
  size_t rlen;
  cdd_c_error_t rc;

  if (!opts->out_dir || !opts->root_dir)
    return CDD_C_SUCCESS;

  rlen = strlen(opts->root_dir);
  while (rlen > 0 && (opts->root_dir[rlen - 1] == '/' ||
                      opts->root_dir[rlen - 1] == '\\')) {
    rlen--;
  }
  if (rlen == 0)
    return CDD_C_SUCCESS;

  rc = fs_path_normalize(opts->root_dir, &norm_root);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rlen = strlen(norm_root);

  rc = get_dirname(filepath, &cur_dir);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_root);
    return rc;
  }

  while (*p != '\0') {
    const char *line_start = p;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p == '#') {
      const char *q = p + 1;
      while (*q == ' ' || *q == '\t')
        q++;
      if (strncmp(q, "include", 7) == 0 &&
          (q[7] == ' ' || q[7] == '\t' || q[7] == '"')) {
        const char *hq = q + 7;
        while (*hq == ' ' || *hq == '\t')
          hq++;
        if (*hq == '"') {
          char rel[256];
          size_t rl = 0;
          size_t ci;
          hq++;
          while (*hq != '\0' && *hq != '\n' && *hq != '"' &&
                 rl + 1 < sizeof(rel)) {
            rel[rl++] = *hq++;
          }
          rel[rl] = '\0';
          /* Canonicalize candidate paths across `cur_dir`, `-I` dirs in CLI
             order, and `root_dir`, enforcing containment under `norm_root`. */
          if (rl > 0) {
            for (ci = 0; ci < 2 + opts->inc_dirs_count; ci++) {
              const char *base_d = (ci == 0) ? cur_dir
                                   : (ci <= opts->inc_dirs_count)
                                       ? opts->inc_dirs_buf[ci - 1]
                                       : opts->root_dir;
              char *raw_cand = NULL;
              char *cand = NULL;
              FILE *pf = NULL;
              rc = fs_path_join(base_d, rel, &raw_cand);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(norm_root);
                C_CDD_FREE(cur_dir);
                return rc;
              }
              rc = fs_path_normalize(raw_cand, &cand);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_cand);
                C_CDD_FREE(norm_root);
                C_CDD_FREE(cur_dir);
                return rc;
              }
              C_CDD_FREE(raw_cand);
              {
                int is_inside = 0;
                const char *rel_tail = NULL;
                rc = cdd_cli_path_is_under_root(norm_root, cand, &is_inside,
                                                &rel_tail);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(cand);
                  C_CDD_FREE(norm_root);
                  C_CDD_FREE(cur_dir);
                  return rc;
                }
                if (is_inside || (ci == 0 && opts->rewrite_escaped_includes)) {
#if defined(_MSC_VER)
                  if (fopen_s(&pf, cand, "rb") != 0)
                    pf = NULL;
#else
                  pf = fopen(cand, "rb");
#endif
                  if (pf != NULL) {
                    size_t vi;
                    int seen = (strcmp(opts->current_primary_norm, cand) == 0);
                    fclose(pf);
                    for (vi = 0; !seen && vi < opts->visited_hdrs_count; vi++) {
                      if (strcmp(opts->visited_hdrs[vi], cand) == 0) {
                        seen = 1;
                      }
                    }
                    if (!seen) {
                      const char *ext = strrchr(cand, '.');
                      int is_frag_ext = 0;
                      int is_c_tmpl;
                      int unclosed_d = 0;
                      char *tmpl_ctx = NULL;
                      const char *saved_ctx = opts->active_preproc_ctx;
                      const char *saved_dir = opts->active_preproc_dir;
                      int saved_inc_d = opts->active_inc_delim_depth;
                      char **nb;
                      rc = cli_has_fragment_suffix(cand, &is_frag_ext);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(cand);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return rc;
                      }
                      is_c_tmpl = is_frag_ext ||
                                  (ext != NULL && (strcmp(ext, ".c") == 0 ||
                                                   strcmp(ext, ".h") == 0));
                      nb = (char **)C_CDD_REALLOC(
                          (void *)opts->visited_hdrs,
                          (opts->visited_hdrs_count + 1) * sizeof(char *));
                      if (!nb) {
                        C_CDD_FREE(cand);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return CDD_C_ERROR_MEMORY;
                      }
                      nb[opts->visited_hdrs_count] = cand;
                      opts->visited_hdrs = nb;
                      opts->visited_hdrs_count++;
                      if (is_c_tmpl) {
                        size_t pfx_len = (size_t)(line_start - src_text);
                        size_t anc_len = saved_ctx ? strlen(saved_ctx) : 0;
                        size_t tot_len =
                            (anc_len > 0 ? anc_len + 1 : 0) + pfx_len;
                        if (tot_len > 0) {
                          tmpl_ctx = (char *)C_CDD_MALLOC(tot_len + 320);
                          if (!tmpl_ctx) {
                            C_CDD_FREE(norm_root);
                            C_CDD_FREE(cur_dir);
                            return CDD_C_ERROR_MEMORY;
                          }
                          if (anc_len > 0) {
                            memcpy(tmpl_ctx, saved_ctx, anc_len);
                            tmpl_ctx[anc_len] = '\n';
                            memcpy(tmpl_ctx + anc_len + 1, src_text, pfx_len);
                          } else {
                            memcpy(tmpl_ctx, src_text, pfx_len);
                          }
                          tmpl_ctx[tot_len] = '\0';
                          rc = cli_balance_preproc_ctx(tmpl_ctx, tot_len,
                                                       &unclosed_d);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(tmpl_ctx);
                            C_CDD_FREE(norm_root);
                            C_CDD_FREE(cur_dir);
                            return rc;
                          }
                          opts->active_preproc_ctx = tmpl_ctx;
                          opts->active_preproc_dir = cur_dir;
                          opts->active_inc_delim_depth =
                              saved_inc_d + unclosed_d;
                        }
                      }
                      rc = cdd_cli_process_file_ex(cand, transform_fn, opts);
                      if (rc != CDD_C_SUCCESS) {
                        opts->active_preproc_ctx = saved_ctx;
                        opts->active_preproc_dir = saved_dir;
                        opts->active_inc_delim_depth = saved_inc_d;
                        C_CDD_FREE(tmpl_ctx);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return rc;
                      }
                      opts->active_preproc_ctx = saved_ctx;
                      opts->active_preproc_dir = saved_dir;
                      opts->active_inc_delim_depth = saved_inc_d;
                      C_CDD_FREE(tmpl_ctx);
                      break;
                    }
                    C_CDD_FREE(cand);
                    break;
                  }
                }
              }
              C_CDD_FREE(cand);
            }
          }
        }
      }
    }
    while (*p != '\0' && *p != '\n')
      p++;
    if (*p == '\n')
      p++;
  }

  C_CDD_FREE(norm_root);
  C_CDD_FREE(cur_dir);
  return CDD_C_SUCCESS;
}

/**
 * @brief Converts C99/C++ line comments inside `src` into ISO C89
 * block comments while preserving string literals, character literals, and
 * existing block comments verbatim.
 *
 * @param[in] src Null-terminated input source text.
 * @param[out] out_c89 Newly allocated C89-comment-clean string.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_sanitize_c89_comments(const char *src,
                                                          char **out_c89) {
  size_t len = strlen(src);
  size_t cap = len * 2u + 32u;
  char *buf = (char *)C_CDD_MALLOC(cap);
  size_t i = 0;
  size_t w = 0;

  if (!buf)
    return CDD_C_ERROR_MEMORY;

  while (i < len) {
    char c = src[i];
    if (c == '"' || c == '\'') {
      char q = c;
      buf[w++] = src[i++];
      while (i < len && src[i] != q) {
        if (src[i] == '\\' && i + 1 < len)
          buf[w++] = src[i++];
        buf[w++] = src[i++];
      }
      if (i < len)
        buf[w++] = src[i++];
      continue;
    }
    if (c == '/' && src[i + 1] == '*') {
      buf[w++] = src[i++];
      buf[w++] = src[i++];
      while (i < len && !(src[i] == '*' && src[i + 1] == '/'))
        buf[w++] = src[i++];
      if (i < len) {
        buf[w++] = src[i++];
        buf[w++] = src[i++];
      }
      continue;
    }
    if (c == '/' && src[i + 1] == '/') {
      i += 2;
      buf[w++] = '/';
      buf[w++] = '*';
      while (i < len && src[i] != '\n' && src[i] != '\r') {
        if (src[i] == '*' && src[i + 1] == '/') {
          buf[w++] = '*';
          buf[w++] = ' ';
          buf[w++] = '/';
          i += 2;
        } else {
          buf[w++] = src[i++];
        }
      }
      buf[w++] = ' ';
      buf[w++] = '*';
      buf[w++] = '/';
      continue;
    }
    buf[w++] = src[i++];
  }
  buf[w] = '\0';
  *out_c89 = buf;
  return CDD_C_SUCCESS;
}

/* Detects C++-only `.h` adapter headers and non-standalone textual-fragment
 * files during `--out-dir` staging. */
cdd_c_error_t cdd_cli_detect_special_source(const char *filepath,
                                            char *src_text, int is_cxx_ext,
                                            int in_out_dir,
                                            int *out_is_fragment,
                                            int *out_is_cxx_hdr) {
  cdd_token_list_t *tlist = NULL;
  const char *ext;
  int is_dot_h;
  int cxx_stack[32];
  int pp_depth = 0;
  int in_cxx_guard = 0;
  int bd = 0;
  int pd = 0;
  int at_stmt_start = 1;
  size_t tok_count = 0;
  size_t semi_count = 0;
  size_t func_body_count = 0;
  int starts_with_frag = 0;
  int top_comma_before_semi = 0;
  int saw_neg_delim = 0;
  int saw_pp_cond = 0;
  int is_cxx_hdr = 0;
  enum cdd_token_kind_t prev_kind = CDD_TOKEN_OTHER;
  size_t i;
  cdd_c_error_t rc;

  *out_is_fragment = 0;
  *out_is_cxx_hdr = 0;
  if (!in_out_dir || is_cxx_ext)
    return CDD_C_SUCCESS;

  ext = strrchr(filepath, '.');
  is_dot_h = (ext != NULL && strcmp(ext, ".h") == 0);

  rc = cdd_lexer_tokenize(az_span_create_from_str(src_text), &tlist);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tlist->size; i++) {
    const cdd_token_t *t = &tlist->tokens[i];
    enum cdd_token_kind_t tk = t->kind;

    if (tk == CDD_TOKEN_EOF)
      break;

    if (t->start[0] == '#') {
      int has_cpl = 0;
      int has_bang = 0;
      size_t k;
      for (k = 0; k + 11 <= t->length; k++) {
        if (t->start[k] == '!')
          has_bang = 1;
        if (memcmp(t->start + k, "__cplusplus", 11) == 0) {
          has_cpl = 1;
          break;
        }
      }
      if (tk == CDD_TOKEN_PREPROC_IFDEF || tk == CDD_TOKEN_PREPROC_IFNDEF) {
        int st = 0;
        saw_pp_cond = 1;
        if (has_cpl) {
          st = (tk == CDD_TOKEN_PREPROC_IFNDEF || has_bang) ? -1 : 1;
        }
        cxx_stack[pp_depth & 31] = st;
        pp_depth++;
      } else if ((tk == CDD_TOKEN_PREPROC_ELSE ||
                  tk == CDD_TOKEN_PREPROC_ELIF) &&
                 pp_depth > 0) {
        int prev_st = cxx_stack[(pp_depth - 1) & 31];
        cxx_stack[(pp_depth - 1) & 31] =
            has_cpl ? (has_bang ? -1 : 1) : -prev_st;
      } else if (tk == CDD_TOKEN_PREPROC_ENDIF && pp_depth > 0) {
        pp_depth--;
      }
      {
        int d;
        in_cxx_guard = 0;
        for (d = 0; d < pp_depth; d++) {
          if (cxx_stack[d & 31] == 1)
            in_cxx_guard = 1;
        }
      }
      if (tk == CDD_TOKEN_PREPROC_INCLUDE && !in_cxx_guard && is_dot_h) {
        static const char *const k_cxx_std[] = {"iostream", "vector", "string",
                                                "memory"};
        for (k = 0; k < t->length; k++) {
          if (t->start[k] == '<') {
            const uint8_t *hb = t->start + k + 1;
            size_t hl = 0;
            size_t hi;
            while (k + 1 + hl < t->length && hb[hl] != '>')
              hl++;
            if (hl >= 2 && hb[0] == 'Q' && hb[1] >= 'A' && hb[1] <= 'Z') {
              is_cxx_hdr = 1;
            }
            for (hi = 0; hi < sizeof(k_cxx_std) / sizeof(k_cxx_std[0]); hi++) {
              size_t sl = strlen(k_cxx_std[hi]);
              if (hl == sl && memcmp(hb, k_cxx_std[hi], sl) == 0)
                is_cxx_hdr = 1;
            }
            break;
          }
        }
      }
      continue;
    }

    tok_count++;
    if (tok_count == 1 && (tk == CDD_TOKEN_LBRACE || tk == CDD_TOKEN_COMMA ||
                           tk == CDD_TOKEN_STRING || tk == CDD_TOKEN_CHAR ||
                           tk == CDD_TOKEN_NUMBER)) {
      starts_with_frag = 1;
    }

    if (!in_cxx_guard && is_dot_h) {
      if (bd == 0 && pd == 0 && at_stmt_start &&
          (tk == CDD_TOKEN_KEYWORD_CLASS || tk == CDD_TOKEN_KEYWORD_NAMESPACE ||
           tk == CDD_TOKEN_KEYWORD_TEMPLATE)) {
        is_cxx_hdr = 1;
      } else if (bd > 0 && pd == 0 && tk == CDD_TOKEN_IDENTIFIER &&
                 ((t->length == 7 && memcmp(t->start, "signals", 7) == 0) ||
                  (t->length == 5 && memcmp(t->start, "slots", 5) == 0)) &&
                 tlist->tokens[i + 1].kind == CDD_TOKEN_COLON) {
        is_cxx_hdr = 1;
      }
    }

    if (tk == CDD_TOKEN_SEMICOLON) {
      semi_count++;
      at_stmt_start = 1;
    } else if (tk == CDD_TOKEN_COMMA && bd == 0 && pd == 0 && semi_count == 0) {
      top_comma_before_semi = 1;
    } else if (tk == CDD_TOKEN_LBRACE) {
      if (bd == 0 && pd == 0 && prev_kind == CDD_TOKEN_RPAREN)
        func_body_count++;
      bd++;
      at_stmt_start = 1;
    } else if (tk == CDD_TOKEN_RBRACE) {
      if (bd > 0)
        bd--;
      else if (!saw_pp_cond)
        saw_neg_delim = 1;
      at_stmt_start = 1;
    } else {
      if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET)
        pd++;
      else if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
        if (pd > 0)
          pd--;
        else if (!saw_pp_cond)
          saw_neg_delim = 1;
      }
      at_stmt_start = 0;
    }
    prev_kind = tk;
  }

  if (is_cxx_hdr) {
    *out_is_cxx_hdr = 1;
  } else if (tok_count > 0 &&
             (starts_with_frag || top_comma_before_semi || saw_neg_delim ||
              (!saw_pp_cond && (bd != 0 || pd != 0)) ||
              (semi_count == 0 && func_body_count == 0))) {
    *out_is_fragment = 1;
  }
  return cdd_lexer_free_token_list(tlist);
}

/* Checks whether `filepath` has a C++ source or header extension. */
cdd_c_error_t cdd_cli_is_cxx_filepath(const char *filepath, int *out_is_cxx) {
  const char *ext;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  ext = strrchr(filepath, '.');
  if (!ext) {
    *out_is_cxx = 0;
    return CDD_C_SUCCESS;
  }
  *out_is_cxx = (strcmp(ext, ".cc") == 0 || strcmp(ext, ".cpp") == 0 ||
                 strcmp(ext, ".cxx") == 0 || strcmp(ext, ".hh") == 0 ||
                 strcmp(ext, ".hpp") == 0 || strcmp(ext, ".hxx") == 0);
  return CDD_C_SUCCESS;
}

/* Parses, transforms (via single pass or multi-pass pipeline), and emits or
 * audits a single C input (file or stdin). */
cdd_c_error_t cdd_cli_process_file_ex(const char *filepath,
                                      cdd_pass_fn_t transform_fn,
                                      struct cli_cst_options_t *opts) {
  char *str = NULL;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int read_stdin = (opts->from_stdin || strcmp(filepath, "-") == 0);

  if (read_stdin) {
    size_t stdin_sz = 0;
    rc = read_from_fh(stdin, &str, &stdin_sz);
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Error reading from stdin\n");
      return rc;
    }
  } else {
    FILE *f;
    long fsize;
#if defined(_MSC_VER)
    if (fopen_s(&f, filepath, "rb") != 0)
      f = NULL;
#else
    f = fopen(filepath, "rb");
#endif
    if (!f) {
      fprintf(stderr, "Error opening %s\n", filepath);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    str = (char *)C_CDD_MALLOC((size_t)fsize + 1);
    if (!str) {
      fclose(f);
      C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
      return CDD_C_ERROR_MEMORY;
    }
    {
      size_t bytes = fread(str, 1, (size_t)fsize, f);
      str[bytes] = '\0';
    }
    fclose(f);
  }

  {
    int is_cxx = 0;
    int is_fragment = 0;
    int is_cxx_hdr = 0;
    int want_c89_comments = opts->config.target_c89;

    if (!read_stdin) {
      rc = cdd_cli_is_cxx_filepath(filepath, &is_cxx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
      rc = cdd_cli_detect_special_source(filepath, str, is_cxx,
                                         opts->out_dir != NULL, &is_fragment,
                                         &is_cxx_hdr);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
    }

    if (is_cxx_hdr || is_fragment) {
      rc = (!is_cxx_hdr && want_c89_comments)
               ? cli_sanitize_c89_comments(str, &out)
               : c_cdd_strdup(str, &out);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
    } else {
      char *file_dir = NULL;
      char *file_stem = NULL;
      int cur_is_hdr = 0;

      rc = cdd_cst_parse(az_span_create_from_str(str), &tree);
      if (rc != CDD_C_SUCCESS) {
        fprintf(stderr, "Error parsing %s\n", filepath);
        C_CDD_FREE(str);
        return rc;
      }
      if (!read_stdin) {
        rc = get_dirname(filepath, &file_dir);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(str);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
        }
        rc = cdd_cli_extract_tu_stem_and_hdr(filepath, &file_stem, &cur_is_hdr);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(file_dir);
          C_CDD_FREE(str);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
        }
      }
      tree->source_dir = file_dir;
      tree->parent_preproc_ctx = opts->active_preproc_ctx;
      tree->parent_preproc_dir = opts->active_preproc_dir;

      rc = cdd_cli_invoke_file_transform(tree, is_cxx, file_stem, cur_is_hdr,
                                         transform_fn, opts);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(file_stem);
        fprintf(stderr, "Error transforming %s\n", filepath);
        C_CDD_FREE(file_dir);
        C_CDD_FREE(str);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      C_CDD_FREE(file_stem);

      rc = cdd_cst_emit(tree, &out);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(file_dir);
        fprintf(stderr, "Error emitting %s\n", filepath);
        C_CDD_FREE(str);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      C_CDD_FREE(file_dir);
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_tree_free(tree));
    }
  }

  if (opts->to_stdout || (read_stdin && !opts->out_file && !opts->out_dir)) {
    size_t out_len = strlen(out);
    size_t written = fwrite(out, 1, out_len, stdout);
#ifdef CDD_BUILD_TESTS
    if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
      written = out_len + 1;
#endif
    if (written != out_len) {
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(CDD_C_ERROR_IO, rc_free);
    }
    rc = CDD_C_SUCCESS;
  } else if (opts->out_file || opts->out_dir) {
    char *dest_path = NULL;
    rc = resolve_output_filepath(filepath, opts, &dest_path);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(rc, rc_free);
    }
    if (!read_stdin && opts->rewrite_escaped_includes) {
      char *rewritten = NULL;
      rc = cli_rewrite_escaped_includes_in_text(filepath, dest_path, out, opts,
                                                &rewritten);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(dest_path);
        C_CDD_FREE(str);
        C_CDD_FREE(out);
        return cdd_c_keep_err(rc, rc_free);
      }
      out = rewritten;
    }
    rc = write_out_of_tree_file(dest_path, out, opts->is_dry_run);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dest_path);
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(rc, rc_free);
    }
    C_CDD_FREE(dest_path);
    if (!read_stdin && opts->transform_local_includes) {
      rc = transform_reachable_local_headers(filepath, str, transform_fn, opts);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        C_CDD_FREE(out);
        return cdd_c_keep_err(rc, rc_free);
      }
    }
    rc = CDD_C_SUCCESS;
  } else if (opts->is_audit) {
    if (strcmp(str, out) != 0) {
      fprintf(stdout, "%s needs formatting/fixes.\n", filepath);
      rc = CDD_C_ERROR_UNKNOWN;
    } else {
      rc = CDD_C_SUCCESS;
    }
  } else {
    if (strcmp(str, out) != 0) {
      if (opts->is_dry_run) {
        fprintf(stdout, "Would fix %s (dry run).\n", filepath);
        rc = CDD_C_SUCCESS;
      } else {
        FILE *out_f;
#if defined(_MSC_VER)
        if (fopen_s(&out_f, filepath, "wb") != 0)
          out_f = NULL;
#else
        out_f = fopen(filepath, "wb");
#endif
        if (!out_f) {
          fprintf(stderr, "Error opening %s for writing\n", filepath);
          C_CDD_FREE(str);
          C_CDD_FREE(out);
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
        }
        {
          size_t out_len = strlen(out);
          size_t written = fwrite(out, 1, out_len, out_f);
#ifdef CDD_BUILD_TESTS
          if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
            written = out_len + 1;
#endif
          fclose(out_f);
          if (written != out_len) {
            C_CDD_FREE(str);
            C_CDD_FREE(out);
            return cdd_c_keep_err(CDD_C_ERROR_IO, rc_free);
          }
        }
        fprintf(stdout, "Fixed %s\n", filepath);
        rc = CDD_C_SUCCESS;
      }
    } else {
      rc = CDD_C_SUCCESS;
    }
  }

  C_CDD_FREE(str);
  C_CDD_FREE(out);
  return cdd_c_keep_err(rc, rc_free);
}

/**
 * @brief Appends a Ninja/Makefile-escaped path (escaping spaces with `\ `) to
 * `buf` at `*io_w`.
 *
 * @param[out] buf Destination character buffer.
 * @param[in,out] io_w Current write offset in `buf`.
 * @param[in] path Path string to escape and append.
 * @return CDD_C_SUCCESS on success.
 */
static NO_DISCARD cdd_c_error_t depfile_append_escaped(char *buf, size_t *io_w,
                                                       const char *path) {
  size_t k;
  size_t w = *io_w;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; path[k] != '\0'; k++) {
    if (path[k] == ' ')
      buf[w++] = '\\';
    buf[w++] = (path[k] == '\\') ? '/' : path[k];
  }
  *io_w = w;
  return CDD_C_SUCCESS;
}

/* Emits a Ninja / Makefile `.d` dependency file listing the primary
 * transformed output target, input source file(s), and every transitive local
 * header discovered via `--transform-local-includes`. */
cdd_c_error_t cdd_cli_emit_depfile(const char *first_input,
                                   const struct cli_cst_options_t *opts) {
  char *target_path = NULL;
  const char *eff_target = first_input;
  char *dep_buf = NULL;
  size_t cap = 64u;
  size_t w = 0;
  size_t vi;
  cdd_c_error_t rc;

  if (opts->is_dry_run)
    return CDD_C_SUCCESS;

  if (opts->out_file || opts->out_dir) {
    rc = resolve_output_filepath(first_input, opts, &target_path);
    if (rc != CDD_C_SUCCESS)
      return rc;
    eff_target = target_path;
  }

  cap += strlen(eff_target) * 2u + strlen(first_input) * 2u;
  for (vi = 0; vi < opts->visited_hdrs_count; vi++) {
    cap += strlen(opts->visited_hdrs[vi]) * 2u + 4u;
  }

  dep_buf = (char *)C_CDD_MALLOC(cap);
  if (!dep_buf) {
    C_CDD_FREE(target_path);
    return CDD_C_ERROR_MEMORY;
  }

  rc = depfile_append_escaped(dep_buf, &w, eff_target);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(target_path);
    C_CDD_FREE(dep_buf);
    return rc;
  }
  C_CDD_FREE(target_path);
  dep_buf[w++] = ':';
  dep_buf[w++] = ' ';
  rc = depfile_append_escaped(dep_buf, &w, first_input);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(dep_buf);
    return rc;
  }
  for (vi = 0; vi < opts->visited_hdrs_count; vi++) {
    dep_buf[w++] = ' ';
    rc = depfile_append_escaped(dep_buf, &w, opts->visited_hdrs[vi]);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dep_buf);
      return rc;
    }
  }
  dep_buf[w++] = '\n';
  dep_buf[w] = '\0';

  rc = write_out_of_tree_file(opts->depfile, dep_buf, 0);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(dep_buf);
    return rc;
  }
  C_CDD_FREE(dep_buf);
  return CDD_C_SUCCESS;
}
