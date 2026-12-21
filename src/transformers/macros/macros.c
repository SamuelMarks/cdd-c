/**
 * @file macros.c
 * @brief Implementation of the selective macro AST expansion and preprocessor
 * portability pass (`CDD_PASS_MACROS`).
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "transformers/macros/macros_internal.h"
/* clang-format on */

/**
 * @brief Frees heap-allocated visited canonical-path slots and `tbl` itself.
 *
 * @param[in,out] tbl Macro table to release.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
macro_free_table(struct cdd_ext_macro_table_t *tbl) {
  size_t i;
  for (i = 0; i < tbl->visited_cap; i++) {
    C_CDD_FREE(tbl->visited_slots[i]);
  }
  C_CDD_FREE(tbl->visited_slots);
  C_CDD_FREE(tbl);
  return CDD_C_SUCCESS;
}

/**
 * @brief Queries or inserts `canon_path` in `tbl->visited_slots` using FNV-1a
 * open addressing.
 *
 * @param[in,out] tbl Macro table owning `visited_slots`.
 * @param[in] canon_path Normalized filesystem path.
 * @param[in] do_insert Non-zero to insert `canon_path` if absent.
 * @param[out] out_seen Receives 1 if `canon_path` was already visited.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t macro_visited_lookup_or_add(
    struct cdd_ext_macro_table_t *tbl, const char *canon_path, int do_insert,
    int *out_seen) {
  unsigned long h = 2166136261UL;
  const unsigned char *p = (const unsigned char *)canon_path;
  size_t mask;
  size_t idx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_seen = 0;
  while (*p != '\0') {
    h ^= (unsigned long)(*p++);
    h *= 16777619UL;
  }
  if (tbl->visited_cap > 0) {
    mask = tbl->visited_cap - 1;
    idx = (size_t)h & mask;
    while (tbl->visited_slots[idx] != NULL) {
      if (strcmp(tbl->visited_slots[idx], canon_path) == 0) {
        *out_seen = 1;
        return CDD_C_SUCCESS;
      }
      idx = (idx + 1) & mask;
    }
  }
  if (!do_insert)
    return CDD_C_SUCCESS;

  if ((tbl->num_visited + 1) * 2 > tbl->visited_cap) {
    size_t ncap = (tbl->visited_cap == 0) ? 32u : (tbl->visited_cap * 2u);
    char **nslots = (char **)C_CDD_CALLOC(ncap, sizeof(char *));
    size_t oi;
    if (!nslots)
      return CDD_C_ERROR_MEMORY;
    for (oi = 0; oi < tbl->visited_cap; oi++) {
      if (tbl->visited_slots[oi] != NULL) {
        unsigned long oh = 2166136261UL;
        const unsigned char *op = (const unsigned char *)tbl->visited_slots[oi];
        size_t nidx;
        while (*op != '\0') {
          oh ^= (unsigned long)(*op++);
          oh *= 16777619UL;
        }
        nidx = (size_t)oh & (ncap - 1);
        while (nslots[nidx] != NULL)
          nidx = (nidx + 1) & (ncap - 1);
        nslots[nidx] = tbl->visited_slots[oi];
      }
    }
    C_CDD_FREE(tbl->visited_slots);
    tbl->visited_slots = nslots;
    tbl->visited_cap = ncap;
  }

  {
    size_t slen = strlen(canon_path);
    char *copy_s = (char *)C_CDD_MALLOC(slen + 1);
    if (!copy_s)
      return CDD_C_ERROR_MEMORY;
    memcpy(copy_s, canon_path, slen + 1);
    mask = tbl->visited_cap - 1;
    idx = (size_t)h & mask;
    while (tbl->visited_slots[idx] != NULL)
      idx = (idx + 1) & mask;
    tbl->visited_slots[idx] = copy_s;
    tbl->num_visited++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands all function calls matching `macro_name` into `snippet`
 * (legacy single-pass demo compatibility helper).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] macro_name Target macro call identifier name.
 * @param[in] repl_kind Replacement CST node kind.
 * @param[in] snippet C source snippet to substitute.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t
expand_macro_calls_named(cdd_cst_tree_t *tree, const char *macro_name,
                         enum cdd_cst_node_kind_t repl_kind,
                         const char *snippet) {
  cdd_cst_query_result_t calls;
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  rc = cdd_cst_find_function_calls_named(tree->root, macro_name, &calls);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < calls.size; i++) {
    cdd_cst_node_t *call_node = calls.nodes[i];
    cdd_cst_builder_t bld;
    cdd_cst_node_t *replacement = NULL;

    rc = cdd_cst_alloc_node(repl_kind, &replacement);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(rc, rc_free);
    }

    rc = cdd_cst_builder_init(&bld, tree, replacement);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f = cdd_cst_node_free(replacement);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
    }

    rc = cdd_cst_bld_snippet(&bld, snippet);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(replacement);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }

    rc = cdd_cst_replace_node_preserve_trivia(&bld, call_node, replacement);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(replacement);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }

    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(call_node));
    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
  }

  C_CDD_FREE(calls.nodes);
  return rc_free;
}

/**
 * @brief Skips a C block or line comment at `*io_p` if present.
 *
 * @param[in,out] io_p Source cursor.
 * @param[out] out_skipped Receives 1 if a comment was skipped, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_skip_comment(const char **io_p, int *out_skipped) {
  const char *p = *io_p;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_skipped = 0;
  if (p[0] == '/' && p[1] == '*') {
    p += 2;
    while (*p != '\0' && !(p[0] == '*' && p[1] == '/'))
      p++;
    if (*p != '\0')
      p += 2;
    *io_p = p;
    *out_skipped = 1;
  } else if (p[0] == '/' && p[1] == '/') {
    while (*p != '\0' && *p != '\n')
      p++;
    *io_p = p;
    *out_skipped = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively scans `#include` headers via `cur_dir` (for `"..."`) and
 * `config->include_dirs` while tracking `#if` branch activity to index active
 * extension-bearing `#define` macros.
 *
 * @param[in] src_text Source buffer of current file/header.
 * @param[in] cur_dir Optional directory of the current file for `"..."` lookup.
 * @param[in] config Transformation configuration providing `include_dirs`.
 * @param[in] depth Current header include recursion depth.
 * @param[in] inc_tok_idx TU token index of the `#include` directive (`0` for
 * pre-scanned headers).
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_scan_included_headers(const char *src_text, const char *cur_dir,
                            const cdd_transform_config_t *config, int depth,
                            size_t inc_tok_idx,
                            struct cdd_ext_macro_table_t *tbl) {
  const char *p = src_text;
  struct cdd_pp_state_t pp;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (depth > 8) {
    return CDD_C_SUCCESS;
  }

  memset(&pp, 0, sizeof(pp));
  pp.active = 1;

  while (*p != '\0') {
    int skipped_c = 0;
    while (*p == ' ' || *p == '\t')
      p++;
    rc = macro_skip_comment(&p, &skipped_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped_c) {
      if (*p == '\n')
        p++;
      continue;
    }
    if (*p == '#') {
      const char *le = p;
      const char *q = p + 1;
      while (*le != '\0') {
        if (*le == '\\' && le[1] == '\n') {
          le += 2;
          continue;
        }
        if (*le == '\\' && le[1] == '\r' && le[2] == '\n') {
          le += 3;
          continue;
        }
        if (*le == '\n')
          break;
        le++;
      }
      while (*q == ' ' || *q == '\t')
        q++;
      if (depth > 0 && strncmp(q, "define", 6) == 0 &&
          (q[6] == ' ' || q[6] == '\t')) {
        int in_arch =
            (pp.depth > 0 && pp.stack[pp.depth - 1].is_arch_cond) ? 1 : 0;
        if (pp.active || in_arch) {
          rc = cdd_macro_parse_and_index_define(NULL, NULL, (const uint8_t *)p,
                                                (size_t)(le - p), pp.active,
                                                in_arch, inc_tok_idx, tbl);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (strncmp(q, "include", 7) == 0 &&
                 (q[7] == ' ' || q[7] == '\t' || q[7] == '"' || q[7] == '<')) {
        if (pp.active) {
          const char *hq = q + 7;
          while (*hq == ' ' || *hq == '\t')
            hq++;
          if (*hq == '"' || *hq == '<') {
            int is_quoted = (*hq == '"');
            char end_c = is_quoted ? '"' : '>';
            char rel[192];
            size_t rl = 0;
            size_t use_cur = (is_quoted && cur_dir != NULL) ? 1u : 0u;
            size_t n_inc = config->include_dirs ? config->num_include_dirs : 0u;
            size_t total_d = use_cur + n_inc;
            size_t di;
            hq++;
            while (hq < le && *hq != end_c && rl + 1 < sizeof(rel)) {
              rel[rl++] = *hq++;
            }
            rel[rl] = '\0';
            for (di = 0; rl > 0 && di < total_d; di++) {
              const char *dir_p = (use_cur && di == 0)
                                      ? cur_dir
                                      : config->include_dirs[di - use_cur];
              char *raw_full = NULL;
              char *full = NULL;
              char *hbuf = NULL;
              size_t hsz = 0;
              int seen = 0;
              rc = fs_path_join(dir_p, rel, &raw_full);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = fs_path_normalize(raw_full, &full);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_full);
                return rc;
              }
              C_CDD_FREE(raw_full);
              rc = macro_visited_lookup_or_add(tbl, full, 0, &seen);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(full);
                return rc;
              }
              if (!seen) {
                FILE *hf = NULL;
#if defined(_MSC_VER)
                if (fopen_s(&hf, full, "rb") != 0)
                  hf = NULL;
#else
                hf = fopen(full, "rb");
#endif
                if (hf != NULL) {
                  char *sub_dir = NULL;
                  fclose(hf);
                  rc = read_to_file(full, "rb", &hbuf, &hsz);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = get_dirname(full, &sub_dir);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = macro_visited_lookup_or_add(tbl, full, 1, &seen);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(sub_dir);
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = macro_scan_included_headers(hbuf, sub_dir, config,
                                                   depth + 1, inc_tok_idx, tbl);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(sub_dir);
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  C_CDD_FREE(sub_dir);
                  C_CDD_FREE(hbuf);
                  C_CDD_FREE(full);
                  break;
                }
              }
              C_CDD_FREE(full);
              if (seen)
                break;
            }
          }
        }
      } else if (depth > 0) {
        char dline[1536];
        rc = cdd_macro_splice_directive((const uint8_t *)p, (size_t)(le - p),
                                        dline, sizeof(dline));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_macro_pp_update_directive(dline, tbl, config, &pp, 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      p = (*le == '\n') ? (le + 1) : le;
      continue;
    }
    while (*p != '\0' && *p != '\n') {
      if (*p == '/') {
        rc = macro_skip_comment(&p, &skipped_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (skipped_c)
          continue;
      }
      p++;
    }
    if (*p == '\n')
      p++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `src[0..len)` into `dst[*io_w..)` if it fits within `cap - 1`.
 *
 * @param[out] dst Destination buffer.
 * @param[in] cap Total capacity of `dst`.
 * @param[in,out] io_w Current write offset into `dst`.
 * @param[in] src Bytes to append.
 * @param[in] len Number of bytes to append.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_append_bounded(char *dst, size_t cap, size_t *io_w,
                                          const char *src, size_t len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (*io_w + len < cap) {
    memcpy(dst + *io_w, src, len);
    *io_w += len;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Handles `##` token pasting (including GNU `, ##__VA_ARGS__` empty
 * variadic comma elision) at `b[*io_i]` during macro body substitution.
 *
 * @param[in] def Indexed macro definition.
 * @param[in] args Array of argument strings.
 * @param[in] num_args Number of provided arguments.
 * @param[in] b Macro body string (`def->body`).
 * @param[in,out] io_i Read cursor into `b` (positioned at `##`).
 * @param[in,out] out_buf Destination buffer for expanded C source.
 * @param[in] cap Capacity of `out_buf`.
 * @param[in,out] io_w Write cursor into `out_buf`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t macro_substitute_token_paste(
    const struct cdd_ext_macro_def_t *def,
    char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP], size_t num_args,
    const char *b, size_t *io_i, char *out_buf, size_t cap, size_t *io_w) {
  const char *hkp = b + *io_i + 2;
  size_t hk;
  int is_va = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = cdd_macro_skip_ws(&hkp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  hk = (size_t)(hkp - b);
  rc = cdd_macro_is_va_args_tail(b + hk, &is_va);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (def->is_variadic && is_va) {
    const char *va = (num_args > def->num_params) ? args[def->num_params] : "";
    *io_i = hk + 11;
    if (va[0] == '\0') {
      while (*io_w > 0 &&
             (out_buf[*io_w - 1] == ' ' || out_buf[*io_w - 1] == '\t'))
        (*io_w)--;
      if (*io_w > 0 && out_buf[*io_w - 1] == ',')
        (*io_w)--;
      return CDD_C_SUCCESS;
    }
    return macro_append_bounded(out_buf, cap, io_w, va, strlen(va));
  }
  while (*io_w > 0 && (out_buf[*io_w - 1] == ' ' || out_buf[*io_w - 1] == '\t'))
    (*io_w)--;
  *io_i = hk;
  return CDD_C_SUCCESS;
}

/* Substitutes parameters (`#param`, `##`, `__VA_ARGS__`, etc.) into body. */
cdd_c_error_t cdd_macro_substitute_body(
    const struct cdd_ext_macro_def_t *def,
    char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP], size_t num_args,
    char *out_buf, size_t cap) {
  const char *b = def->body;
  size_t i = 0;
  size_t w = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  while (b[i] != '\0' && w + 2 < cap) {
    /* Preserve string and character literals inside macro body verbatim */
    if (b[i] == '"' || b[i] == '\'') {
      size_t qs = i;
      rc = cdd_macro_advance_quoted(b, &i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = macro_append_bounded(out_buf, cap, &w, b + qs, i - qs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    /* Token pasting `##` (including GNU `, ##__VA_ARGS__` comma elision) */
    if (b[i] == '#' && b[i + 1] == '#') {
      rc = macro_substitute_token_paste(def, args, num_args, b, &i, out_buf,
                                        cap, &w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    /* Stringification `#param` */
    if (b[i] == '#' && (isalpha((unsigned char)b[i + 1]) || b[i + 1] == '_')) {
      size_t ps = i + 1;
      size_t pe = ps;
      size_t pi;
      int matched = 0;
      while (isalnum((unsigned char)b[pe]) || b[pe] == '_')
        pe++;
      for (pi = 0; pi < def->num_params; pi++) {
        if (strlen(def->params[pi]) == (pe - ps) &&
            memcmp(def->params[pi], b + ps, pe - ps) == 0) {
          const char *av = (pi < num_args) ? args[pi] : "";
          size_t ai;
          out_buf[w++] = '"';
          for (ai = 0; av[ai] != '\0' && w + 3 < cap; ai++) {
            if (av[ai] == '"' || av[ai] == '\\')
              out_buf[w++] = '\\';
            out_buf[w++] = av[ai];
          }
          out_buf[w++] = '"';
          matched = 1;
          i = pe;
          break;
        }
      }
      if (matched)
        continue;
    }
    /* Identifier / parameter / `__VA_ARGS__` */
    if (isalpha((unsigned char)b[i]) || b[i] == '_') {
      size_t is = i;
      size_t pi;
      int matched = 0;
      while (isalnum((unsigned char)b[i]) || b[i] == '_')
        i++;
      if (def->is_variadic && (i - is) == 11 &&
          memcmp(b + is, "__VA_ARGS__", 11) == 0) {
        const char *va =
            (num_args > def->num_params) ? args[def->num_params] : "";
        rc = macro_append_bounded(out_buf, cap, &w, va, strlen(va));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      for (pi = 0; pi < def->num_params; pi++) {
        if (strlen(def->params[pi]) == (i - is) &&
            memcmp(def->params[pi], b + is, i - is) == 0) {
          const char *av = (pi < num_args) ? args[pi] : "";
          rc = macro_append_bounded(out_buf, cap, &w, av, strlen(av));
          if (rc != CDD_C_SUCCESS)
            return rc;
          matched = 1;
          break;
        }
      }
      if (!matched) {
        rc = macro_append_bounded(out_buf, cap, &w, b + is, i - is);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }
    out_buf[w++] = b[i++];
  }
  out_buf[w] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Trims horizontal whitespace around `src[seg_s..seg_e)` and appends to
 * `sub_args[*io_nargs]`.
 *
 * @param[in] src Source string.
 * @param[in] seg_s Segment start offset.
 * @param[in] seg_e Segment end offset.
 * @param[in] allow_empty Non-zero to append even if trimmed slice is empty.
 * @param[in,out] sub_args Argument storage matrix.
 * @param[in,out] io_nargs Argument counter.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_push_trimmed_arg(
    const char *src, size_t seg_s, size_t seg_e, int allow_empty,
    char sub_args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP],
    size_t *io_nargs) {
  size_t as = seg_s;
  size_t ae = seg_e;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (as < ae && (src[as] == ' ' || src[as] == '\t'))
    as++;
  while (ae > as && (src[ae - 1] == ' ' || src[ae - 1] == '\t'))
    ae--;
  if ((ae > as || allow_empty) && *io_nargs < CDD_MAX_MACRO_PARAMS + 1) {
    CDD_SNPRINTF(sub_args[*io_nargs], sizeof(sub_args[0]), "%.*s",
                 (int)(ae - as), src + as);
    (*io_nargs)++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Propagates `has_gnu_ext` transitively across macro-to-macro references
 * in `tbl->defs` and compacts non-extension macros out of `tbl->defs`.
 *
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_propagate_and_filter_ext(struct cdd_ext_macro_table_t *tbl) {
  int changed = 1;
  size_t i;
  size_t w = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  /* Pass A: propagate `is_arch_conditional` transitively across `tbl->defs` */
  while (changed) {
    changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *b;
      size_t r = 0;
      if (tbl->defs[i].is_arch_conditional)
        continue;
      b = tbl->defs[i].body;
      while (b[r] != '\0') {
        size_t is;
        size_t j;
        rc = cdd_macro_next_ident_start(b, &r);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!MACRO_IS_ALPHA(b[r]))
          continue;
        is = r;
        while (MACRO_IS_ALNUM(b[r]))
          r++;
        for (j = 0; j < tbl->count; j++) {
          const struct cdd_ext_macro_def_t *sub = &tbl->defs[j];
          size_t nl;
          if (j == i || !sub->is_arch_conditional || sub->is_cast_prefix)
            continue;
          nl = strlen(sub->name);
          if ((r - is) != nl || memcmp(b + is, sub->name, nl) != 0)
            continue;
          if (sub->is_func) {
            const char *pp = b + r;
            rc = cdd_macro_skip_ws(&pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (*pp != '(')
              continue;
          }
          tbl->defs[i].is_arch_conditional = 1;
          changed = 1;
          break;
        }
        if (tbl->defs[i].is_arch_conditional)
          break;
      }
    }
  }

  /* Pass B: propagate `has_gnu_ext` transitively, EXCEPT never inline-expand an
     outer `is_arch_conditional` macro that has `direct_has_gnu_ext == 0` */
  changed = 1;
  while (changed) {
    changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *b;
      size_t r = 0;
      if (tbl->defs[i].has_gnu_ext || tbl->defs[i].is_arch_conditional)
        continue;
      b = tbl->defs[i].body;
      while (b[r] != '\0') {
        size_t is;
        size_t j;
        rc = cdd_macro_next_ident_start(b, &r);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!MACRO_IS_ALPHA(b[r]))
          continue;
        is = r;
        while (MACRO_IS_ALNUM(b[r]))
          r++;
        for (j = 0; j < tbl->count; j++) {
          const struct cdd_ext_macro_def_t *sub = &tbl->defs[j];
          size_t nl;
          if (j == i || !sub->has_gnu_ext || sub->is_cast_prefix)
            continue;
          nl = strlen(sub->name);
          if ((r - is) != nl || memcmp(b + is, sub->name, nl) != 0)
            continue;
          if (sub->is_func) {
            const char *pp = b + r;
            rc = cdd_macro_skip_ws(&pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (*pp != '(')
              continue;
          }
          tbl->defs[i].has_gnu_ext = 1;
          changed = 1;
          break;
        }
        if (tbl->defs[i].has_gnu_ext)
          break;
      }
    }
  }

  for (i = 0; i < tbl->count; i++) {
    if (tbl->defs[i].has_gnu_ext) {
      if (w != i)
        tbl->defs[w] = tbl->defs[i];
      w++;
    }
  }
  tbl->count = w;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves object-like and function-like (`0`-arg and `N`-arg) nested
 * extension-macro invocations inside `tbl->defs[*].body` so single-pass CST
 * substitution lowers transitive chains like `SET_PTR_TO_GLOBALS` ->
 * `ASSIGN_CONST_PTR` -> `barrier()`.
 *
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_resolve_nested_table(struct cdd_ext_macro_table_t *tbl) {
  unsigned char active_row[CDD_MAX_EXT_MACROS];
  int pass;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(active_row, 1, sizeof(active_row));
  for (pass = 0; pass < 3; pass++) {
    int any_changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *src = tbl->defs[i].body;
      char out[1024];
      size_t r = 0;
      size_t w = 0;
      int row_changed = 0;
      if (tbl->defs[i].is_cast_prefix || !active_row[i])
        continue;
      while (src[r] != '\0' && w + 2 < sizeof(out)) {
        if (src[r] == '"' || src[r] == '\'') {
          size_t qs = r;
          rc = cdd_macro_advance_quoted(src, &r);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = macro_append_bounded(out, sizeof(out), &w, src + qs, r - qs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        if (MACRO_IS_ALPHA(src[r])) {
          size_t is = r;
          size_t j;
          int did_sub = 0;
          while (MACRO_IS_ALNUM(src[r]))
            r++;
          for (j = 0; j < tbl->count; j++) {
            const struct cdd_ext_macro_def_t *sub;
            size_t nl;
            if (j == i)
              continue;
            sub = &tbl->defs[j];
            if (sub->is_cast_prefix || strstr(sub->body, "##") != NULL)
              continue;
            nl = strlen(sub->name);
            if ((r - is) != nl || memcmp(src + is, sub->name, nl) != 0)
              continue;
            if (!sub->is_func) {
              size_t sub_blen = strlen(sub->body);
              if (w + sub_blen >= sizeof(out)) {
                row_changed = 0;
                r = strlen(src);
                break;
              }
              rc = macro_append_bounded(out, sizeof(out), &w, sub->body,
                                        sub_blen);
              if (rc != CDD_C_SUCCESS)
                return rc;
              did_sub = 1;
              row_changed = 1;
              break;
            }
            {
              const char *pp = src + r;
              size_t p;
              int pd = 1;
              char sub_args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP];
              size_t sub_nargs = 0;
              size_t seg_s;
              char sub_exp[1024];
              rc = cdd_macro_skip_ws(&pp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (*pp != '(')
                continue;
              p = (size_t)(pp - src) + 1;
              seg_s = p;
              memset(sub_args, 0, sizeof(sub_args));
              while (src[p] != '\0') {
                int skipped_q = 0;
                rc = cdd_macro_try_skip_quoted(src, &p, &skipped_q);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (skipped_q)
                  continue;
                if (src[p] == '(') {
                  pd++;
                } else if (src[p] == ')') {
                  pd--;
                  if (pd == 0)
                    break;
                } else if (pd == 1 && src[p] == ',' &&
                           (!sub->is_variadic || sub_nargs < sub->num_params)) {
                  rc = macro_push_trimmed_arg(src, seg_s, p, 1, sub_args,
                                              &sub_nargs);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  seg_s = p + 1;
                }
                p++;
              }
              if (pd != 0)
                continue;
              rc = macro_push_trimmed_arg(src, seg_s, p, sub_nargs > 0,
                                          sub_args, &sub_nargs);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sub->num_params == 0 && !sub->is_variadic && sub_nargs > 0)
                continue;
              rc = cdd_macro_substitute_body(sub, sub_args, sub_nargs, sub_exp,
                                             sizeof(sub_exp));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (w + strlen(sub_exp) >= sizeof(out)) {
                row_changed = 0;
                r = strlen(src);
                break;
              }
              rc = macro_append_bounded(out, sizeof(out), &w, sub_exp,
                                        strlen(sub_exp));
              if (rc != CDD_C_SUCCESS)
                return rc;
              r = p + 1;
              did_sub = 1;
              row_changed = 1;
              break;
            }
          }
          if (!did_sub) {
            rc = macro_append_bounded(out, sizeof(out), &w, src + is, r - is);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          continue;
        }
        out[w++] = src[r++];
      }
      out[w] = '\0';
      active_row[i] = (unsigned char)row_changed;
      if (row_changed) {
        CDD_SNPRINTF(tbl->defs[i].body, sizeof(tbl->defs[i].body), "%s", out);
        any_changed = 1;
      }
    }
    if (!any_changed)
      break;
  }
  return CDD_C_SUCCESS;
}

/* Expands non-portable macros, normalizes GNU variadics, and lowers headers. */
C_CDD_EXPORT cdd_c_error_t cdd_transform_macros(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int porting_mode = 0;
  cdd_c_error_t rc;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->indent_width < 0) {
    /* Optional config referenced cleanly without discard */
  }

  if (config && (config->with_auto_win_msvc != 0 ||
                 (((int)(config->include_dirs != NULL) &
                   (int)(config->num_include_dirs > 0)) != 0) ||
                 tree->parent_preproc_ctx != NULL)) {
    porting_mode = 1;
  }

  if (porting_mode && tree->base_tokens) {
    struct cdd_ext_macro_table_t *tbl = NULL;
    struct cdd_pp_state_t pp;
    int has_inc_ctx;
    size_t i;

    rc = gnu_malloc(sizeof(struct cdd_ext_macro_table_t), (void **)&tbl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(tbl, 0, sizeof(*tbl));
    memset(&pp, 0, sizeof(pp));
    pp.active = 1;

    has_inc_ctx = ((config->include_dirs && config->num_include_dirs > 0) ||
                   tree->source_dir != NULL);

    /* 0. Pre-scan parent TU `#include` / `#define` prefix for `.c` templates
       and out-of-tree force-included `config.h` when `with_auto_win_msvc`. */
    if (config->with_auto_win_msvc && config->include_dirs &&
        config->num_include_dirs > 0) {
      rc = macro_scan_included_headers(
          "#include <config.h>\n#include <autoconf.h>\n", NULL, config, 0, 0,
          tbl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, macro_free_table(tbl));
      }
    }
    if (tree->parent_preproc_ctx != NULL) {
      rc = macro_scan_included_headers(tree->parent_preproc_ctx,
                                       tree->parent_preproc_dir, config, 1, 0,
                                       tbl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, macro_free_table(tbl));
      }
    }

    /* 1. Top-to-bottom branch-aware TU scan of `#if`, `#include`, `#define` */
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[i];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        if (pp.active && has_inc_ctx) {
          char inc_line[512];
          rc = cdd_macro_splice_directive(tk->start, tk->length, inc_line,
                                          sizeof(inc_line));
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, macro_free_table(tbl));
          }
          rc = macro_scan_included_headers(inc_line, tree->source_dir, config,
                                           0, i, tbl);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, macro_free_table(tbl));
          }
        }
        rc = cdd_macro_lower_include_next(tree, tk, config);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
        int in_arch =
            (pp.depth > 0 && pp.stack[pp.depth - 1].is_arch_cond) ? 1 : 0;
        rc = cdd_macro_parse_and_index_define(tree, tk, tk->start, tk->length,
                                              pp.active, in_arch, i, tbl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      } else if ((tk->kind >= CDD_TOKEN_PREPROC_IFDEF &&
                  tk->kind <= CDD_TOKEN_PREPROC_ENDIF) ||
                 (tk->kind == CDD_TOKEN_OTHER && tk->start[0] == '#')) {
        char dline[1536];
        rc = cdd_macro_splice_directive(tk->start, tk->length, dline,
                                        sizeof(dline));
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
        rc = cdd_macro_pp_update_directive(dline, tbl, config, &pp, i);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      }
    }

    /* 2. Propagate `has_gnu_ext` transitively, resolve nested bodies, expand */
    rc = macro_propagate_and_filter_ext(tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    rc = macro_resolve_nested_table(tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    rc = cdd_macro_expand_indexed_sites(tree, tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    return macro_free_table(tbl);
  }

  rc = expand_macro_calls_named(tree, "FOO", CDD_CST_EXPRESSION, "\"hello\"");
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc =
      expand_macro_calls_named(tree, "STRINGIFY", CDD_CST_LITERAL, "\"hello\"");
  if (rc != CDD_C_SUCCESS)
    return rc;

  return expand_macro_calls_named(tree, "CONCAT", CDD_CST_LITERAL, "42");
}
