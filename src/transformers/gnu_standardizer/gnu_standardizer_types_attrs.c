/**
 * @file gnu_standardizer_types_attrs.c
 * @brief GNU `__attribute__((...))`, alignment constant folding, `#pragma
 * pack`, and `__declspec` attribute lowering pass.
 */

/* clang-format off */
#include "gnu_standardizer_types_internal.h"
/* clang-format on */

/**
 * @brief Extracts the replacement body of an object-like `#define <name> ...`
 * directive from raw directive or source text.
 *
 * @param[in] src Source text containing one or more lines.
 * @param[in] src_len Length of `src` in bytes.
 * @param[in] name Target macro identifier.
 * @param[in] nlen Length of `name`.
 * @param[out] out_body Buffer receiving trimmed macro replacement text.
 * @param[in] out_cap Capacity of `out_body`.
 * @param[out] out_found Receives 1 if an object-like definition was found.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_find_obj_define_in_text(
    const char *src, size_t src_len, const char *name, size_t nlen,
    char *out_body, size_t out_cap, int *out_found) {
  size_t pos = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  out_body[0] = '\0';
  while (pos < src_len) {
    size_t ls = pos;
    while (ls < src_len && (src[ls] == ' ' || src[ls] == '\t'))
      ls++;
    if (ls < src_len && src[ls] == '#') {
      size_t p = ls + 1;
      while (p < src_len && (src[p] == ' ' || src[p] == '\t'))
        p++;
      if (p + 6 <= src_len && memcmp(src + p, "define", 6) == 0 &&
          (p + 6 == src_len || src[p + 6] == ' ' || src[p + 6] == '\t')) {
        p += 6;
        while (p < src_len && (src[p] == ' ' || src[p] == '\t'))
          p++;
        if (p + nlen <= src_len && memcmp(src + p, name, nlen) == 0 &&
            (p + nlen == src_len ||
             (src[p + nlen] != '(' && !isalnum((unsigned char)src[p + nlen]) &&
              src[p + nlen] != '_'))) {
          size_t w = 0;
          p += nlen;
          while (p < src_len && (src[p] == ' ' || src[p] == '\t'))
            p++;
          while (p < src_len && src[p] != '\n' && src[p] != '\r') {
            if (src[p] == '\\' && p + 1 < src_len &&
                (src[p + 1] == '\n' || src[p + 1] == '\r')) {
              p += (src[p + 1] == '\r' && p + 2 < src_len && src[p + 2] == '\n')
                       ? 3u
                       : 2u;
              if (w > 0 && w + 1 < out_cap && out_body[w - 1] != ' ')
                out_body[w++] = ' ';
              continue;
            }
            if (p + 1 < src_len && src[p] == '/' && src[p + 1] == '/')
              break;
            if (p + 1 < src_len && src[p] == '/' && src[p + 1] == '*') {
              p += 2;
              while (p + 1 < src_len && !(src[p] == '*' && src[p + 1] == '/'))
                p++;
              p = (p + 1 < src_len) ? p + 2 : src_len;
              if (w > 0 && w + 1 < out_cap && out_body[w - 1] != ' ')
                out_body[w++] = ' ';
              continue;
            }
            if (w + 1 < out_cap)
              out_body[w++] = src[p];
            p++;
          }
          while (w > 0 && (out_body[w - 1] == ' ' || out_body[w - 1] == '\t'))
            w--;
          out_body[w] = '\0';
          if (w > 0)
            *out_found = 1;
        }
      }
    }
    while (pos < src_len && src[pos] != '\n')
      pos++;
    if (pos < src_len)
      pos++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Searches a `#include` header (and transitive multi-hop `#include`s
 * with canonical-path cycle prevention) across `cur_dir` (for `"..."`) and
 * `cfg->include_dirs` for an object-like `#define <name>`.
 *
 * @param[in] rel_hdr Included header path.
 * @param[in] is_quoted Non-zero for `#include "..."`, 0 for `<...>`.
 * @param[in] cur_dir Optional directory of the including file/header.
 * @param[in] cfg Optional transform configuration providing `include_dirs`.
 * @param[in] name Target macro identifier.
 * @param[in] nlen Length of `name`.
 * @param[in] hop Current include recursion hop (`0..7`).
 * @param[in,out] visited Dynamic array of visited canonical header paths.
 * @param[in,out] num_visited Number of entries in `*visited`.
 * @param[in,out] cap_visited Capacity of `*visited`.
 * @param[out] out_body Buffer receiving trimmed macro replacement text.
 * @param[in] out_cap Capacity of `out_body`.
 * @param[out] out_found Receives 1 if resolved.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_search_hdr_define(
    const char *rel_hdr, int is_quoted, const char *cur_dir,
    const cdd_transform_config_t *cfg, const char *name, size_t nlen, int hop,
    char ***visited, size_t *num_visited, size_t *cap_visited, char *out_body,
    size_t out_cap, int *out_found) {
  size_t use_cur = (is_quoted && cur_dir != NULL) ? 1u : 0u;
  size_t n_inc = (cfg && cfg->include_dirs) ? cfg->num_include_dirs : 0u;
  size_t total_d = use_cur + n_inc;
  size_t di;
  cdd_c_error_t rc;
  *out_found = 0;
  for (di = 0; di < total_d; di++) {
    const char *dir_p =
        (use_cur && di == 0) ? cur_dir : cfg->include_dirs[di - use_cur];
    char *raw_joined = NULL;
    char *joined = NULL;
    char *hsrc = NULL;
    size_t hsz = 0;
    size_t vi;
    int seen = 0;
    if (!dir_p)
      continue;
    rc = fs_path_join(dir_p, rel_hdr, &raw_joined);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_path_normalize(raw_joined, &joined);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(raw_joined);
      return rc;
    }
    C_CDD_FREE(raw_joined);
    for (vi = 0; vi < *num_visited; vi++) {
      if (strcmp((*visited)[vi], joined) == 0) {
        seen = 1;
        break;
      }
    }
    if (seen) {
      C_CDD_FREE(joined);
      break;
    }
#if defined(_MSC_VER)
    if (_access(joined, 0) == 0) {
#else
    if (access(joined, F_OK) == 0) {
#endif
      char *sub_dir = NULL;
      if (*num_visited == *cap_visited) {
        size_t ncap = (*cap_visited == 0) ? 16u : (*cap_visited * 2u);
        char **narr = (char **)C_CDD_REALLOC(*visited, ncap * sizeof(char *));
        if (!narr) {
          C_CDD_FREE(joined);
          return CDD_C_ERROR_MEMORY;
        }
        *visited = narr;
        *cap_visited = ncap;
      }
      (*visited)[(*num_visited)++] = joined;
      rc = read_to_file(joined, "rb", &hsrc, &hsz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_find_obj_define_in_text(hsrc, hsz, name, nlen, out_body, out_cap,
                                       out_found);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(hsrc);
        return rc;
      }
      if (!*out_found && hop < 8) {
        const char *q = hsrc;
        rc = get_dirname(joined, &sub_dir);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(hsrc);
          return rc;
        }
        while ((q = strstr(q, "#include")) != NULL && !*out_found) {
          int sub_quoted;
          char end_ch;
          const char *q1;
          const char *q2;
          q += 8;
          while (*q == ' ' || *q == '\t')
            q++;
          if (*q == '"' || *q == '<') {
            sub_quoted = (*q == '"');
            end_ch = sub_quoted ? '"' : '>';
            q1 = q + 1;
            q2 = strchr(q1, end_ch);
            if (q2 && (size_t)(q2 - q1) > 0 && (size_t)(q2 - q1) < 128) {
              char sub_hdr[128];
              memcpy(sub_hdr, q1, (size_t)(q2 - q1));
              sub_hdr[q2 - q1] = '\0';
              rc = gnu_search_hdr_define(sub_hdr, sub_quoted, sub_dir, cfg,
                                         name, nlen, hop + 1, visited,
                                         num_visited, cap_visited, out_body,
                                         out_cap, out_found);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(sub_dir);
                C_CDD_FREE(hsrc);
                return rc;
              }
            }
          }
        }
        C_CDD_FREE(sub_dir);
      }
      C_CDD_FREE(hsrc);
      break;
    }
    C_CDD_FREE(joined);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves an object-like `#define <name>` in `tree` or transitively in
 * local / `-I` headers included by `tree`.
 *
 * @param[in] tree Optional CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in] name Macro identifier.
 * @param[in] nlen Length of `name`.
 * @param[out] out_body Buffer receiving macro body.
 * @param[in] out_cap Capacity of `out_body`.
 * @param[out] out_found Receives 1 if resolved.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_resolve_align_macro(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg,
    const char *name, size_t nlen, char *out_body, size_t out_cap,
    int *out_found) {
  size_t i;
  cdd_c_error_t rc;
  *out_found = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      int f = 0;
      char cand[128];
      rc = gnu_find_obj_define_in_text((const char *)tk->start, tk->length,
                                       name, nlen, cand, sizeof(cand), &f);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (f) {
        CDD_SNPRINTF(out_body, out_cap, "%s", cand);
        *out_found = 1;
      }
    }
  }
  if (!*out_found &&
      (tree->source_dir != NULL ||
       (cfg && cfg->include_dirs && cfg->num_include_dirs > 0))) {
    char **visited = NULL;
    size_t num_visited = 0;
    size_t cap_visited = 0;
    size_t vi;
    for (i = 0; i < tree->base_tokens->size && !*out_found; i++) {
      const cdd_token_t *tk = &tree->base_tokens->tokens[i];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        const char *raw = (const char *)tk->start;
        size_t p;
        for (p = 0; p < tk->length; p++) {
          if (raw[p] == '"' || raw[p] == '<') {
            int is_q = (raw[p] == '"');
            char end_ch = is_q ? '"' : '>';
            size_t rem = tk->length - (p + 1);
            const char *q2 = (const char *)memchr(raw + p + 1, end_ch, rem);
            if (q2 && (size_t)(q2 - (raw + p + 1)) > 0 &&
                (size_t)(q2 - (raw + p + 1)) < 128) {
              char rel_hdr[128];
              memcpy(rel_hdr, raw + p + 1, (size_t)(q2 - (raw + p + 1)));
              rel_hdr[q2 - (raw + p + 1)] = '\0';
              rc = gnu_search_hdr_define(
                  rel_hdr, is_q, tree->source_dir, cfg, name, nlen, 0, &visited,
                  &num_visited, &cap_visited, out_body, out_cap, out_found);
              if (rc != CDD_C_SUCCESS) {
                for (vi = 0; vi < num_visited; vi++)
                  C_CDD_FREE(visited[vi]);
                C_CDD_FREE(visited);
                return rc;
              }
            }
            break;
          }
        }
      }
    }
    for (vi = 0; vi < num_visited; vi++)
      C_CDD_FREE(visited[vi]);
    C_CDD_FREE(visited);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Precedence-climbing constant integer evaluator for alignment
 * expressions containing integer literals, parentheses, bitwise/arithmetic
 * operators, and `#define` macro identifiers.
 *
 * @param[in] tree Optional CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in,out] io_p Cursor into null-terminated expression string.
 * @param[in] min_prec Minimum binary operator precedence to consume.
 * @param[in] depth Current macro/parenthesis recursion depth.
 * @param[out] out_val Evaluated unsigned integer value.
 * @param[out] out_ok Receives 1 on valid evaluation, 0 if unresolved.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_eval_align_expr_rec(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg,
    const char **io_p, int min_prec, int depth, unsigned long *out_val,
    int *out_ok) {
  const char *p = *io_p;
  unsigned long lhs = 0;
  cdd_c_error_t rc;
  *out_val = 0;
  *out_ok = 0;
  if (depth > 8)
    return CDD_C_SUCCESS;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p == '(') {
    p++;
    rc = gnu_eval_align_expr_rec(tree, cfg, &p, 1, depth + 1, &lhs, out_ok);
    if (rc != CDD_C_SUCCESS || !*out_ok)
      return rc;
    if (*p != ')') {
      *out_ok = 0;
      return CDD_C_SUCCESS;
    }
    p++;
  } else if (*p == '+' || *p == '-' || *p == '~') {
    char uop = *p++;
    rc = gnu_eval_align_expr_rec(tree, cfg, &p, 10, depth + 1, &lhs, out_ok);
    if (rc != CDD_C_SUCCESS || !*out_ok)
      return rc;
    if (uop == '-')
      lhs = 0UL - lhs;
    else if (uop == '~')
      lhs = ~lhs;
  } else if (isdigit((unsigned char)*p)) {
    char *endp = NULL;
    lhs = strtoul(p, &endp, 0);
    p = endp;
    while (*p == 'u' || *p == 'U' || *p == 'l' || *p == 'L')
      p++;
    *out_ok = 1;
  } else if (isalpha((unsigned char)*p) || *p == '_') {
    const char *id_s = p;
    char mbody[128];
    const char *mp;
    int found = 0;
    while (isalnum((unsigned char)*p) || *p == '_')
      p++;
    rc = gnu_resolve_align_macro(tree, cfg, id_s, (size_t)(p - id_s), mbody,
                                 sizeof(mbody), &found);
    if (rc != CDD_C_SUCCESS || !found)
      return rc;
    mp = mbody;
    rc = gnu_eval_align_expr_rec(tree, cfg, &mp, 1, depth + 1, &lhs, out_ok);
    if (rc != CDD_C_SUCCESS || !*out_ok)
      return rc;
    if (*mp != '\0') {
      *out_ok = 0;
      return CDD_C_SUCCESS;
    }
  } else {
    return CDD_C_SUCCESS;
  }

  for (;;) {
    int prec = 0;
    int op_len = 1;
    char op0;
    char op1;
    unsigned long rhs = 0;
    int rok = 0;
    while (*p == ' ' || *p == '\t')
      p++;
    op0 = p[0];
    op1 = (op0 != '\0') ? p[1] : '\0';
    if ((op0 == '<' && op1 == '<') || (op0 == '>' && op1 == '>')) {
      prec = 4;
      op_len = 2;
    } else if (op0 == '|' && op1 != '|') {
      prec = 1;
    } else if (op0 == '^') {
      prec = 2;
    } else if (op0 == '&' && op1 != '&') {
      prec = 3;
    } else if (op0 == '+' || op0 == '-') {
      prec = 5;
    } else if (op0 == '*' || op0 == '/' || op0 == '%') {
      prec = 6;
    }
    if (prec == 0 || prec < min_prec)
      break;
    p += op_len;
    rc =
        gnu_eval_align_expr_rec(tree, cfg, &p, prec + 1, depth + 1, &rhs, &rok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!rok || ((op0 == '/' || op0 == '%') && rhs == 0)) {
      *out_ok = 0;
      return CDD_C_SUCCESS;
    }
    if (op_len == 2 && op0 == '<')
      lhs = lhs << rhs;
    else if (op_len == 2)
      lhs = lhs >> rhs;
    else if (op0 == '|')
      lhs = lhs | rhs;
    else if (op0 == '^')
      lhs = lhs ^ rhs;
    else if (op0 == '&')
      lhs = lhs & rhs;
    else if (op0 == '+')
      lhs = lhs + rhs;
    else if (op0 == '-')
      lhs = lhs - rhs;
    else if (op0 == '*')
      lhs = lhs * rhs;
    else if (op0 == '/')
      lhs = lhs / rhs;
    else
      lhs = lhs % rhs;
  }

  *io_p = p;
  *out_val = lhs;
  return CDD_C_SUCCESS;
}

/*
 * @brief Evaluates an alignment argument token slice (integer literal,
 * `sizeof(...)`, or `#define` macro constant/arithmetic expression) into a
 * positive byte alignment value when statically known.
 */
NO_DISCARD cdd_c_error_t gnu_eval_align_tokens(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg,
    const cdd_token_t *tokens, size_t count, int is_msvc,
    unsigned long *out_align) {
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_align = 0;
  if (count == 0)
    return CDD_C_SUCCESS;
  if (count == 1 && tokens[0].kind == CDD_TOKEN_NUMBER &&
      tokens[0].length < 32) {
    char nb[32];
    memcpy(nb, tokens[0].start, tokens[0].length);
    nb[tokens[0].length] = '\0';
    *out_align = strtoul(nb, NULL, 0);
    return CDD_C_SUCCESS;
  }
  if (tokens[0].length == 6 && memcmp(tokens[0].start, "sizeof", 6) == 0 &&
      count >= 3 && tokens[1].kind == CDD_TOKEN_LPAREN &&
      tokens[count - 1].kind == CDD_TOKEN_RPAREN) {
    char ty[64];
    size_t pos = 0;
    int has_star = 0;
    int inner_pd = 0;
    for (k = 2; k + 1 < count; k++) {
      if (tokens[k].kind == CDD_TOKEN_LPAREN)
        inner_pd++;
      else if (tokens[k].kind == CDD_TOKEN_RPAREN) {
        inner_pd--;
        if (inner_pd < 0)
          break;
      }
    }
    if (inner_pd == 0) {
      for (k = 2; k + 1 < count; k++) {
        size_t need = tokens[k].length + (pos > 0 ? 1u : 0u);
        if (tokens[k].kind == CDD_TOKEN_STAR)
          has_star = 1;
        if (pos + need < sizeof(ty)) {
          if (pos > 0)
            ty[pos++] = ' ';
          memcpy(ty + pos, tokens[k].start, tokens[k].length);
          pos += tokens[k].length;
        }
      }
      ty[pos] = '\0';
      if (has_star) {
        *out_align = is_msvc ? 8UL : 4UL;
      } else {
        static const struct {
          const char *name;
          unsigned long align;
        } k_align_tbl[] = {{"size_t", 0},
                           {"ssize_t", 0},
                           {"intptr_t", 0},
                           {"uintptr_t", 0},
                           {"ptrdiff_t", 0},
                           {"int64_t", 8},
                           {"uint64_t", 8},
                           {"__int64", 8},
                           {"unsigned __int64", 8},
                           {"long long", 8},
                           {"unsigned long long", 8},
                           {"double", 8},
                           {"long double", 8},
                           {"int32_t", 4},
                           {"uint32_t", 4},
                           {"int", 4},
                           {"unsigned int", 4},
                           {"unsigned", 4},
                           {"long", 4},
                           {"unsigned long", 4},
                           {"float", 4},
                           {"int16_t", 2},
                           {"uint16_t", 2},
                           {"short", 2},
                           {"unsigned short", 2},
                           {"int8_t", 1},
                           {"uint8_t", 1},
                           {"char", 1},
                           {"unsigned char", 1},
                           {"signed char", 1}};
        size_t ai;
        for (ai = 0; ai < sizeof(k_align_tbl) / sizeof(k_align_tbl[0]); ai++) {
          if (strcmp(ty, k_align_tbl[ai].name) == 0) {
            *out_align = (k_align_tbl[ai].align == 0) ? (is_msvc ? 8UL : 4UL)
                                                      : k_align_tbl[ai].align;
            break;
          }
        }
      }
    }
  }
  if (*out_align == 0) {
    char expr_buf[128];
    const char *ep;
    unsigned long ev = 0;
    int eok = 0;
    rc = gnu_tokens_to_str(tokens, count, expr_buf, sizeof(expr_buf));
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (strstr(expr_buf, "sizeof") == NULL &&
        strstr(expr_buf, "alignof") == NULL &&
        strstr(expr_buf, "_Alignof") == NULL) {
      ep = expr_buf;
      rc = gnu_eval_align_expr_rec(tree, cfg, &ep, 1, 0, &ev, &eok);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eok && *ep == '\0' && ev > 0)
        *out_align = ev;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers a GNU `__attribute__((...))` specifier starting at `*io_i` in
 * `tree->base_tokens`.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_attribute_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p,
    struct gnu_nr_table_t *nr_tbl, size_t *io_i, int top_is_legacy_msvc,
    int top_msvc_ver, int top_is_iso_c11, int top_with_awm,
    int *io_emitted_weak_helper) {
  size_t i = *io_i;
  cdd_token_t *tok = &tree->base_tokens->tokens[i];
  cdd_c_error_t rc;
  if (i + 2 < tree->base_tokens->size &&
      tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
      tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN) {
    size_t attr_end = 0;
    int lp_cnt = 2;
    size_t scan_k;
    for (scan_k = i + 3; scan_k < tree->base_tokens->size; scan_k++) {
      if (tree->base_tokens->tokens[scan_k].kind == CDD_TOKEN_LPAREN)
        lp_cnt++;
      else if (tree->base_tokens->tokens[scan_k].kind == CDD_TOKEN_RPAREN) {
        lp_cnt--;
        if (lp_cnt == 0) {
          attr_end = scan_k;
          break;
        }
      }
    }
    if (attr_end > i + 3) {
      int is_msvc = 0;
      int is_iso_c89 = 0;
      int is_iso_c99 = 0;
      int inside_declspec = 0;
      int emit_in_place_before_pp = 0;
      int prev_is_agg_kw = 0;
      int after_declarator = 0;
      size_t decl_idx = i;
      size_t item_s = i + 3;
      int has_cleanup_only = 0;
      struct gnu_decl_attr_info_t dinfo;

      if (ctx_p->config) {
        rc = gnu_is_msvc_target(ctx_p->config, &is_msvc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
            ctx_p->config->target_c99) {
          is_iso_c99 = 1;
        }
      }

      /* Detect `__declspec(__attribute__((noinline)))` (`C2485`) and
         `struct __attribute__((aligned(N))) { ... }` */
      {
        size_t pv = i;
        while (pv > 0 && tree->base_tokens->tokens[pv - 1].length == 0)
          pv--;
        if (pv > 0) {
          const cdd_token_t *ptk = &tree->base_tokens->tokens[pv - 1];
          if (ptk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
              (ptk->length == 5 && memcmp(ptk->start, "union", 5) == 0)) {
            prev_is_agg_kw = 1;
          } else if (ptk->kind == CDD_TOKEN_RBRACKET ||
                     (ptk->kind == CDD_TOKEN_IDENTIFIER &&
                      attr_end + 1 < tree->base_tokens->size &&
                      (tree->base_tokens->tokens[attr_end + 1].kind ==
                           CDD_TOKEN_SEMICOLON ||
                       tree->base_tokens->tokens[attr_end + 1].kind ==
                           CDD_TOKEN_ASSIGN ||
                       tree->base_tokens->tokens[attr_end + 1].kind ==
                           CDD_TOKEN_COMMA))) {
            after_declarator = 1;
          } else if (ptk->kind == CDD_TOKEN_LPAREN) {
            size_t pv2 = pv - 1;
            if (pv2 > 0 && tree->base_tokens->tokens[pv2 - 1].length == 10 &&
                memcmp(tree->base_tokens->tokens[pv2 - 1].start, "__declspec",
                       10) == 0) {
              inside_declspec = 1;
            }
          }
        }
      }

      rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (decl_idx == i && attr_end + 1 < tree->base_tokens->size) {
        size_t nx_d = attr_end + 1;
        int nx_is_pp = 0;
        rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[nx_d], &nx_is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nx_is_pp) {
          emit_in_place_before_pp = 1;
        } else {
          decl_idx = nx_d;
        }
      }
      rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                    tree->base_tokens->size, decl_idx, &dinfo);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* Check if single `cleanup(fn)` / `__cleanup__(fn)`: leave for
         `gnu_standardize_unroll_ctx`. */
      {
        char anm0[64];
        rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                tree->base_tokens->tokens[i + 3].length, anm0,
                                sizeof(anm0));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(anm0, "cleanup") == 0)
          has_cleanup_only = 1;
      }
      if (has_cleanup_only)
        return CDD_C_SUCCESS;

      /* Preserve exact legacy single-arg `aligned(N)` CST splice on
         default non-MSVC, non-C89/C99 object declarations so existing
         node-OOM tests hold while excluding typedefs, functions, and
         tag-only struct/union declarations (`7c`). */
      if (!is_msvc && !is_iso_c89 && !is_iso_c99 && !top_is_iso_c11 &&
          !inside_declspec && !emit_in_place_before_pp && !dinfo.is_typedef &&
          !dinfo.is_fn_decl && !dinfo.is_tag_only_agg && !prev_is_agg_kw &&
          !after_declarator && attr_end == i + 8 &&
          tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_LPAREN &&
          tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_RPAREN) {
        char anm_al[64];
        rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                tree->base_tokens->tokens[i + 3].length, anm_al,
                                sizeof(anm_al));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(anm_al, "aligned") == 0) {
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char snip[160];
          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(snip, sizeof(snip), "_Alignas(%.*s)",
                       (int)tree->base_tokens->tokens[i + 5].length,
                       (const char *)tree->base_tokens->tokens[i + 5].start);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 9, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tok->kind = CDD_TOKEN_OTHER;
          *io_i = attr_end;
          return CDD_C_SUCCESS;
        }
      }

      /* Walk comma-separated items inside `__attribute__(( ... ))` */
      {
        const char *inline_repl = NULL;
        char inline_dyn[512];
        size_t idyn_w = 0;
        char lead_dspec[512];
        size_t ld_w = 0;
        int did_action = 0;
        int handled_entire_decl = 0;
        int has_weak_attr = 0;
        int has_noinline_attr = 0;
        char alias_target[128];
        char ifunc_resolver[128];
        char vec_sz_expr[96];
        size_t item_Count = 0;
        inline_dyn[0] = '\0';
        lead_dspec[0] = '\0';
        alias_target[0] = '\0';
        ifunc_resolver[0] = '\0';
        vec_sz_expr[0] = '\0';

        while (item_s < attr_end - 1) {
          size_t item_e = item_s;
          int pd = 0;
          char aname[64];
          while (item_e < attr_end - 1) {
            if (tree->base_tokens->tokens[item_e].kind == CDD_TOKEN_LPAREN)
              pd++;
            else if (tree->base_tokens->tokens[item_e].kind ==
                     CDD_TOKEN_RPAREN) {
              pd--;
            } else if (pd == 0 && tree->base_tokens->tokens[item_e].kind ==
                                      CDD_TOKEN_COMMA) {
              break;
            }
            item_e++;
          }
          if (item_e > item_s) {
            cdd_token_t *at = &tree->base_tokens->tokens[item_s];
            item_Count++;
            rc =
                gnu_norm_attr_name(at->start, at->length, aname, sizeof(aname));
            if (rc != CDD_C_SUCCESS)
              return rc;

            if (strcmp(aname, "packed") == 0) {
              size_t push_idx = decl_idx;
              size_t k_semi;
              size_t found_semi = tree->base_tokens->size;
              int bd = 0;
              rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[push_idx],
                                   "\n#pragma pack(push, 1)\n");
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (k_semi = i; k_semi < tree->base_tokens->size; k_semi++) {
                if (tree->base_tokens->tokens[k_semi].kind == CDD_TOKEN_LBRACE)
                  bd++;
                else if (tree->base_tokens->tokens[k_semi].kind ==
                         CDD_TOKEN_RBRACE)
                  bd--;
                else if (bd == 0 && tree->base_tokens->tokens[k_semi].kind ==
                                        CDD_TOKEN_SEMICOLON) {
                  found_semi = k_semi;
                  rc = gnu_append_tok(tree, &tree->base_tokens->tokens[k_semi],
                                      "\n#pragma pack(pop)\n");
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  break;
                }
              }
              if (is_msvc && found_semi < tree->base_tokens->size) {
                rc = gnu_rewrite_msvc_packed_bitfields(tree, decl_idx,
                                                       found_semi);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "aligned") == 0) {
              char al_val[128];
              unsigned long eval_al = 0;
              int al_all_digits = 1;
              int al_truncated = 0;
              int al_is_msvc_const = 0;
              int al_sub_max = 0;
              int is_iso_c11 = top_is_iso_c11;
              size_t ak;
              al_val[0] = '\0';
              if (item_s + 2 < item_e &&
                  tree->base_tokens->tokens[item_s + 1].kind ==
                      CDD_TOKEN_LPAREN) {
                size_t av_s = item_s + 2;
                size_t av_e = av_s;
                int apd = 1;
                for (;;) {
                  if (tree->base_tokens->tokens[av_e].kind == CDD_TOKEN_LPAREN)
                    apd++;
                  else if (tree->base_tokens->tokens[av_e].kind ==
                           CDD_TOKEN_RPAREN) {
                    apd--;
                    if (apd == 0)
                      break;
                  }
                  av_e++;
                }
                if (av_e > av_s) {
                  rc = gnu_eval_align_tokens(tree, ctx_p->config,
                                             &tree->base_tokens->tokens[av_s],
                                             av_e - av_s, is_msvc, &eval_al);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (eval_al > 0) {
                    CDD_SNPRINTF(al_val, sizeof(al_val), "%lu", eval_al);
                  } else {
                    size_t pos_a = 0;
                    size_t tk_i;
                    for (tk_i = av_s; tk_i < av_e; tk_i++) {
                      size_t tl = tree->base_tokens->tokens[tk_i].length;
                      if (pos_a > 0 && pos_a + 1 < sizeof(al_val))
                        al_val[pos_a++] = ' ';
                      if (pos_a + tl < sizeof(al_val)) {
                        memcpy(al_val + pos_a,
                               tree->base_tokens->tokens[tk_i].start, tl);
                        pos_a += tl;
                      } else {
                        al_truncated = 1;
                      }
                    }
                    al_val[pos_a] = '\0';
                  }
                }
              }
              if (al_val[0] == '\0') {
                CDD_SNPRINTF(al_val, sizeof(al_val), "16");
              }
              for (ak = 0; al_val[ak] != '\0'; ak++) {
                if (!isdigit((unsigned char)al_val[ak])) {
                  al_all_digits = 0;
                  break;
                }
              }
              al_is_msvc_const =
                  (al_all_digits ||
                   (!al_truncated && strstr(al_val, "sizeof") == NULL &&
                    strstr(al_val, "alignof") == NULL &&
                    strstr(al_val, "_Alignof") == NULL));
              al_sub_max = (eval_al > 0 && eval_al < 16);
              if (dinfo.is_fn_decl) {
                /* Never emit `_Alignas` or `__declspec(align)` on functions
                   (`7c`) */
                if (is_msvc) {
                  inline_repl = "";
                } else {
                  CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                               "/* aligned(%s) */", al_val);
                  inline_repl = inline_dyn;
                }
              } else if (dinfo.is_typedef) {
                /* Never emit `_Alignas` inside `typedef` (`C7704`, `7c`) */
                if (is_msvc && al_is_msvc_const &&
                    dinfo.struct_kw_idx != (size_t)-1 &&
                    !emit_in_place_before_pp) {
                  char dspec[192];
                  CDD_SNPRINTF(dspec, sizeof(dspec), "__declspec(align(%s)) ",
                               al_val);
                  rc = gnu_prepend_tok(
                      tree, &tree->base_tokens->tokens[dinfo.struct_kw_idx],
                      dspec);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                } else if (is_msvc) {
                  inline_repl = "";
                } else if (is_iso_c11 || is_iso_c99) {
                  CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                               "__attribute__((__aligned__(%s)))", al_val);
                  inline_repl = inline_dyn;
                } else {
                  CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                               "/* aligned(%s) */", al_val);
                  inline_repl = inline_dyn;
                }
              } else if (is_msvc) {
                if (al_is_msvc_const) {
                  if (emit_in_place_before_pp) {
                    char al_sp[192];
                    CDD_SNPRINTF(al_sp, sizeof(al_sp), "__declspec(align(%s))",
                                 al_val);
                    rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                         &idyn_w, 1, al_sp, strlen(al_sp));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = inline_dyn;
                  } else {
                    ld_w += (size_t)CDD_SNPRINTF(
                        lead_dspec + ld_w, sizeof(lead_dspec) - ld_w,
                        "__declspec(align(%s)) ", al_val);
                    inline_repl = "";
                  }
                } else if (!prev_is_agg_kw && !dinfo.is_tag_only_agg &&
                           ctx_p->config->target_profile ==
                               CDD_TARGET_PROFILE_MSVC_MODERN &&
                           !ctx_p->config->target_c89 &&
                           !ctx_p->config->target_c99) {
                  CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn), "_Alignas(%s)",
                               al_val);
                  inline_repl = inline_dyn;
                } else {
                  CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                               "/* aligned(%s) */", al_val);
                  inline_repl = inline_dyn;
                }
              } else if (is_iso_c99 || (is_iso_c11 && (dinfo.is_tag_only_agg ||
                                                       al_sub_max))) {
                CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                             "__attribute__((__aligned__(%s)))", al_val);
                inline_repl = inline_dyn;
              } else if (is_iso_c89 || dinfo.is_tag_only_agg) {
                CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                             "/* aligned(%s) */", al_val);
                inline_repl = inline_dyn;
              } else if (prev_is_agg_kw || after_declarator) {
                char aspec[192];
                CDD_SNPRINTF(aspec, sizeof(aspec), "_Alignas(%s) ", al_val);
                rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                                     aspec);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                inline_repl = "";
              } else {
                CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn), "_Alignas(%s)",
                             al_val);
                inline_repl = inline_dyn;
              }
              did_action = 1;
            } else if (strcmp(aname, "noreturn") == 0) {
              if (dinfo.is_fn_decl && !dinfo.is_typedef) {
                const cdd_token_t *fnt =
                    &tree->base_tokens->tokens[dinfo.fn_name_idx];
                int act_nr = 0;
                if (is_msvc) {
                  act_nr = dinfo.is_void_fn ? 1 : 0;
                } else if (!is_iso_c89 && (!is_iso_c99 || top_with_awm)) {
                  act_nr = 1;
                }
                rc = gnu_nr_add(nr_tbl, (const char *)fnt->start, fnt->length,
                                dinfo.is_void_fn, act_nr);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (inside_declspec) {
                inline_repl = "noreturn";
              } else if (is_msvc) {
                if ((dinfo.is_fn_decl && !dinfo.is_void_fn) ||
                    dinfo.is_typedef) {
                  /* Avoid MSVC `C4646` on non-`void` return functions */
                  inline_repl = "";
                } else if (emit_in_place_before_pp) {
                  rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                       1, "__declspec(noreturn)", 20);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = inline_dyn;
                } else {
                  ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                               sizeof(lead_dspec) - ld_w,
                                               "__declspec(noreturn) ");
                  inline_repl = "";
                }
              } else if (dinfo.is_typedef || is_iso_c89) {
                inline_repl = "/* noreturn */";
              } else if (is_iso_c99) {
                if (top_with_awm) {
                  const char *pg =
                      dinfo.is_void_fn
                          ? "\n#if defined(__GNUC__) || defined(__clang__)"
                            "\n__attribute__((__noreturn__))\n"
                            "#elif defined(_MSC_VER)\n"
                            "__declspec(noreturn)\n"
                            "#elif defined(__STDC_VERSION__) && "
                            "__STDC_VERSION__ >= 201112L\n_Noreturn\n"
                            "#endif\n"
                          : "\n#if defined(__GNUC__) || defined(__clang__)"
                            "\n__attribute__((__noreturn__))\n"
                            "#elif defined(__STDC_VERSION__) && "
                            "__STDC_VERSION__ >= 201112L\n_Noreturn\n"
                            "#endif\n";
                  if (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx) {
                    rc = gnu_prepend_tok(
                        tree, &tree->base_tokens->tokens[decl_idx], pg);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = "";
                  } else {
                    inline_repl = pg;
                  }
                } else {
                  inline_repl = "/* noreturn */";
                }
              } else if (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx) {
                rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                                     "_Noreturn ");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                inline_repl = "";
              } else {
                inline_repl = "_Noreturn";
              }
              did_action = 1;
            } else if (strcmp(aname, "noinline") == 0) {
              has_noinline_attr = 1;
              if (inside_declspec) {
                inline_repl = "noinline";
                did_action = 1;
              } else if (is_msvc) {
                if (emit_in_place_before_pp) {
                  rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                       1, "__declspec(noinline)", 20);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = inline_dyn;
                } else {
                  ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                               sizeof(lead_dspec) - ld_w,
                                               "__declspec(noinline) ");
                  inline_repl = "";
                }
                did_action = 1;
              } else {
                inline_repl = "/* noinline */";
              }
            } else if (strcmp(aname, "always_inline") == 0) {
              if (inside_declspec) {
                inline_repl = "";
                did_action = 1;
              } else if (is_msvc) {
                size_t ki;
                size_t scan_start_ai = dinfo.full_decl_idx < decl_idx
                                           ? dinfo.full_decl_idx
                                           : decl_idx;
                size_t scan_lim =
                    (dinfo.is_fn_decl && dinfo.fn_lparen_idx > attr_end)
                        ? dinfo.fn_lparen_idx
                        : attr_end;
                if (!dinfo.is_fn_decl) {
                  size_t ek = attr_end + 1;
                  while (
                      ek < tree->base_tokens->size &&
                      tree->base_tokens->tokens[ek].kind != CDD_TOKEN_LPAREN &&
                      tree->base_tokens->tokens[ek].kind !=
                          CDD_TOKEN_SEMICOLON &&
                      tree->base_tokens->tokens[ek].kind != CDD_TOKEN_LBRACE) {
                    int ek_is_pp = 0;
                    rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[ek],
                                            &ek_is_pp);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (ek_is_pp)
                      break;
                    ek++;
                  }
                  scan_lim = ek;
                }
                for (ki = scan_start_ai < i ? scan_start_ai : i; ki < scan_lim;
                     ki++) {
                  cdd_token_t *itk;
                  if (ki >= i && ki <= attr_end)
                    continue;
                  itk = &tree->base_tokens->tokens[ki];
                  if (itk->kind == CDD_TOKEN_IDENTIFIER &&
                      ((itk->length == 6 &&
                        memcmp(itk->start, "inline", 6) == 0) ||
                       (itk->length == 8 &&
                        memcmp(itk->start, "__inline", 8) == 0) ||
                       (itk->length == 10 &&
                        memcmp(itk->start, "__inline__", 10) == 0) ||
                       (itk->length == 13 &&
                        memcmp(itk->start, "__forceinline", 13) == 0))) {
                    if (ki > attr_end) {
                      cdd_trivia_t *tr = itk->leading_trivia;
                      while (tr) {
                        cdd_trivia_t *nxt = tr->next;
                        C_CDD_FREE(tr);
                        tr = nxt;
                      }
                      itk->leading_trivia = NULL;
                    }
                    rc = replace_token_with_text(tree, itk, itk->kind, "", 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
                if (emit_in_place_before_pp || !dinfo.is_fn_decl ||
                    i < dinfo.fn_lparen_idx) {
                  rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                       1, "__forceinline", 13);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = inline_dyn;
                } else {
                  ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                               sizeof(lead_dspec) - ld_w,
                                               "__forceinline ");
                  inline_repl = "";
                }
                did_action = 1;
              } else {
                inline_repl = "/* always_inline */";
              }
            } else if (strcmp(aname, "visibility") == 0) {
              /* Strip `visibility("...")` cleanly (`7e`, avoiding MSVC
                 `C2375` against unannotated public header prototypes) */
              inline_repl = is_msvc ? "" : "/* attribute */";
              did_action = 1;
            } else if (strcmp(aname, "deprecated") == 0) {
              char dep_arg[192];
              dep_arg[0] = '\0';
              if (item_s + 2 < item_e &&
                  tree->base_tokens->tokens[item_s + 1].kind ==
                      CDD_TOKEN_LPAREN) {
                size_t da_e = item_e - 1;
                if (tree->base_tokens->tokens[da_e].kind == CDD_TOKEN_RPAREN &&
                    da_e > item_s + 2) {
                  rc = gnu_tokens_to_str(&tree->base_tokens->tokens[item_s + 2],
                                         da_e - (item_s + 2), dep_arg,
                                         sizeof(dep_arg));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              if (inside_declspec) {
                if (dep_arg[0] != '\0' &&
                    (top_msvc_ver == 0 || top_msvc_ver >= 1400)) {
                  idyn_w += (size_t)CDD_SNPRINTF(inline_dyn + idyn_w,
                                                 sizeof(inline_dyn) - idyn_w,
                                                 "deprecated(%s)", dep_arg);
                  inline_repl = inline_dyn;
                } else {
                  inline_repl = "deprecated";
                }
                did_action = 1;
              } else if (is_msvc) {
                size_t comma_k;
                size_t last_comma = 0;
                int c_bd = 0;
                int c_pd = 0;
                const cdd_token_t *dep_id = NULL;
                for (comma_k = decl_idx; comma_k < i; comma_k++) {
                  enum cdd_token_kind_t ck_kind =
                      tree->base_tokens->tokens[comma_k].kind;
                  if (ck_kind == CDD_TOKEN_LBRACE)
                    c_bd++;
                  else if (ck_kind == CDD_TOKEN_RBRACE)
                    c_bd -= (c_bd > 0);
                  else if (ck_kind == CDD_TOKEN_LPAREN)
                    c_pd++;
                  else if (ck_kind == CDD_TOKEN_RPAREN)
                    c_pd -= (c_pd > 0);
                  else if (c_bd == 0 && c_pd == 0 && ck_kind == CDD_TOKEN_COMMA)
                    last_comma = comma_k + 1;
                }
                if (!dinfo.is_fn_decl && last_comma > 0 &&
                    dinfo.end_idx < tree->base_tokens->size) {
                  size_t fk;
                  for (fk = last_comma; fk < dinfo.end_idx; fk++) {
                    if (fk >= i && fk <= attr_end)
                      continue;
                    if (tree->base_tokens->tokens[fk].kind ==
                        CDD_TOKEN_IDENTIFIER) {
                      dep_id = &tree->base_tokens->tokens[fk];
                      break;
                    }
                  }
                }
                if (dep_id != NULL) {
                  char prag_dep[256];
                  CDD_SNPRINTF(prag_dep, sizeof(prag_dep),
                               "\n#pragma deprecated(%.*s)\n",
                               (int)dep_id->length,
                               (const char *)dep_id->start);
                  rc = gnu_append_tok(tree,
                                      &tree->base_tokens->tokens[dinfo.end_idx],
                                      prag_dep);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                } else {
                  char dep_spec[240];
                  if (dep_arg[0] != '\0' &&
                      (top_msvc_ver == 0 || top_msvc_ver >= 1400)) {
                    CDD_SNPRINTF(dep_spec, sizeof(dep_spec),
                                 "__declspec(deprecated(%s))", dep_arg);
                  } else {
                    CDD_SNPRINTF(dep_spec, sizeof(dep_spec),
                                 "__declspec(deprecated)");
                  }
                  if (emit_in_place_before_pp) {
                    rc =
                        gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                        1, dep_spec, strlen(dep_spec));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = inline_dyn;
                  } else {
                    ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                                 sizeof(lead_dspec) - ld_w,
                                                 "%s ", dep_spec);
                    inline_repl = "";
                  }
                }
                did_action = 1;
              }
            } else if (strcmp(aname, "malloc") == 0) {
              if (is_msvc) {
                if ((!dinfo.is_fn_decl ||
                     (dinfo.has_ptr_ret && !dinfo.is_typedef))) {
                  if (inside_declspec) {
                    inline_repl = "restrict";
                  } else if (emit_in_place_before_pp) {
                    rc =
                        gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                        1, "__declspec(restrict)", 20);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = inline_dyn;
                  } else {
                    ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                                 sizeof(lead_dspec) - ld_w,
                                                 "__declspec(restrict) ");
                    inline_repl = "";
                  }
                } else {
                  inline_repl = "";
                }
                did_action = 1;
              }
            } else if (strcmp(aname, "alloc_size") == 0 ||
                       strcmp(aname, "alloc_align") == 0 ||
                       strcmp(aname, "assume_aligned") == 0 ||
                       strcmp(aname, "target") == 0 ||
                       strcmp(aname, "target_clones") == 0) {
              did_action = 1;
            } else if (strcmp(aname, "no_sanitize_address") == 0 ||
                       strcmp(aname, "no_sanitize_undefined") == 0 ||
                       strcmp(aname, "no_sanitize_thread") == 0 ||
                       strcmp(aname, "no_sanitize_memory") == 0 ||
                       strcmp(aname, "no_sanitize") == 0) {
              int is_addr_san = (strcmp(aname, "no_sanitize_address") == 0);
              if (!is_addr_san && strcmp(aname, "no_sanitize") == 0 &&
                  item_s + 2 < item_e) {
                size_t sk;
                for (sk = item_s + 2; sk < item_e; sk++) {
                  const cdd_token_t *stk = &tree->base_tokens->tokens[sk];
                  if (stk->kind == CDD_TOKEN_STRING && stk->length == 9 &&
                      memcmp(stk->start, "\"address\"", 9) == 0) {
                    is_addr_san = 1;
                    break;
                  }
                }
              }
              if (is_msvc && !top_is_legacy_msvc && is_addr_san) {
                if (inside_declspec) {
                  inline_repl = "no_sanitize_address";
                } else if (emit_in_place_before_pp) {
                  rc =
                      gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn), &idyn_w,
                                      1, "__declspec(no_sanitize_address)", 31);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = inline_dyn;
                } else {
                  ld_w += (size_t)CDD_SNPRINTF(
                      lead_dspec + ld_w, sizeof(lead_dspec) - ld_w,
                      "__declspec(no_sanitize_address) ");
                  inline_repl = "";
                }
              }
              did_action = 1;
            } else if (strcmp(aname, "weak") == 0) {
              has_weak_attr = 1;
              did_action = 1;
            } else if (strcmp(aname, "alias") == 0 && item_s + 2 < item_e &&
                       tree->base_tokens->tokens[item_s + 2].kind ==
                           CDD_TOKEN_STRING &&
                       tree->base_tokens->tokens[item_s + 2].length > 2) {
              const cdd_token_t *ast = &tree->base_tokens->tokens[item_s + 2];
              size_t al = ast->length - 2;
              if (al >= sizeof(alias_target))
                al = sizeof(alias_target) - 1;
              memcpy(alias_target, ast->start + 1, al);
              alias_target[al] = '\0';
              did_action = 1;
            } else if (strcmp(aname, "ifunc") == 0 && item_s + 2 < item_e &&
                       tree->base_tokens->tokens[item_s + 2].kind ==
                           CDD_TOKEN_STRING &&
                       tree->base_tokens->tokens[item_s + 2].length > 2) {
              const cdd_token_t *ist = &tree->base_tokens->tokens[item_s + 2];
              size_t il = ist->length - 2;
              if (il >= sizeof(ifunc_resolver))
                il = sizeof(ifunc_resolver) - 1;
              memcpy(ifunc_resolver, ist->start + 1, il);
              ifunc_resolver[il] = '\0';
              did_action = 1;
            } else if (strcmp(aname, "section") == 0 && is_msvc &&
                       item_s + 2 < item_e &&
                       tree->base_tokens->tokens[item_s + 2].kind ==
                           CDD_TOKEN_STRING) {
              cdd_token_t *st = &tree->base_tokens->tokens[item_s + 2];
              ld_w += (size_t)CDD_SNPRINTF(
                  lead_dspec + ld_w, sizeof(lead_dspec) - ld_w,
                  "__declspec(allocate(%.*s)) ", (int)st->length,
                  (const char *)st->start);
              inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "warn_unused_result") == 0 && is_msvc) {
              ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                           sizeof(lead_dspec) - ld_w,
                                           "_Check_return_ ");
              inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "format") == 0 && item_s + 4 < item_e) {
              char archetype[32];
              cdd_token_t *arch_t = &tree->base_tokens->tokens[item_s + 2];
              rc = gnu_norm_attr_name(arch_t->start, arch_t->length, archetype,
                                      sizeof(archetype));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_msvc && strcmp(archetype, "printf") == 0 &&
                  tree->base_tokens->tokens[item_s + 4].kind ==
                      CDD_TOKEN_NUMBER) {
                char fnum[16];
                size_t fl = tree->base_tokens->tokens[item_s + 4].length;
                if (fl >= sizeof(fnum))
                  fl = sizeof(fnum) - 1;
                memcpy(fnum, tree->base_tokens->tokens[item_s + 4].start, fl);
                fnum[fl] = '\0';
                rc =
                    gnu_inject_printf_sal(tree, decl_idx, attr_end, atoi(fnum));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (inline_repl == NULL)
                  inline_repl = "";
              } else if (inline_repl == NULL) {
                inline_repl = "/* attribute */";
              }
              did_action = 1;
            } else if ((strcmp(aname, "constructor") == 0 ||
                        strcmp(aname, "destructor") == 0) &&
                       is_msvc) {
              rc = gnu_emit_msvc_crt_xcu(tree, decl_idx, attr_end,
                                         strcmp(aname, "destructor") == 0 ? 1
                                                                          : 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "vector_size") == 0) {
              if (item_s + 2 < item_e &&
                  tree->base_tokens->tokens[item_s + 1].kind ==
                      CDD_TOKEN_LPAREN) {
                size_t ve = item_e - 1;
                if (tree->base_tokens->tokens[ve].kind == CDD_TOKEN_RPAREN &&
                    ve > item_s + 2) {
                  rc = gnu_tokens_to_str(&tree->base_tokens->tokens[item_s + 2],
                                         ve - (item_s + 2), vec_sz_expr,
                                         sizeof(vec_sz_expr));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "mode") == 0 && item_s + 2 < item_e) {
              char mnorm[16];
              cdd_token_t *mv = &tree->base_tokens->tokens[item_s + 2];
              rc = gnu_norm_attr_name(mv->start, mv->length, mnorm,
                                      sizeof(mnorm));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (strcmp(mnorm, "QI") == 0)
                inline_repl = "/* mode(QI) -> int8_t */";
              else if (strcmp(mnorm, "HI") == 0)
                inline_repl = "/* mode(HI) -> int16_t */";
              else if (strcmp(mnorm, "SI") == 0)
                inline_repl = "/* mode(SI) -> int32_t */";
              else if (strcmp(mnorm, "DI") == 0)
                inline_repl = "/* mode(DI) -> int64_t */";
              else if (strcmp(mnorm, "TI") == 0)
                inline_repl = "/* mode(TI) -> int128_t */";
              else
                inline_repl = "";
              did_action = 1;
            } else if (strcmp(aname, "unused") == 0) {
              if (inline_repl == NULL)
                inline_repl = "/* unused */";
              did_action = 1;
            } else if (strcmp(aname, "transparent_union") == 0) {
              inline_repl = "/* transparent_union */";
              did_action = 1;
            }
          }
          item_s = (item_e < attr_end - 1) ? (item_e + 1) : item_e;
        }

        if (ifunc_resolver[0] != '\0') {
          rc = gnu_apply_ifunc_wrapper(tree, &dinfo, decl_idx, i, attr_end,
                                       ifunc_resolver, is_msvc, is_iso_c89);
          if (rc != CDD_C_SUCCESS)
            return rc;
          *io_i = (dinfo.end_idx < tree->base_tokens->size) ? dinfo.end_idx
                                                            : attr_end;
          return CDD_C_SUCCESS;
        }

        if (vec_sz_expr[0] != '\0' && ctx_p->config != NULL) {
          rc = gnu_apply_vector_size(tree, &dinfo, decl_idx, i, attr_end,
                                     vec_sz_expr, is_msvc, is_iso_c89,
                                     top_is_iso_c11, &handled_entire_decl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (handled_entire_decl) {
            *io_i = attr_end;
            return CDD_C_SUCCESS;
          }
        }

        if (has_weak_attr || alias_target[0] != '\0') {
          char wk_repl[256];
          rc = gnu_apply_weak_or_alias(
              tree, &dinfo, decl_idx, i, attr_end, is_msvc, is_iso_c89,
              has_weak_attr, has_noinline_attr, alias_target,
              io_emitted_weak_helper, wk_repl, sizeof(wk_repl));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (wk_repl[0] != '\0') {
            CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn), "%s", wk_repl);
            inline_repl = inline_dyn;
          }
        }

        if (ld_w > 0) {
          rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                               lead_dspec);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }

        if (idyn_w > 0 && inline_repl[0] == '\0')
          inline_repl = inline_dyn;
        if (inline_repl == NULL)
          inline_repl = "";

        if (!did_action) {
          if (item_Count == 1 && attr_end == i + 5) {
            cdd_token_t *attr = &tree->base_tokens->tokens[i + 3];
            char *heap_buf = NULL;
            const char *pooled = NULL;
            rc = gnu_malloc(attr->length + 7, (void **)&heap_buf);
            if (rc != CDD_C_SUCCESS)
              return rc;
            memcpy(heap_buf, "/* ", 3);
            memcpy(heap_buf + 3, attr->start, attr->length);
            memcpy(heap_buf + 3 + attr->length, " */", 3);
            heap_buf[6 + attr->length] = '\0';
            rc = cdd_pool_string_safe(tree, heap_buf, &pooled);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(heap_buf);
              return rc;
            }
            C_CDD_FREE(heap_buf);
            inline_repl = pooled;
          } else {
            inline_repl = "/* attribute */";
          }
        } else if (inline_repl == inline_dyn) {
          const char *pooled_d = NULL;
          rc = cdd_pool_string_safe(tree, inline_dyn, &pooled_d);
          if (rc != CDD_C_SUCCESS)
            return rc;
          inline_repl = pooled_d;
        }

        {
          int need_nl_pre = 0;
          size_t wipe;
          int has_nl_to_pp = 1;
          if (inline_repl[0] != '\0') {
            rc = gnu_needs_newline_after_prev_preproc(tree, tok, &need_nl_pre);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          rc = replace_token_with_text(tree, tok, tok->kind, inline_repl,
                                       strlen(inline_repl));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (need_nl_pre) {
            rc = gnu_prepend_tok(tree, tok, "\n");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (attr_end + 1 < tree->base_tokens->size) {
            has_nl_to_pp = 0;
            rc = gnu_trivia_has_newline(
                tree->base_tokens->tokens[attr_end + 1].leading_trivia,
                &has_nl_to_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!has_nl_to_pp) {
              rc = gnu_trivia_has_newline(
                  tree->base_tokens->tokens[attr_end].trailing_trivia,
                  &has_nl_to_pp);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          for (wipe = i + 1; wipe <= attr_end; wipe++) {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[wipe],
                                         CDD_TOKEN_OTHER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (attr_end + 1 < tree->base_tokens->size) {
            int next_is_pp = 0;
            rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[attr_end + 1],
                                    &next_is_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (next_is_pp && !has_nl_to_pp) {
              int prev_pp_nl = 0;
              rc = gnu_needs_newline_after_prev_preproc(
                  tree, &tree->base_tokens->tokens[attr_end + 1], &prev_pp_nl);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!prev_pp_nl) {
                rc = gnu_append_tok(tree, &tree->base_tokens->tokens[attr_end],
                                    "\n");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
        *io_i = attr_end;
      }
    }
  }
  return CDD_C_SUCCESS;
}
