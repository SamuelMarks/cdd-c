/**
 * @file gnu_standardizer_types.c
 * @brief Type, attribute, and macro standardization pass for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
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

/**
 * @brief Evaluates an alignment argument token slice (integer literal,
 * `sizeof(...)`, or `#define` macro constant/arithmetic expression) into a
 * positive byte alignment value when statically known.
 *
 * @param[in] tree Optional CST tree for `#define` resolution.
 * @param[in] cfg Optional transform configuration for `-I` `#define` lookup.
 * @param[in] tokens Contiguous token slice inside `aligned(...)`.
 * @param[in] count Number of tokens in `tokens`.
 * @param[in] is_msvc Non-zero when targeting 64-bit LLP64 MSVC.
 * @param[out] out_align Receives evaluated alignment (>0) or 0 if unresolved.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_eval_align_tokens(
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

/**
 * @brief Finds the declaration start token index preceding an attribute.
 *
 * @param[in] toks Base token array.
 * @param[in] attr_idx Attribute token index.
 * @param[out] out_decl_idx Receives start token index of enclosing declaration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
                                         size_t attr_idx, size_t *out_decl_idx);
/**
 * @brief Prepends `prefix` onto `tok`'s pooled text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix String prefix to prepend.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                     const char *prefix);
/**
 * @brief Appends `suffix` onto `tok`'s pooled text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix String suffix to append.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                    const char *suffix);
/**
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_pp Receives 1 if `tk` is a preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk, int *out_is_pp);

/**
 * @brief Summary of the declaration enclosing an attribute token.
 */
struct gnu_decl_attr_info_t {
  size_t full_decl_idx; /**< Earliest declaration token across `#if` lines */
  size_t real_decl_idx; /**< First real declaration token index */
  size_t struct_kw_idx; /**< Index of `struct`/`union` token or `(size_t)-1` */
  size_t fn_name_idx;   /**< Index of function identifier when `is_fn_decl` */
  size_t fn_lparen_idx; /**< Index of function param `(` when `is_fn_decl` */
  size_t fn_rparen_idx; /**< Index of function param `)` when `is_fn_decl` */
  size_t end_idx;       /**< Index of terminating `;` or function `{` */
  int is_typedef;       /**< 1 if declaration contains `typedef` */
  int is_fn_decl;       /**< 1 if declaration is a function proto/definition */
  int is_void_fn;       /**< 1 if `is_fn_decl` with non-pointer `void` ret */
  int has_ptr_ret;      /**< 1 if `is_fn_decl` with pointer `*` return type */
  int has_fn_body;      /**< 1 if `is_fn_decl` ending at `{` definition body */
  int is_tag_only_agg;  /**< 1 if `struct`/`union` definition without var */
};

/**
 * @brief Checks whether any trivia node in `tr` contains a newline character.
 *
 * @param[in] tr Trivia linked list head.
 * @param[out] out_has_nl Receives 1 if a newline is present, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_trivia_has_newline(const cdd_trivia_t *tr,
                                            int *out_has_nl) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_nl = 0;
  while (tr) {
    if (tr->kind == TRIVIA_NEWLINE ||
        (tr->length > 0 && (memchr(tr->start, '\n', tr->length) != NULL ||
                            memchr(tr->start, '\r', tr->length) != NULL))) {
      *out_has_nl = 1;
      return CDD_C_SUCCESS;
    }
    tr = tr->next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is immediately preceded by a preprocessor
 * directive token with no intervening newline.
 *
 * @param[in] tree CST tree.
 * @param[in] tok Target token.
 * @param[out] out_needs_nl Receives 1 if a leading newline must be inserted
 * before `tok`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_needs_newline_after_prev_preproc(
    const cdd_cst_tree_t *tree, const cdd_token_t *tok, int *out_needs_nl) {
  const cdd_token_t *base = tree->base_tokens->tokens;
  size_t idx = (size_t)(tok - base);
  size_t p;
  int has_nl = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_needs_nl = 0;
  if (idx == 0)
    return CDD_C_SUCCESS;
  if (tok->length > 0 && tok->start[0] == '\n')
    return CDD_C_SUCCESS;
  rc = gnu_trivia_has_newline(tok->leading_trivia, &has_nl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (has_nl)
    return CDD_C_SUCCESS;
  p = idx;
  while (p > 0) {
    const cdd_token_t *pt;
    p--;
    pt = &base[p];
    rc = gnu_trivia_has_newline(pt->trailing_trivia, &has_nl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!has_nl) {
      rc = gnu_trivia_has_newline(pt->leading_trivia, &has_nl);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (has_nl)
      return CDD_C_SUCCESS;
    if (pt->length > 0) {
      if (pt->start[pt->length - 1] == '\n' ||
          pt->start[pt->length - 1] == '\r') {
        return CDD_C_SUCCESS;
      }
      return gnu_is_preproc_tok(pt, out_needs_nl);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_pp Receives 1 if `tk` is a preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk, int *out_is_pp) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_pp = 0;
  if (tk->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
      tk->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->length > 0 && tk->start[0] == '#') {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inspects the declaration starting at or after `decl_idx` to classify
 * `typedef`, `struct`/`union`, function declarations, and `void` return types.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of base tokens.
 * @param[in] decl_idx Candidate start token index.
 * @param[out] out_info Populated declaration classification structure.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
gnu_inspect_decl_context(const cdd_token_t *toks, size_t total, size_t decl_idx,
                         struct gnu_decl_attr_info_t *out_info) {
  size_t k = decl_idx;
  size_t scan_start = decl_idx;
  int bd = 0;
  int pd = 0;
  size_t rbrace_pos = (size_t)-1;
  int saw_ident_after_rbrace = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  memset(out_info, 0, sizeof(*out_info));
  out_info->full_decl_idx = decl_idx;
  out_info->real_decl_idx = decl_idx;
  out_info->struct_kw_idx = (size_t)-1;
  out_info->fn_name_idx = (size_t)-1;
  out_info->fn_rparen_idx = (size_t)-1;
  out_info->end_idx = total;

  /* Also peek past `#if`/`#endif` lines back to previous `;` / `{` / `}` for
     return-type & `typedef` inspection without moving `real_decl_idx`. */
  {
    size_t bk = decl_idx;
    int b_bd = 0;
    int b_pd = 0;
    while (bk > 0) {
      const cdd_token_t *bt;
      int is_pp = 0;
      bk--;
      bt = &toks[bk];
      if (bt->length == 0)
        continue;
      rc = gnu_is_preproc_tok(bt, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        continue;
      if (bt->kind == CDD_TOKEN_RBRACE) {
        b_bd++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_LBRACE) {
        if (b_bd > 0) {
          b_bd--;
          if (b_bd == 0) {
            size_t pv_b = bk;
            while (pv_b > 0 && toks[pv_b - 1].length == 0)
              pv_b--;
            if (pv_b == 0 || toks[pv_b - 1].kind == CDD_TOKEN_RPAREN ||
                toks[pv_b - 1].kind == CDD_TOKEN_SEMICOLON ||
                toks[pv_b - 1].kind == CDD_TOKEN_LBRACE ||
                toks[pv_b - 1].kind == CDD_TOKEN_RBRACE) {
              break;
            }
          }
          continue;
        }
        break;
      }
      if (b_bd > 0)
        continue;
      if (bt->kind == CDD_TOKEN_RPAREN) {
        b_pd++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_LPAREN) {
        if (b_pd > 0) {
          b_pd--;
          continue;
        }
        break;
      }
      if (b_pd > 0)
        continue;
      if (bt->kind == CDD_TOKEN_SEMICOLON)
        break;
      scan_start = bk;
    }
  }
  out_info->full_decl_idx = scan_start;
  k = scan_start;

  for (; k < total; k++) {
    const cdd_token_t *tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (bd == 0 && pd == 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(tk, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        continue;
    }
    /* Skip `__attribute__((...))` and `__declspec(...)` */
    if (bd == 0 && pd == 0 && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < total && toks[k + 1].kind == CDD_TOKEN_LPAREN &&
        ((tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) ||
         (tk->length == 11 && memcmp(tk->start, "__attribute", 11) == 0) ||
         (tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0) ||
         (tk->length == 9 && memcmp(tk->start, "__aligned", 9) == 0) ||
         (tk->length == 8 && memcmp(tk->start, "_Alignas", 8) == 0))) {
      int apd = 0;
      k++;
      while (k < total) {
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          apd++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN) {
          apd--;
          if (apd == 0)
            break;
        }
        k++;
      }
      continue;
    }

    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (bd == 0 && pd == 0 && out_info->is_fn_decl) {
        out_info->end_idx = k;
        out_info->has_fn_body = 1;
        break;
      }
      bd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (bd > 0) {
        bd--;
        if (bd == 0 && pd == 0) {
          rbrace_pos = k;
        }
      }
      continue;
    }
    if (bd > 0)
      continue;

    if (tk->kind == CDD_TOKEN_LPAREN) {
      pd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RPAREN) {
      if (pd > 0) {
        pd--;
        if (pd == 0 && out_info->is_fn_decl &&
            out_info->fn_rparen_idx == (size_t)-1) {
          out_info->fn_rparen_idx = k;
        }
      }
      continue;
    }
    if (pd > 0)
      continue;

    if (tk->kind == CDD_TOKEN_SEMICOLON) {
      out_info->end_idx = k;
      break;
    }

    if (tk->length == 7 && memcmp(tk->start, "typedef", 7) == 0) {
      out_info->is_typedef = 1;
      continue;
    }
    if (out_info->struct_kw_idx == (size_t)-1 &&
        (tk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
         (tk->length == 5 && memcmp(tk->start, "union", 5) == 0))) {
      out_info->struct_kw_idx = k;
      continue;
    }
    if (rbrace_pos != (size_t)-1 &&
        (tk->kind == CDD_TOKEN_IDENTIFIER || tk->kind == CDD_TOKEN_STAR) &&
        !(tk->length == 8 && memcmp(tk->start, "__packed", 8) == 0) &&
        !(tk->length == 6 && memcmp(tk->start, "PACKED", 6) == 0)) {
      saw_ident_after_rbrace = 1;
    }

    if (!out_info->is_fn_decl && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < total && toks[k + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rk;
      int saw_void = 0;
      int saw_star = 0;
      /* Check if `MACRO(type) real_fn(...)` wrapper macro precedes `real_fn` */
      {
        size_t wp = k + 2;
        int wpd = 1;
        while (wp < total && wpd > 0) {
          if (toks[wp].kind == CDD_TOKEN_LPAREN)
            wpd++;
          else if (toks[wp].kind == CDD_TOKEN_RPAREN)
            wpd--;
          wp++;
        }
        if (wpd == 0 && wp + 1 < total &&
            ((toks[wp].kind == CDD_TOKEN_IDENTIFIER &&
              toks[wp + 1].kind == CDD_TOKEN_LPAREN &&
              !(toks[wp].length >= 11 &&
                memcmp(toks[wp].start, "__attribute", 11) == 0) &&
              !(toks[wp].length == 10 &&
                memcmp(toks[wp].start, "__declspec", 10) == 0) &&
              !(toks[wp].length == 9 &&
                memcmp(toks[wp].start, "__aligned", 9) == 0)) ||
             toks[wp].kind == CDD_TOKEN_STAR)) {
          size_t mk;
          for (mk = k + 2; mk + 1 < wp; mk++) {
            if (toks[mk].kind == CDD_TOKEN_STAR)
              out_info->has_ptr_ret = 1;
          }
          k = wp - 1;
          continue;
        }
      }
      out_info->is_fn_decl = 1;
      out_info->fn_name_idx = k;
      out_info->fn_lparen_idx = k + 1;
      for (rk = scan_start; rk < k; rk++) {
        const cdd_token_t *rtk = &toks[rk];
        int is_pp = 0;
        if (rtk->length == 0)
          continue;
        rc = gnu_is_preproc_tok(rtk, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        if (rtk->kind == CDD_TOKEN_STAR)
          saw_star = 1;
        else if (rtk->length == 4 && memcmp(rtk->start, "void", 4) == 0)
          saw_void = 1;
      }
      if (saw_star)
        out_info->has_ptr_ret = 1;
      if (saw_void && !saw_star && !out_info->is_typedef) {
        out_info->is_void_fn = 1;
      }
    }
  }

  if (out_info->struct_kw_idx != (size_t)-1 && rbrace_pos != (size_t)-1 &&
      !saw_ident_after_rbrace && !out_info->is_typedef) {
    out_info->is_tag_only_agg = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `unsigned` / `unsigned int` bitfield members to `unsigned
 * char` on MSVC when a packed `struct` consists solely of `unsigned` bitfields
 * whose total bit width is `<= 8` (`sizeof(S) == 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of struct declaration.
 * @param[in] semi_idx End `;` token index of struct declaration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_rewrite_msvc_packed_bitfields(cdd_cst_tree_t *tree,
                                                       size_t decl_idx,
                                                       size_t semi_idx) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t k;
  size_t lb_idx = (size_t)-1;
  size_t rb_idx = (size_t)-1;
  int saw_struct = 0;
  unsigned long total_bits = 0;
  size_t unsigned_idxs[16];
  size_t int_idxs[16];
  size_t num_rewrites = 0;
  cdd_c_error_t rc;

  for (k = decl_idx; k <= semi_idx; k++) {
    if (toks[k].kind == CDD_TOKEN_KEYWORD_STRUCT) {
      saw_struct = 1;
    } else if (saw_struct && toks[k].kind == CDD_TOKEN_LBRACE) {
      lb_idx = k;
      break;
    }
  }
  if (lb_idx == (size_t)-1)
    return CDD_C_SUCCESS;

  for (k = lb_idx + 1; toks[k].kind != CDD_TOKEN_RBRACE; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      return CDD_C_SUCCESS;
  }
  rb_idx = k;
  if (rb_idx <= lb_idx + 1)
    return CDD_C_SUCCESS;

  k = lb_idx + 1;
  while (k < rb_idx && num_rewrites < 16) {
    size_t u_idx;
    size_t i_idx = (size_t)-1;
    if (!(toks[k].length == 8 && memcmp(toks[k].start, "unsigned", 8) == 0))
      return CDD_C_SUCCESS;
    u_idx = k++;
    if (k < rb_idx && toks[k].kind == CDD_TOKEN_KEYWORD_INT) {
      i_idx = k++;
    }
    unsigned_idxs[num_rewrites] = u_idx;
    int_idxs[num_rewrites] = i_idx;
    num_rewrites++;

    for (;;) {
      unsigned long w_val = 0;
      char nbuf[16];
      size_t nl;
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_IDENTIFIER)
        k++;
      if (k >= rb_idx || toks[k].kind != CDD_TOKEN_COLON)
        return CDD_C_SUCCESS;
      k++;
      if (k >= rb_idx || toks[k].kind != CDD_TOKEN_NUMBER ||
          toks[k].length >= sizeof(nbuf))
        return CDD_C_SUCCESS;
      nl = toks[k].length;
      memcpy(nbuf, toks[k].start, nl);
      nbuf[nl] = '\0';
      w_val = strtoul(nbuf, NULL, 0);
      total_bits += w_val;
      if (total_bits > 8)
        return CDD_C_SUCCESS;
      k++;
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_COMMA) {
        k++;
        continue;
      }
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_SEMICOLON) {
        k++;
        break;
      }
      return CDD_C_SUCCESS;
    }
  }

  if (total_bits == 0)
    return CDD_C_SUCCESS;

  for (k = 0; k < num_rewrites; k++) {
    if (int_idxs[k] != (size_t)-1) {
      rc = replace_token_with_text(tree, &toks[int_idxs[k]],
                                   CDD_TOKEN_IDENTIFIER, "char", 4);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = replace_token_with_text(tree, &toks[unsigned_idxs[k]],
                                   CDD_TOKEN_IDENTIFIER, "unsigned char", 13);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU `\e` character/string escapes, `_Pragma("...")`
 * operators, and BSD/BusyBox shorthand attribute tokens (`__packed`, `PACKED`,
 * `__aligned`, `__dead2`, `__unused`, `__pure2`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_standardize_bsd_and_escapes(cdd_cst_tree_t *tree,
                                const cdd_transform_config_t *cfg, int is_msvc,
                                int is_iso_c89) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!(is_msvc || is_iso_c89))
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* 0. Strip `#pragma unroll` / `#pragma GCC` / `#pragma clang` on MSVC and
          strict ISO C89 / OpenWatcom */
    if (t->kind == CDD_TOKEN_PREPROC_PRAGMA && t->start[0] == '#') {
      const char *ps = (const char *)t->start;
      size_t pl = t->length;
      size_t pk = 1;
      while (isspace((unsigned char)ps[pk]))
        pk++;
      pk += 6;
      while (pk < pl && (ps[pk] == ' ' || ps[pk] == '\t'))
        pk++;
      if ((pk + 6 <= pl && memcmp(ps + pk, "unroll", 6) == 0 &&
           (pk + 6 == pl || !isalnum((unsigned char)ps[pk + 6]))) ||
          (pk + 8 <= pl && memcmp(ps + pk, "nounroll", 8) == 0 &&
           (pk + 8 == pl || !isalnum((unsigned char)ps[pk + 8]))) ||
          (pk + 4 <= pl && memcmp(ps + pk, "GCC ", 4) == 0) ||
          (pk + 6 <= pl && memcmp(ps + pk, "clang ", 6) == 0)) {
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
    }

    /* 1. `_Pragma("...")` -> standalone `#pragma ...` directive */
    if (t->length == 7 && memcmp(t->start, "_Pragma", 7) == 0 &&
        i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STRING &&
        tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
      const cdd_token_t *st = &tree->base_tokens->tokens[i + 2];
      char body[248];
      char pbuf[320];
      const char *pp = NULL;
      size_t si;
      size_t bw = 0;
      size_t pw = 0;
      for (si = 1; si + 1 < st->length && bw + 1 < sizeof(body); si++) {
        if (st->start[si] == '\\' &&
            (st->start[si + 1] == '"' || st->start[si + 1] == '\\')) {
          si++;
        }
        body[bw++] = (char)st->start[si];
      }
      body[bw] = '\0';
      if ((bw >= 6 && memcmp(body, "unroll", 6) == 0 &&
           (bw == 6 || !isalnum((unsigned char)body[6]))) ||
          (bw >= 8 && memcmp(body, "nounroll", 8) == 0 &&
           (bw == 8 || !isalnum((unsigned char)body[8])))) {
        pbuf[0] = '\0';
        pw = 0;
      } else if ((bw >= 4 && memcmp(body, "GCC ", 4) == 0) ||
                 (bw >= 6 && memcmp(body, "clang ", 6) == 0)) {
        pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf),
                                  "\n#ifdef __GNUC__\n#pragma %s\n#endif\n",
                                  body);
      } else {
        pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf), "\n#pragma %s\n", body);
      }
      rc = cdd_pool_string_safe(tree, pbuf, &pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_PRAGMA, pp, pw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                   CDD_TOKEN_LPAREN, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                   CDD_TOKEN_STRING, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 3],
                                   CDD_TOKEN_RPAREN, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      i += 3;
      continue;
    }

    /* 3. BSD/BusyBox shorthand attributes (`__packed`, `PACKED`, `__aligned`,
          `__dead2`, `__unused`, `__pure2`) */
    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if (i > 0 && tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE &&
          ((t->length == 8 && memcmp(t->start, "__packed", 8) == 0) ||
           (t->length == 6 && memcmp(t->start, "PACKED", 6) == 0))) {
        size_t decl_idx = i;
        size_t k_semi;
        size_t found_semi = tree->base_tokens->size;
        int bd = 0;
        rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                             "\n#pragma pack(push, 1)\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (k_semi = i + 1; k_semi < tree->base_tokens->size; k_semi++) {
          if (tree->base_tokens->tokens[k_semi].kind == CDD_TOKEN_LBRACE)
            bd++;
          else if (tree->base_tokens->tokens[k_semi].kind == CDD_TOKEN_RBRACE)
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
          rc = gnu_rewrite_msvc_packed_bitfields(tree, decl_idx, found_semi);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (t->length == 9 && memcmp(t->start, "__aligned", 9) == 0 &&
                 i + 2 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size) {
          unsigned long eval_a = 0;
          size_t decl_idx = i;
          size_t wk;
          rc = gnu_eval_align_tokens(tree, cfg,
                                     &tree->base_tokens->tokens[i + 2],
                                     rp - (i + 2), is_msvc, &eval_a);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_msvc && eval_a > 0) {
            struct gnu_decl_attr_info_t dinfo;
            rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                          tree->base_tokens->size, decl_idx,
                                          &dinfo);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!dinfo.is_fn_decl &&
                (!dinfo.is_typedef || dinfo.struct_kw_idx != (size_t)-1)) {
              char dspec[64];
              size_t tgt_i = dinfo.is_typedef ? dinfo.struct_kw_idx : decl_idx;
              CDD_SNPRINTF(dspec, sizeof(dspec), "__declspec(align(%lu)) ",
                           eval_a);
              rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[tgt_i],
                                   dspec);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          for (wk = i; wk <= rp; wk++) {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[wk],
                                         tree->base_tokens->tokens[wk].kind, "",
                                         0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rp;
        }
      } else if (t->length == 7 && memcmp(t->start, "__dead2", 7) == 0) {
        if (is_msvc) {
          size_t decl_idx = i;
          struct gnu_decl_attr_info_t dinfo;
          rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                        tree->base_tokens->size, decl_idx,
                                        &dinfo);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (dinfo.is_void_fn) {
            rc = gnu_prepend_tok(
                tree, &tree->base_tokens->tokens[dinfo.real_decl_idx],
                "__declspec(noreturn) ");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((t->length == 8 && memcmp(t->start, "__unused", 8) == 0) ||
                 (t->length == 7 && memcmp(t->start, "__pure2", 7) == 0)) {
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Strips C23 digit separators (`'`) from `raw` and checks whether the
 * token is strictly an integer literal (decimal or hex, with optional `u`/`l`
 * suffixes and no floating/imaginary characters).
 *
 * @param[in] raw Raw number token string.
 * @param[in] len Byte length of `raw`.
 * @param[out] clean_out Destination buffer with `'` removed.
 * @param[out] out_len Receives byte length of `clean_out`.
 * @param[out] out_is_int Set to 1 if `clean_out` is a plain integer literal.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
gnu_strip_and_check_int_literal(const char *raw, size_t len, char *clean_out,
                                size_t *out_len, int *out_is_int) {
  size_t i, w = 0;
  int is_hex = 0;
  size_t k = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < len; i++) {
    if (raw[i] != '\'')
      clean_out[w++] = raw[i];
  }
  clean_out[w] = '\0';
  *out_len = w;
  *out_is_int = 0;

  if (w >= 3 && clean_out[0] == '0' &&
      tolower((unsigned char)clean_out[1]) == 'x') {
    is_hex = 1;
    k = 2;
  }
  while (k < w) {
    unsigned char uc = (unsigned char)clean_out[k];
    if (!(isxdigit(uc) && (is_hex || isdigit(uc))))
      break;
    k++;
  }
  if (k == (is_hex ? 2 : 0))
    return CDD_C_SUCCESS;
  while (k < w && (tolower((unsigned char)clean_out[k]) == 'u' ||
                   tolower((unsigned char)clean_out[k]) == 'l')) {
    k++;
  }
  if (k == w)
    *out_is_int = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Strips optional leading and trailing `__` from a GNU attribute name.
 *
 * @param[in] s Raw attribute identifier bytes.
 * @param[in] len Byte length.
 * @param[out] out Normalized name buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_norm_attr_name(const uint8_t *s, size_t len, char *out,
                                        size_t cap) {
  size_t off = 0;
  size_t n = len;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (n > 4 && s[0] == '_' && s[1] == '_' && s[n - 2] == '_' &&
      s[n - 1] == '_') {
    off = 2;
    n -= 4;
  }
  if (n >= cap)
    n = cap - 1;
  memcpy(out, s + off, n);
  out[n] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the first token of the declaration containing `attr_idx`
 * (stepping backward across balanced `{ ... }` struct bodies and `(...)`
 * parameter lists).
 *
 * @param[in] toks Base token array.
 * @param[in] attr_idx Index of `__attribute__` token.
 * @param[out] out_decl_idx Receives index of declaration start token.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
                                         size_t attr_idx,
                                         size_t *out_decl_idx) {
  size_t k = attr_idx;
  int brace_d = 0;
  int paren_d = 0;
  size_t best = attr_idx;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k > 0) {
    const cdd_token_t *tk;
    int is_pp = 0;
    k--;
    tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (tk->kind == CDD_TOKEN_RBRACE) {
      brace_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (brace_d > 0) {
        brace_d--;
        if (brace_d == 0) {
          size_t pv_k = k;
          while (pv_k > 0 && toks[pv_k - 1].length == 0)
            pv_k--;
          if (pv_k == 0 || toks[pv_k - 1].kind == CDD_TOKEN_RPAREN ||
              toks[pv_k - 1].kind == CDD_TOKEN_SEMICOLON ||
              toks[pv_k - 1].kind == CDD_TOKEN_LBRACE ||
              toks[pv_k - 1].kind == CDD_TOKEN_RBRACE) {
            /* Preceding `{ ... }` was a function body or block, not a struct */
            break;
          }
        }
        continue;
      }
      break;
    }
    if (brace_d > 0)
      continue;
    if (tk->kind == CDD_TOKEN_RPAREN) {
      paren_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LPAREN) {
      if (paren_d > 0) {
        paren_d--;
        continue;
      }
      break;
    }
    if (paren_d > 0)
      continue;
    if (tk->kind == CDD_TOKEN_SEMICOLON)
      break;
    rc = gnu_is_preproc_tok(tk, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      break;
    best = k;
  }
  *out_decl_idx = best;
  return CDD_C_SUCCESS;
}

/**
 * @brief Prepends `prefix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix Null-terminated prefix string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                     const char *prefix) {
  size_t plen = strlen(prefix);
  int add_nl = 0;
  size_t total_len;
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  if (prefix[0] != '\n') {
    rc = gnu_needs_newline_after_prev_preproc(tree, tok, &add_nl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  total_len = (size_t)add_nl + plen + tok->length;
  rc = gnu_malloc(total_len + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (add_nl)
    buf[0] = '\n';
  memcpy(buf + add_nl, prefix, plen);
  if (tok->length > 0)
    memcpy(buf + add_nl + plen, tok->start, tok->length);
  buf[total_len] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled, total_len);
}

/**
 * @brief Appends `suffix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                    const char *suffix) {
  size_t slen = strlen(suffix);
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(tok->length + slen + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(buf, tok->start, tok->length);
  memcpy(buf + tok->length, suffix, slen);
  buf[tok->length + slen] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled,
                                 tok->length + slen);
}

/**
 * @brief Injects SAL `_Printf_format_string_ ` before 1-based parameter
 * `fmt_idx` of the function declaration starting at `decl_idx`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function declaration.
 * @param[in] attr_end End token index of attribute.
 * @param[in] fmt_idx 1-based parameter index of format string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_inject_printf_sal(cdd_cst_tree_t *tree,
                                           size_t decl_idx, size_t attr_end,
                                           int fmt_idx) {
  size_t k;
  size_t param_lp = 0;
  int found_lp = 0;
  if (fmt_idx <= 0)
    return CDD_C_SUCCESS;
  for (k = decl_idx; k < tree->base_tokens->size; k++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[k];
    if (k >= attr_end &&
        (tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_LBRACE)) {
      break;
    }
    if (tk->kind == CDD_TOKEN_IDENTIFIER && k + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_LPAREN &&
        !(tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) &&
        !(tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0)) {
      param_lp = k + 1;
      found_lp = 1;
      break;
    }
  }
  if (!found_lp)
    return CDD_C_SUCCESS;
  {
    int cur_p = 1;
    int pd = 0;
    for (k = param_lp + 1; k < tree->base_tokens->size; k++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[k];
      if (pd == 0 && tk->kind == CDD_TOKEN_RPAREN)
        break;
      if (pd == 0 && cur_p == fmt_idx && tk->length > 0) {
        return gnu_prepend_tok(tree, tk, "_Printf_format_string_ ");
      }
      if (tk->kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tk->kind == CDD_TOKEN_RPAREN)
        pd--;
      else if (pd == 0 && tk->kind == CDD_TOKEN_COMMA)
        cur_p++;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends MSVC `.CRT$XCU` initializer registration after a `constructor`
 * or `destructor` function declaration/definition.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function.
 * @param[in] attr_end End token index of `__attribute__((...))`.
 * @param[in] is_dtor Non-zero for `destructor`, 0 for `constructor`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_emit_msvc_crt_xcu(cdd_cst_tree_t *tree,
                                           size_t decl_idx, size_t attr_end,
                                           int is_dtor) {
  char fn_name[128];
  size_t k;
  size_t end_tok = 0;
  int bd = 0;
  int saw_body = 0;
  char reg_buf[1024];
  fn_name[0] = '\0';

  for (k = decl_idx; k < tree->base_tokens->size; k++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[k];
    if (fn_name[0] == '\0' && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_LPAREN &&
        !(tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) &&
        !(tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0)) {
      size_t nl =
          tk->length < sizeof(fn_name) - 1 ? tk->length : sizeof(fn_name) - 1;
      memcpy(fn_name, tk->start, nl);
      fn_name[nl] = '\0';
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      bd++;
      saw_body = 1;
    } else if (tk->kind == CDD_TOKEN_RBRACE) {
      bd--;
      if (saw_body && bd == 0) {
        end_tok = k;
        break;
      }
    } else if (!saw_body && k >= attr_end && tk->kind == CDD_TOKEN_SEMICOLON) {
      end_tok = k;
      break;
    }
  }
  if (fn_name[0] == '\0' || end_tok == 0)
    return CDD_C_SUCCESS;

  if (is_dtor) {
    CDD_SNPRINTF(
        reg_buf, sizeof(reg_buf),
        "\nstatic void __cdecl __cdd_dtor_atexit_%s(void) { atexit(%s); }\n"
        "#pragma push_macro(\"read\")\n"
        "#undef read\n"
        "#pragma section(\".CRT$XCU\", read)\n"
        "#pragma pop_macro(\"read\")\n"
        "__declspec(allocate(\".CRT$XCU\")) static void (__cdecl "
        "*__cdd_dtor_%s)(void) = __cdd_dtor_atexit_%s;\n",
        fn_name, fn_name, fn_name, fn_name);
  } else {
    CDD_SNPRINTF(reg_buf, sizeof(reg_buf),
                 "\n#pragma push_macro(\"read\")\n"
                 "#undef read\n"
                 "#pragma section(\".CRT$XCU\", read)\n"
                 "#pragma pop_macro(\"read\")\n"
                 "__declspec(allocate(\".CRT$XCU\")) static void (__cdecl "
                 "*__cdd_ctor_%s)(void) = %s;\n",
                 fn_name, fn_name);
  }
  return gnu_append_tok(tree, &tree->base_tokens->tokens[end_tok], reg_buf);
}

/**
 * @brief Rewrites unescaped GNU `\e` escape sequences to octal `\033` inside a
 * string or character literal token.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok String or char token.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_lower_esc_e_token(cdd_cst_tree_t *tree,
                                           cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t j;
  size_t count = 0;
  int esc = 0;

  for (j = 0; j < len; j++) {
    if (esc) {
      if (s[j] == 'e')
        count++;
      esc = 0;
    } else if (s[j] == '\\') {
      esc = 1;
    }
  }
  if (count == 0)
    return CDD_C_SUCCESS;

  {
    size_t cap = len + count * 3 + 1;
    char *buf = NULL;
    char *w;
    const char *pooled = NULL;
    cdd_c_error_t rc;
    rc = gnu_malloc(cap, (void **)&buf);
    if (rc != CDD_C_SUCCESS)
      return rc;
    w = buf;
    esc = 0;
    for (j = 0; j < len; j++) {
      if (esc) {
        if (s[j] == 'e') {
          *w++ = '0';
          *w++ = '3';
          *w++ = '3';
        } else {
          *w++ = s[j];
        }
        esc = 0;
      } else if (s[j] == '\\') {
        *w++ = '\\';
        esc = 1;
      } else {
        *w++ = s[j];
      }
    }
    *w = '\0';
    rc = cdd_pool_string_safe(tree, buf, &pooled);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(buf);
      return rc;
    }
    C_CDD_FREE(buf);
    return replace_token_with_text(tree, tok, tok->kind, pooled,
                                   (size_t)(w - buf));
  }
}

/**
 * @brief Classifies whether an integer literal string fits in 64 bits or
 * overflows 64 bits (`CDD_C_ERROR_PARSE`) while percolating fault injection.
 *
 * @param[in] str Cleaned integer literal string.
 * @param[out] out_fits_64 Set to 1 if `parse_numeric_literal` succeeded.
 * @param[out] out_exceeds_64 Set to 1 if `parse_numeric_literal` overflowed.
 * @return CDD_C_SUCCESS on classification, or error code on fault injection.
 */
static cdd_c_error_t gnu_classify_num_literal(const char *str, int *out_fits_64,
                                              int *out_exceeds_64) {
  struct NumericValue nv;
  cdd_c_error_t rc;
  *out_fits_64 = 0;
  *out_exceeds_64 = 0;
  rc = parse_numeric_literal(str, &nv);
  if (rc == CDD_C_SUCCESS) {
    *out_fits_64 = 1;
    return rc;
  }
  if (rc == CDD_C_ERROR_PARSE) {
    *out_exceeds_64 = 1;
    return CDD_C_SUCCESS;
  }
  return rc;
}

/**
 * @brief Parsed function-like `#define` specification for strict C89 expansion.
 */
struct gnu_c89_macro_def_t {
  char name[64];       /**< Macro identifier */
  char params[16][48]; /**< Fixed parameter names */
  size_t num_params;   /**< Count of fixed parameters */
  int is_variadic;     /**< 1 if parameter list has `...` */
  int has_comma_paste; /**< 1 if body uses `, ##` comma elision */
  char *body;          /**< Heap-allocated cleaned replacement body */
};

/**
 * @brief Splices backslash-newlines and strips comments from raw `#define` text
 * while preserving string and character literals.
 *
 * @param[in] raw Raw `#define` bytes.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_clean Receives heap-allocated cleaned string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_clean_define_text(const uint8_t *raw, size_t len,
                                           char **out_clean) {
  char *buf = NULL;
  size_t r = 0;
  size_t w = 0;
  cdd_c_error_t rc;
  rc = gnu_malloc(len + 2, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (r < len) {
    if (raw[r] == '\\' && r + 1 < len &&
        (raw[r + 1] == '\n' || raw[r + 1] == '\r')) {
      r++;
      if (raw[r] == '\r' && r + 1 < len && raw[r + 1] == '\n')
        r++;
      r++;
      if (w > 0 && buf[w - 1] != ' ' && buf[w - 1] != '\t')
        buf[w++] = ' ';
      continue;
    }
    if (raw[r] == '"' || raw[r] == '\'') {
      uint8_t q = raw[r];
      buf[w++] = (char)raw[r++];
      while (r < len) {
        if (raw[r] == '\\' && r + 1 < len) {
          if (raw[r + 1] == '\n' || raw[r + 1] == '\r') {
            r++;
            if (raw[r] == '\r' && r + 1 < len && raw[r + 1] == '\n')
              r++;
            r++;
            continue;
          }
          buf[w++] = (char)raw[r++];
          buf[w++] = (char)raw[r++];
          continue;
        }
        buf[w++] = (char)raw[r];
        if (raw[r++] == q)
          break;
      }
      continue;
    }
    if (raw[r] == '/' && r + 1 < len && raw[r + 1] == '*') {
      r += 2;
      while (r + 1 < len && !(raw[r] == '*' && raw[r + 1] == '/'))
        r++;
      if (r + 1 < len)
        r += 2;
      if (w > 0 && buf[w - 1] != ' ')
        buf[w++] = ' ';
      continue;
    }
    if (raw[r] == '/' && r + 1 < len && raw[r + 1] == '/') {
      r += 2;
      while (r < len && raw[r] != '\n' && raw[r] != '\r')
        r++;
      continue;
    }
    buf[w++] = (char)raw[r++];
  }
  while (w > 0 && (buf[w - 1] == ' ' || buf[w - 1] == '\t' ||
                   buf[w - 1] == '\n' || buf[w - 1] == '\r')) {
    w--;
  }
  buf[w] = '\0';
  *out_clean = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `toks[id_idx]` (`NAME ( ... )` ending at `rp_idx`) is a
 * function prototype or function definition declarator rather than a macro
 * call.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total base token count.
 * @param[in] id_idx Macro identifier token index.
 * @param[in] rp_idx Matching `)` token index.
 * @param[out] out_is_decl Set to 1 if `id_idx` is a function declarator.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_is_fn_declarator_site(const cdd_token_t *toks,
                                               size_t total, size_t id_idx,
                                               size_t rp_idx,
                                               int *out_is_decl) {
  size_t nx = rp_idx + 1;
  size_t bk;
  int saw_ret_type = 0;
  cdd_c_error_t rc;
  *out_is_decl = 0;

  while (nx < total) {
    if (toks[nx].length != 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(&toks[nx], &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pp)
        break;
    }
    nx++;
  }
  if (nx >= total || (toks[nx].kind != CDD_TOKEN_SEMICOLON &&
                      toks[nx].kind != CDD_TOKEN_LBRACE)) {
    return CDD_C_SUCCESS;
  }

  /* Inspect tokens before `id_idx` for a declaration return type */
  bk = id_idx;
  while (bk > 0) {
    const cdd_token_t *bt;
    int is_tkw = 0;
    int is_pp = 0;
    bk--;
    bt = &toks[bk];
    if (bt->length == 0)
      continue;
    rc = gnu_is_preproc_tok(bt, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;
    if (bt->kind == CDD_TOKEN_SEMICOLON || bt->kind == CDD_TOKEN_LBRACE ||
        bt->kind == CDD_TOKEN_RBRACE) {
      break;
    }
    if (bt->kind == CDD_TOKEN_STAR)
      continue;
    rc = gnu_is_type_kw_tok(bt, &is_tkw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_tkw) {
      saw_ret_type = 1;
      continue;
    }
    if (bt->kind == CDD_TOKEN_IDENTIFIER) {
      saw_ret_type = 1;
      continue;
    }
    return CDD_C_SUCCESS;
  }

  if (!saw_ret_type)
    return CDD_C_SUCCESS;
  if (toks[nx].kind == CDD_TOKEN_LBRACE) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Followed by `;`: verify `( ... )` looks like a parameter declaration list
     rather than a binary expression `a * MACRO(x)` */
  {
    size_t pk;
    int pd = 0;
    size_t seg_toks = 0;
    int seg_has_tkw = 0;
    size_t total_ptoks = 0;
    const cdd_token_t *first_ptok = NULL;
    for (pk = id_idx + 2; pk < rp_idx; pk++) {
      const cdd_token_t *pt = &toks[pk];
      int is_tkw = 0;
      if (pt->kind == CDD_TOKEN_LPAREN) {
        pd++;
        continue;
      }
      if (pt->kind == CDD_TOKEN_RPAREN) {
        pd--;
        continue;
      }
      if (pd > 0)
        continue;
      if (pt->kind == CDD_TOKEN_STRING || pt->kind == CDD_TOKEN_CHAR ||
          pt->kind == CDD_TOKEN_NUMBER || pt->kind == CDD_TOKEN_PLUS ||
          pt->kind == CDD_TOKEN_MINUS || pt->kind == CDD_TOKEN_SLASH ||
          pt->kind == CDD_TOKEN_ASSIGN) {
        return CDD_C_SUCCESS;
      }
      if (pt->kind == CDD_TOKEN_COMMA) {
        if (!(seg_has_tkw || seg_toks >= 2))
          return CDD_C_SUCCESS;
        seg_toks = 0;
        seg_has_tkw = 0;
        continue;
      }
      if (!first_ptok)
        first_ptok = pt;
      total_ptoks++;
      seg_toks++;
      rc = gnu_is_type_kw_tok(pt, &is_tkw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tkw)
        seg_has_tkw = 1;
    }
    if (total_ptoks == 0) {
      *out_is_decl = 1;
    } else if (total_ptoks == 1) {
      int is_tkw = 0;
      rc = gnu_is_type_kw_tok(first_ptok, &is_tkw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tkw)
        *out_is_decl = 1;
    } else if (seg_has_tkw || seg_toks >= 2) {
      *out_is_decl = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves a parameter or `__VA_ARGS__` identifier of length `id_len`
 * against `def`, storing its argument string in `*out_val` and setting
 * `*out_matched` to 1 on match.
 *
 * @param[in] def Macro definition.
 * @param[in] id Identifier bytes.
 * @param[in] id_len Identifier length.
 * @param[in] args Fixed argument values.
 * @param[in] num_args Number of arguments passed at call site.
 * @param[in] vargs Variadic argument tail string.
 * @param[out] out_val Receives resolved replacement string on match.
 * @param[out] out_matched Receives 1 if `id` matched a parameter or
 * `__VA_ARGS__`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
gnu_lookup_c89_macro_param(const struct gnu_c89_macro_def_t *def,
                           const char *id, size_t id_len, char (*args)[4096],
                           size_t num_args, const char *vargs,
                           const char **out_val, int *out_matched) {
  size_t pi;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = NULL;
  *out_matched = 0;
  if (def->is_variadic && id_len == 11 && memcmp(id, "__VA_ARGS__", 11) == 0) {
    *out_val = vargs;
    *out_matched = 1;
    return CDD_C_SUCCESS;
  }
  for (pi = 0; pi < def->num_params; pi++) {
    if (strlen(def->params[pi]) == id_len &&
        memcmp(def->params[pi], id, id_len) == 0) {
      *out_val = (pi < num_args) ? args[pi] : "";
      *out_matched = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Substitutes fixed parameters, `__VA_ARGS__`, `, ##` comma elision,
 * `##` token pasting, and `#param` stringification into `def->body`.
 *
 * @param[in] def Parsed macro definition.
 * @param[in] args Fixed argument strings.
 * @param[in] num_args Number of arguments provided.
 * @param[in] vargs Variadic argument string.
 * @param[out] out_exp Receives heap-allocated expanded macro text.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_sub_c89_macro_body(const struct gnu_c89_macro_def_t *def,
                       char (*args)[4096], size_t num_args, const char *vargs,
                       char **out_exp) {
  const char *b = def->body;
  size_t blen = strlen(b);
  size_t cap = blen * 2 + strlen(vargs) * 2 + 1024;
  char *out = NULL;
  size_t r = 0;
  size_t w = 0;
  size_t pi;
  cdd_c_error_t rc;

  for (pi = 0; pi < num_args && pi < 16; pi++) {
    cap += strlen(args[pi]) * 3 + 16;
  }
  rc = gnu_malloc(cap, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (b[r] != '\0' && w + 8 < cap) {
    /* Preserve string and char literals verbatim */
    if (b[r] == '"' || b[r] == '\'') {
      char q = b[r];
      out[w++] = b[r++];
      while (b[r] != '\0' && w + 4 < cap) {
        if (b[r] == '\\' && b[r + 1] != '\0') {
          out[w++] = b[r++];
          out[w++] = b[r++];
          continue;
        }
        out[w++] = b[r];
        if (b[r++] == q)
          break;
      }
      continue;
    }

    /* `, ## param` / `, ## __VA_ARGS__` / `, __VA_ARGS__` comma elision */
    if (b[r] == ',') {
      size_t look = r + 1;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      if (b[look] == '#' && b[look + 1] == '#') {
        size_t id_s;
        const char *pval = NULL;
        int matched_p = 0;
        look += 2;
        while (b[look] == ' ' || b[look] == '\t')
          look++;
        id_s = look;
        while (isalnum((unsigned char)b[look]) || b[look] == '_')
          look++;
        if (look > id_s) {
          rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                          num_args, vargs, &pval, &matched_p);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(out);
            return rc;
          }
        }
        if (matched_p) {
          if (pval[0] != '\0') {
            size_t pl = strlen(pval);
            if (w + 2 + pl < cap) {
              out[w++] = ',';
              out[w++] = ' ';
              memcpy(out + w, pval, pl);
              w += pl;
            }
          }
          r = look;
          continue;
        }
      } else if (def->is_variadic &&
                 strncmp(b + look, "__VA_ARGS__", 11) == 0 &&
                 !isalnum((unsigned char)b[look + 11]) && b[look + 11] != '_') {
        if (vargs[0] != '\0') {
          size_t vl = strlen(vargs);
          if (w + 2 + vl < cap) {
            out[w++] = ',';
            out[w++] = ' ';
            memcpy(out + w, vargs, vl);
            w += vl;
          }
        }
        r = look + 11;
        continue;
      }
    }

    /* Standalone `##` paste operator with non-identifier LHS */
    if (b[r] == '#' && b[r + 1] == '#') {
      size_t look = r + 2;
      size_t id_s;
      const char *pval = NULL;
      while (w > 0 && (out[w - 1] == ' ' || out[w - 1] == '\t'))
        w--;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      id_s = look;
      while (isalnum((unsigned char)b[look]) || b[look] == '_')
        look++;
      if (look > id_s) {
        int matched_p = 0;
        rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                        num_args, vargs, &pval, &matched_p);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (matched_p) {
          size_t pl = strlen(pval);
          if (w + pl < cap) {
            memcpy(out + w, pval, pl);
            w += pl;
          }
        } else if (w + (look - id_s) < cap) {
          memcpy(out + w, b + id_s, look - id_s);
          w += (look - id_s);
        }
        r = look;
      } else {
        r += 2;
      }
      continue;
    }

    /* `#param` stringification */
    if (b[r] == '#') {
      size_t look = r + 1;
      size_t id_s;
      const char *pval = NULL;
      int matched_p = 0;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      id_s = look;
      while (isalnum((unsigned char)b[look]) || b[look] == '_')
        look++;
      if (look > id_s) {
        rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                        num_args, vargs, &pval, &matched_p);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
      }
      if (matched_p) {
        size_t si;
        out[w++] = '"';
        for (si = 0; pval[si] != '\0' && w + 4 < cap; si++) {
          if (pval[si] == '"' || pval[si] == '\\')
            out[w++] = '\\';
          out[w++] = pval[si];
        }
        out[w++] = '"';
        r = look;
        continue;
      }
    }

    /* Identifier / parameter / `LHS ## RHS` paste chain */
    if (isalpha((unsigned char)b[r]) || b[r] == '_') {
      size_t id_s = r;
      size_t peek;
      const char *pval = NULL;
      int matched_id = 0;
      while (isalnum((unsigned char)b[r]) || b[r] == '_')
        r++;
      peek = r;
      while (b[peek] == ' ' || b[peek] == '\t')
        peek++;
      if (b[peek] == '#' && b[peek + 1] == '#') {
        int matched_lhs = 0;
        rc = gnu_lookup_c89_macro_param(def, b + id_s, r - id_s, args, num_args,
                                        vargs, &pval, &matched_lhs);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (matched_lhs) {
          size_t pl = strlen(pval);
          if (w + pl < cap) {
            memcpy(out + w, pval, pl);
            w += pl;
          }
        } else if (w + (r - id_s) < cap) {
          memcpy(out + w, b + id_s, r - id_s);
          w += (r - id_s);
        }
        while (b[peek] == '#' && b[peek + 1] == '#') {
          size_t rhs_s;
          const char *rval = NULL;
          peek += 2;
          while (b[peek] == ' ' || b[peek] == '\t')
            peek++;
          rhs_s = peek;
          while (isalnum((unsigned char)b[peek]) || b[peek] == '_')
            peek++;
          if (peek > rhs_s) {
            int matched_rhs = 0;
            rc = gnu_lookup_c89_macro_param(def, b + rhs_s, peek - rhs_s, args,
                                            num_args, vargs, &rval,
                                            &matched_rhs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(out);
              return rc;
            }
            if (matched_rhs) {
              size_t rl = strlen(rval);
              if (w + rl < cap) {
                memcpy(out + w, rval, rl);
                w += rl;
              }
            } else if (w + (peek - rhs_s) < cap) {
              memcpy(out + w, b + rhs_s, peek - rhs_s);
              w += (peek - rhs_s);
            }
          }
          r = peek;
          while (b[peek] == ' ' || b[peek] == '\t')
            peek++;
        }
        continue;
      }

      rc = gnu_lookup_c89_macro_param(def, b + id_s, r - id_s, args, num_args,
                                      vargs, &pval, &matched_id);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out);
        return rc;
      }
      if (matched_id) {
        size_t pl = strlen(pval);
        if (w + pl < cap) {
          memcpy(out + w, pval, pl);
          w += pl;
        }
      } else if (w + (r - id_s) < cap) {
        memcpy(out + w, b + id_s, r - id_s);
        w += (r - id_s);
      }
      continue;
    }

    out[w++] = b[r++];
  }
  out[w] = '\0';
  *out_exp = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `body` contains unbalanced `{`/`}` or `(`/`)` delimiters
 * outside string and character literals.
 *
 * @param[in] body Cleaned macro replacement body string.
 * @param[out] out_unbal Receives 1 if braces or parentheses are unbalanced,
 * else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_macro_body_has_unbalanced_delims(const char *body,
                                                          int *out_unbal) {
  size_t k = 0;
  int bd = 0;
  int pd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (body[k] != '\0') {
    char c = body[k];
    if (c == '"' || c == '\'') {
      char q = c;
      k++;
      while (body[k] != '\0') {
        if (body[k] == '\\' && body[k + 1] != '\0') {
          k += 2;
          continue;
        }
        if (body[k++] == q)
          break;
      }
      continue;
    }
    if (c == '{') {
      bd++;
    } else if (c == '}') {
      bd--;
      if (bd < 0) {
        *out_unbal = 1;
        return CDD_C_SUCCESS;
      }
    } else if (c == '(') {
      pd++;
    } else if (c == ')') {
      pd--;
      if (pd < 0) {
        *out_unbal = 1;
        return CDD_C_SUCCESS;
      }
    }
    k++;
  }
  *out_unbal = (bd != 0 || pd != 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if another `#define` directive in `toks` defines `name`.
 *
 * @param[in] toks Token list for the translation unit.
 * @param[in] self_idx Token index of the current `#define`.
 * @param[in] name Macro identifier to look for.
 * @param[out] out_has Receives 1 if another `#define` defines `name`, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_has_other_define_of_name(const cdd_token_list_t *toks,
                                                  size_t self_idx,
                                                  const char *name,
                                                  int *out_has) {
  size_t nl = strlen(name);
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < toks->size; k++) {
    const cdd_token_t *t = &toks->tokens[k];
    const char *p;
    size_t len;
    size_t pos = 1;
    if (k == self_idx || t->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;
    p = (const char *)t->start;
    len = t->length;
    while (p[pos] == ' ' || p[pos] == '\t')
      pos++;
    pos += 6;
    while (pos < len && (p[pos] == ' ' || p[pos] == '\t'))
      pos++;
    if (pos + nl <= len && memcmp(p + pos, name, nl) == 0 &&
        (pos + nl == len ||
         (!isalnum((unsigned char)p[pos + nl]) && p[pos + nl] != '_'))) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  *out_has = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands function-like macro call sites for strict ISO C89 / OpenWatcom
 * without pointer subtraction, supporting multi-argument macros, `##` token
 * pasting, declarator protection, and CST re-synchronization.
 *
 * @param[in,out] tree CST tree.
 * @param[out] out_did_expand Set to 1 if any macro call site was expanded.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_expand_c89_macros(cdd_cst_tree_t *tree,
                                           int *out_did_expand) {
  size_t i;
  int pp_depth = 0;
  cdd_c_error_t rc;
  *out_did_expand = 0;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *dt = &tree->base_tokens->tokens[i];
    char *clean = NULL;
    struct gnu_c89_macro_def_t def;
    size_t p_i = 0;
    size_t dlen;
    size_t ms;
    int valid_params = 1;

    if (dt->kind == CDD_TOKEN_PREPROC_IFDEF ||
        dt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_depth++;
      continue;
    }
    if (dt->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_depth > 0)
        pp_depth--;
      continue;
    }
    if (dt->kind != CDD_TOKEN_PREPROC_DEFINE || dt->length == 0)
      continue;
    rc = gnu_clean_define_text(dt->start, dt->length, &clean);
    if (rc != CDD_C_SUCCESS)
      return rc;
    dlen = strlen(clean);
    memset(&def, 0, sizeof(def));

    while (p_i < dlen && clean[p_i] != ' ' && clean[p_i] != '\t')
      p_i++;
    while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
      p_i++;
    ms = p_i;
    while (p_i < dlen &&
           (isalnum((unsigned char)clean[p_i]) || clean[p_i] == '_'))
      p_i++;
    if (!(p_i > ms && p_i - ms < sizeof(def.name) && p_i < dlen &&
          clean[p_i] == '(')) {
      C_CDD_FREE(clean);
      continue;
    }
    memcpy(def.name, clean + ms, p_i - ms);
    def.name[p_i - ms] = '\0';
    p_i++;

    while (p_i < dlen && clean[p_i] != ')') {
      size_t ps;
      while (clean[p_i] == ' ' || clean[p_i] == '\t')
        p_i++;
      if (clean[p_i] == ')')
        break;
      if (p_i + 3 <= dlen && memcmp(clean + p_i, "...", 3) == 0) {
        def.is_variadic = 1;
        p_i += 3;
        while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
          p_i++;
        break;
      }
      ps = p_i;
      while (p_i < dlen &&
             (isalnum((unsigned char)clean[p_i]) || clean[p_i] == '_'))
        p_i++;
      if (p_i == ps || def.num_params >= 16 ||
          (p_i - ps) >= sizeof(def.params[0])) {
        valid_params = 0;
        break;
      }
      memcpy(def.params[def.num_params], clean + ps, p_i - ps);
      def.params[def.num_params][p_i - ps] = '\0';
      def.num_params++;
      while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
        p_i++;
      if (p_i < dlen && clean[p_i] == ',') {
        p_i++;
      } else if (p_i < dlen && clean[p_i] != ')') {
        valid_params = 0;
        break;
      }
    }

    if (!valid_params || p_i >= dlen || clean[p_i] != ')') {
      C_CDD_FREE(clean);
      continue;
    }
    p_i++;
    while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
      p_i++;
    {
      int unbal_body = 0;
      int has_other_def = 0;
      def.body = clean + p_i;
      rc = gnu_macro_body_has_unbalanced_delims(def.body, &unbal_body);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      if (unbal_body) {
        C_CDD_FREE(clean);
        continue;
      }
      if (strstr(def.body, "##") != NULL) {
        const char *cp = strchr(def.body, ',');
        while (cp != NULL) {
          const char *q = cp + 1;
          while (*q == ' ' || *q == '\t')
            q++;
          if (q[0] == '#' && q[1] == '#') {
            def.has_comma_paste = 1;
            break;
          }
          cp = strchr(cp + 1, ',');
        }
      }

      rc = gnu_has_other_define_of_name(tree->base_tokens, i, def.name,
                                        &has_other_def);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      if (pp_depth > 0 && ((!def.is_variadic && !def.has_comma_paste &&
                            strchr(def.body, '{') == NULL) ||
                           has_other_def)) {
        C_CDD_FREE(clean);
        continue;
      }
    }

    if (def.body[0] != '\0' || def.is_variadic) {
      size_t ci;
      size_t mnl = strlen(def.name);
      int call_bd = 0;
      for (ci = 0; ci <= i; ci++) {
        if (tree->base_tokens->tokens[ci].kind == CDD_TOKEN_LBRACE)
          call_bd++;
        else if (tree->base_tokens->tokens[ci].kind == CDD_TOKEN_RBRACE &&
                 call_bd > 0)
          call_bd--;
      }
      for (ci = i + 1; ci + 1 < tree->base_tokens->size; ci++) {
        cdd_token_t *ct = &tree->base_tokens->tokens[ci];
        size_t lp_idx;
        int is_pp = 0;
        if (ct->kind == CDD_TOKEN_LBRACE) {
          call_bd++;
          continue;
        }
        if (ct->kind == CDD_TOKEN_RBRACE) {
          if (call_bd > 0)
            call_bd--;
          continue;
        }
        rc = gnu_is_preproc_tok(ct, &is_pp);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(clean);
          return rc;
        }
        if (is_pp) {
          const char *up = (const char *)ct->start;
          size_t ul = ct->length;
          size_t ui = 0;
          if (ui < ul && up[ui] == '#')
            ui++;
          while (ui < ul && (up[ui] == ' ' || up[ui] == '\t'))
            ui++;
          if (ui + 5 < ul && memcmp(up + ui, "undef", 5) == 0 &&
              (up[ui + 5] == ' ' || up[ui + 5] == '\t')) {
            ui += 5;
            while (ui < ul && (up[ui] == ' ' || up[ui] == '\t'))
              ui++;
            if (ui + mnl <= ul && memcmp(up + ui, def.name, mnl) == 0 &&
                (ui + mnl == ul || (!isalnum((unsigned char)up[ui + mnl]) &&
                                    up[ui + mnl] != '_'))) {
              break;
            }
          }
        }
        if (ct->kind != CDD_TOKEN_IDENTIFIER || ct->length != mnl ||
            memcmp(ct->start, def.name, mnl) != 0) {
          continue;
        }
        lp_idx = ci + 1;
        if (tree->base_tokens->tokens[lp_idx].kind != CDD_TOKEN_LPAREN) {
          continue;
        }

        {
          size_t rp = 0;
          int pd = 0;
          int bd = 0;
          int kd = 0;
          size_t ak;
          size_t arg_starts[17];
          size_t arg_ends[17];
          size_t num_args = 0;
          size_t cur_s = lp_idx + 1;
          int has_tok_in_call = 0;
          int is_decl = 0;

          for (ak = lp_idx; ak < tree->base_tokens->size; ak++) {
            const cdd_token_t *atk = &tree->base_tokens->tokens[ak];
            if (atk->length == 0)
              continue;
            if (ak > lp_idx && !(pd == 1 && bd == 0 && kd == 0 &&
                                 atk->kind == CDD_TOKEN_RPAREN)) {
              has_tok_in_call = 1;
            }
            if (atk->kind == CDD_TOKEN_LPAREN) {
              pd++;
            } else if (atk->kind == CDD_TOKEN_RPAREN) {
              pd--;
              if (pd == 0) {
                rp = ak;
                break;
              }
            } else if (atk->kind == CDD_TOKEN_LBRACE) {
              bd++;
            } else if (atk->kind == CDD_TOKEN_RBRACE) {
              if (bd > 0)
                bd--;
            } else if (atk->kind == CDD_TOKEN_LBRACKET) {
              kd++;
            } else if (atk->kind == CDD_TOKEN_RBRACKET) {
              if (kd > 0)
                kd--;
            } else if (pd == 1 && bd == 0 && kd == 0 &&
                       atk->kind == CDD_TOKEN_COMMA) {
              if (def.is_variadic && num_args == def.num_params) {
                /* Keep remaining commas inside variadic tail */
              } else if (def.has_comma_paste && !def.is_variadic &&
                         def.num_params > 0 && num_args + 1 == def.num_params) {
                /* Keep remaining commas inside trailing comma-paste param */
              } else if (num_args < 16) {
                arg_starts[num_args] = cur_s;
                arg_ends[num_args] = ak;
                num_args++;
                cur_s = ak + 1;
              } else {
                num_args++;
              }
            }
          }

          if (rp <= lp_idx)
            continue;

          rc = gnu_is_fn_declarator_site(tree->base_tokens->tokens,
                                         tree->base_tokens->size, ci, rp,
                                         &is_decl);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(clean);
            return rc;
          }
          if (is_decl) {
            ci = rp;
            continue;
          }

          if (has_tok_in_call) {
            if (num_args < 17) {
              arg_starts[num_args] = cur_s;
              arg_ends[num_args] = rp;
            }
            num_args++;
          }

          /* Arity check */
          if (!def.is_variadic && !def.has_comma_paste) {
            if (def.num_params == 0) {
              if (num_args != 0)
                continue;
            } else if (!(num_args == def.num_params ||
                         (def.num_params == 1 && num_args == 0))) {
              continue;
            }
          } else if (def.has_comma_paste && !def.is_variadic) {
            if (def.num_params > 0 && num_args + 1 < def.num_params)
              continue;
          } else {
            if (def.num_params > 0 && num_args < def.num_params)
              continue;
          }

          {
            char(*args)[4096] = NULL;
            char *vargs = NULL;
            char *exp_str = NULL;
            const char *pooled_exp = NULL;
            size_t pi_a;
            size_t wipe_c;

            rc = gnu_malloc(16u * 4096u, (void **)&args);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(clean);
              return rc;
            }
            rc = gnu_malloc(8192u, (void **)&vargs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(args);
              C_CDD_FREE(clean);
              return rc;
            }
            memset(args, 0, 16u * 4096u);
            vargs[0] = '\0';

            for (pi_a = 0; pi_a < def.num_params && pi_a < num_args; pi_a++) {
              if (arg_ends[pi_a] > arg_starts[pi_a]) {
                rc = gnu_tokens_to_str(
                    &tree->base_tokens->tokens[arg_starts[pi_a]],
                    arg_ends[pi_a] - arg_starts[pi_a], args[pi_a],
                    sizeof(args[pi_a]));
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vargs);
                  C_CDD_FREE(args);
                  C_CDD_FREE(clean);
                  return rc;
                }
              }
            }
            if (def.is_variadic && num_args > def.num_params &&
                arg_ends[def.num_params] > arg_starts[def.num_params]) {
              rc = gnu_tokens_to_str(
                  &tree->base_tokens->tokens[arg_starts[def.num_params]],
                  arg_ends[def.num_params] - arg_starts[def.num_params], vargs,
                  8192u);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(vargs);
                C_CDD_FREE(args);
                C_CDD_FREE(clean);
                return rc;
              }
            }

            rc = gnu_sub_c89_macro_body(&def, args, num_args, vargs, &exp_str);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(vargs);
              C_CDD_FREE(args);
              C_CDD_FREE(clean);
              return rc;
            }
            C_CDD_FREE(vargs);
            C_CDD_FREE(args);
            rc = cdd_pool_string_safe(tree, exp_str, &pooled_exp);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_str);
              C_CDD_FREE(clean);
              return rc;
            }
            C_CDD_FREE(exp_str);
            rc = replace_token_with_text(tree, ct, CDD_TOKEN_IDENTIFIER,
                                         pooled_exp, strlen(pooled_exp));
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(clean);
              return rc;
            }
            for (wipe_c = ci + 1; wipe_c <= rp; wipe_c++) {
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[wipe_c],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(clean);
                return rc;
              }
            }
            if (call_bd == 0 && strchr(pooled_exp, '{') != NULL) {
              size_t af_rp = rp + 1;
              if (af_rp < tree->base_tokens->size &&
                  tree->base_tokens->tokens[af_rp].kind !=
                      CDD_TOKEN_SEMICOLON) {
                *out_did_expand = 1;
              }
            }
            ci = rp;
          }
        }
      }
    }
    C_CDD_FREE(clean);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Tracked `noreturn` function entry for TU-wide control-flow hygiene.
 */
struct gnu_nr_fn_t {
  char name[96];       /**< Function identifier */
  int is_void_ret;     /**< 1 if declared with void return type */
  int has_active_attr; /**< 1 if target compiler sees active noreturn */
};

/**
 * @brief Dynamically grown table of tracked `noreturn` functions.
 */
struct gnu_nr_table_t {
  struct gnu_nr_fn_t *items; /**< Heap array of tracked noreturn functions */
  size_t count;              /**< Active entry count */
  size_t cap;                /**< Allocated capacity */
};

/**
 * @brief Appends `s[0..slen)` to `buf[0..cap)` at `*io_w` with an optional
 * leading space (when `sep_sp != 0 && *io_w > 0`), truncating safely at
 * `cap - 1`.
 *
 * @param[in,out] buf Destination character buffer.
 * @param[in] cap Total byte capacity of `buf`.
 * @param[in,out] io_w Current write cursor in `buf`.
 * @param[in] sep_sp Non-zero to insert `' '` when `*io_w > 0`.
 * @param[in] s Source bytes to append.
 * @param[in] slen Number of bytes from `s` to append.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_buf_cat_len(char *buf, size_t cap,
                                                size_t *io_w, int sep_sp,
                                                const char *s, size_t slen) {
  size_t w = *io_w;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sep_sp && w > 0 && w + 1 < cap)
    buf[w++] = ' ';
  if (w + slen >= cap)
    slen = (w + 1 < cap) ? (cap - 1 - w) : 0;
  if (slen > 0) {
    memcpy(buf + w, s, slen);
    w += slen;
  }
  buf[w] = '\0';
  *io_w = w;
  return CDD_C_SUCCESS;
}

/**
 * @brief Registers or updates a `noreturn` function in `tbl`.
 *
 * @param[in,out] tbl Dynamic noreturn symbol table.
 * @param[in] name Function identifier bytes.
 * @param[in] nlen Byte length of `name`.
 * @param[in] is_void_ret Non-zero if return type is `void`.
 * @param[in] has_active_attr Non-zero if active `noreturn` is emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_nr_add(struct gnu_nr_table_t *tbl,
                                           const char *name, size_t nlen,
                                           int is_void_ret,
                                           int has_active_attr) {
  size_t i;
  size_t clen = nlen < sizeof(tbl->items[0].name) - 1
                    ? nlen
                    : sizeof(tbl->items[0].name) - 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < tbl->count; i++) {
    if (strlen(tbl->items[i].name) == clen &&
        memcmp(tbl->items[i].name, name, clen) == 0) {
      if (is_void_ret)
        tbl->items[i].is_void_ret = 1;
      if (has_active_attr)
        tbl->items[i].has_active_attr = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tbl->count == tbl->cap) {
    size_t ncap = (tbl->cap == 0) ? 8u : (tbl->cap * 2u);
    struct gnu_nr_fn_t *narr = (struct gnu_nr_fn_t *)C_CDD_REALLOC(
        tbl->items, ncap * sizeof(struct gnu_nr_fn_t));
    if (!narr)
      return CDD_C_ERROR_MEMORY;
    tbl->items = narr;
    tbl->cap = ncap;
  }
  memcpy(tbl->items[tbl->count].name, name, clen);
  tbl->items[tbl->count].name[clen] = '\0';
  tbl->items[tbl->count].is_void_ret = is_void_ret;
  tbl->items[tbl->count].has_active_attr = has_active_attr;
  tbl->count++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up `name[0..nlen)` in `tbl`.
 *
 * @param[in] tbl Dynamic noreturn symbol table.
 * @param[in] name Function identifier bytes.
 * @param[in] nlen Byte length of `name`.
 * @param[out] out_found Receives 1 if tracked as `noreturn`, 0 otherwise.
 * @param[out] out_active Receives 1 if active `noreturn` attribute is present.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_nr_lookup(const struct gnu_nr_table_t *tbl,
                                              const char *name, size_t nlen,
                                              int *out_found, int *out_active) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  *out_active = 0;
  for (i = 0; i < tbl->count; i++) {
    if (strlen(tbl->items[i].name) == nlen &&
        memcmp(tbl->items[i].name, name, nlen) == 0) {
      *out_found = 1;
      *out_active = tbl->items[i].has_active_attr;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans included header source text for `noreturn` / `_Noreturn` /
 * `__dead2` function declarations and records them in `tbl`.
 *
 * @param[in] src Header text buffer.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] active_void Non-zero if void noreturn is active on target.
 * @param[in] active_nonvoid Non-zero if non-void noreturn is active on target.
 * @param[in,out] tbl Noreturn table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
gnu_scan_hdr_noreturn_text(const char *src, int is_msvc, int active_void,
                           int active_nonvoid, struct gnu_nr_table_t *tbl) {
  static const char *const k_markers[] = {"noreturn", "_Noreturn", "__dead2"};
  size_t mi;
  cdd_c_error_t rc;
  for (mi = 0; mi < sizeof(k_markers) / sizeof(k_markers[0]); mi++) {
    const char *hit = src;
    size_t mlen = strlen(k_markers[mi]);
    while ((hit = strstr(hit, k_markers[mi])) != NULL) {
      const char *stmt_s = hit;
      const char *stmt_e = hit + mlen;
      while (stmt_s > src && stmt_s[-1] != ';' && stmt_s[-1] != '}' &&
             stmt_s[-1] != '{') {
        if (stmt_s[-1] == '\n') {
          const char *ls = stmt_s - 1;
          while (ls > src && ls[-1] != '\n')
            ls--;
          while (*ls == ' ' || *ls == '\t')
            ls++;
          if (*ls == '#')
            break;
        }
        stmt_s--;
      }
      while (*stmt_e != '\0' && *stmt_e != ';' && *stmt_e != '{')
        stmt_e++;
      if (*stmt_e == ';' || *stmt_e == '{') {
        /* Locate `<fn_name> (` outside `__attribute__` / `__declspec` */
        const char *q = stmt_s;
        const char *fn_s = NULL;
        size_t fn_l = 0;
        int saw_void = 0;
        int saw_star = 0;
        int is_td = 0;
        while (q < stmt_e) {
          if (*q == '*') {
            if (fn_s == NULL)
              saw_star = 1;
            q++;
            continue;
          }
          if (isalpha((unsigned char)*q) || *q == '_') {
            const char *ws = q;
            size_t wl;
            const char *nx;
            while (q < stmt_e && (isalnum((unsigned char)*q) || *q == '_'))
              q++;
            wl = (size_t)(q - ws);
            if (wl == 7 && memcmp(ws, "typedef", 7) == 0)
              is_td = 1;
            else if (fn_s == NULL && wl == 4 && memcmp(ws, "void", 4) == 0)
              saw_void = 1;
            nx = q;
            while (nx < stmt_e && isspace((unsigned char)*nx))
              nx++;
            if (*nx == '(') {
              int pd = 1;
              const char *in_p = nx + 1;
              int par_void = 0;
              int par_star = 0;
              q = nx + 1;
              while (q < stmt_e && pd > 0) {
                if (*q == '(')
                  pd++;
                else if (*q == ')')
                  pd--;
                else if (*q == '*')
                  par_star = 1;
                q++;
              }
              if ((wl == 13 && memcmp(ws, "__attribute__", 13) == 0) ||
                  (wl == 11 && memcmp(ws, "__attribute", 11) == 0) ||
                  (wl == 10 && memcmp(ws, "__declspec", 10) == 0)) {
                continue;
              }
              while (in_p + 4 <= q) {
                if (memcmp(in_p, "void", 4) == 0 &&
                    !(in_p > nx + 1 &&
                      (isalnum((unsigned char)in_p[-1]) || in_p[-1] == '_')) &&
                    !(isalnum((unsigned char)in_p[4]) || in_p[4] == '_')) {
                  par_void = 1;
                  break;
                }
                in_p++;
              }
              fn_s = ws;
              fn_l = wl;
              if (par_void && *q != ';') {
                const char *af = q;
                while (af < stmt_e && isspace((unsigned char)*af))
                  af++;
                if (isalpha((unsigned char)*af) || *af == '_' || *af == '*') {
                  saw_void = 1;
                  if (par_star)
                    saw_star = 1;
                }
              }
              continue;
            }
            continue;
          }
          q++;
        }
        if (!is_td && fn_s != NULL) {
          int is_v = (saw_void && !saw_star) ? 1 : 0;
          int act = is_msvc ? (is_v ? active_void : 0)
                            : (is_v ? active_void : active_nonvoid);
          rc = gnu_nr_add(tbl, fn_s, fn_l, is_v, act);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      hit += mlen;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Collects `noreturn` prototypes from headers included by `tree` across
 * `tree->source_dir` and `cfg->include_dirs` (up to 2 hops).
 *
 * @param[in] tree CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] active_void Non-zero if void noreturn is active on target.
 * @param[in] active_nonvoid Non-zero if non-void noreturn is active on target.
 * @param[in,out] tbl Noreturn table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_collect_included_noreturns(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg, int is_msvc,
    int active_void, int active_nonvoid, struct gnu_nr_table_t *tbl) {
  static const char *const k_std_nr[] = {
      "exit",    "_exit",      "_Exit",     "abort",   "quick_exit",
      "longjmp", "siglongjmp", "thrd_exit", "_assert", "__assert_fail"};
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < sizeof(k_std_nr) / sizeof(k_std_nr[0]); i++) {
    rc = gnu_nr_add(tbl, k_std_nr[i], strlen(k_std_nr[i]), 1, 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!tree->source_dir && !(cfg->include_dirs && cfg->num_include_dirs > 0)) {
    return CDD_C_SUCCESS;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    const char *raw;
    size_t p;
    if (tk->kind != CDD_TOKEN_PREPROC_INCLUDE)
      continue;
    raw = (const char *)tk->start;
    for (p = 0; p < tk->length; p++) {
      if (raw[p] == '"' || raw[p] == '<') {
        int is_q = (raw[p] == '"');
        char end_c = is_q ? '"' : '>';
        const char *q2 =
            (const char *)memchr(raw + p + 1, end_c, tk->length - (p + 1));
        if (q2 != NULL && q2 > raw + p + 1) {
          char rel[128];
          size_t rl = (size_t)(q2 - (raw + p + 1));
          size_t use_cur = (is_q && tree->source_dir != NULL) ? 1u : 0u;
          size_t n_inc = cfg->include_dirs ? cfg->num_include_dirs : 0u;
          size_t di;
          if (rl >= sizeof(rel))
            rl = sizeof(rel) - 1;
          memcpy(rel, raw + p + 1, rl);
          rel[rl] = '\0';
          for (di = 0; di < use_cur + n_inc; di++) {
            const char *dp = (use_cur && di == 0)
                                 ? tree->source_dir
                                 : cfg->include_dirs[di - use_cur];
            char *joined = NULL;
            char *hsrc = NULL;
            size_t hsz = 0;
            if (!dp || dp[0] == '\0')
              continue;
            rc = fs_path_join(dp, rel, &joined);
            if (rc != CDD_C_SUCCESS)
              return rc;
#if defined(_MSC_VER)
            if (_access(joined, 0) == 0) {
#else
            if (access(joined, F_OK) == 0) {
#endif
              rc = read_to_file(joined, "rb", &hsrc, &hsz);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(joined);
                return rc;
              }
              C_CDD_FREE(joined);
              rc = gnu_scan_hdr_noreturn_text(hsrc, is_msvc, active_void,
                                              active_nonvoid, tbl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(hsrc);
                return rc;
              }
              C_CDD_FREE(hsrc);
              break;
            }
            C_CDD_FREE(joined);
          }
        }
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes standalone `_Noreturn` tokens (ensuring postfix `_Noreturn`
 * is always moved to leading declaration-specifier position and `C4646` is
 * avoided on non-`void` MSVC functions) and synthesizes guarded fallback
 * `__assume(0);` / `return (T)0;` after terminal calls to tracked `noreturn`
 * functions inside non-`void` callers.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] with_awm Non-zero when `--with-auto-win-msvc` is active.
 * @param[in,out] tbl Tracked `noreturn` function table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_normalize_noreturn_and_callers(
    cdd_cst_tree_t *tree, int is_msvc, int is_iso_c89, int is_iso_c99,
    int with_awm, struct gnu_nr_table_t *tbl) {
  size_t i;
  size_t total = tree->base_tokens->size;
  int active_void = (!is_iso_c89 && (!is_iso_c99 || with_awm)) ? 1 : 0;
  int active_nonvoid =
      (!is_msvc && !is_iso_c89 && (!is_iso_c99 || with_awm)) ? 1 : 0;
  cdd_c_error_t rc;

  /* Pass 1: Normalize standalone `_Noreturn` keyword tokens */
  for (i = 0; i < total; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t decl_idx;
    struct gnu_decl_attr_info_t dinfo;
    const char *lead_str = "";

    if (t->kind != CDD_TOKEN_IDENTIFIER || t->length != 9 ||
        memcmp(t->start, "_Noreturn", 9) != 0) {
      continue;
    }
    decl_idx = i;
    rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_inspect_decl_context(tree->base_tokens->tokens, total, decl_idx,
                                  &dinfo);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (dinfo.is_fn_decl && !dinfo.is_typedef) {
      const cdd_token_t *fnt = &tree->base_tokens->tokens[dinfo.fn_name_idx];
      rc = gnu_nr_add(tbl, (const char *)fnt->start, fnt->length,
                      dinfo.is_void_fn,
                      dinfo.is_void_fn ? active_void : active_nonvoid);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (dinfo.is_typedef) {
      lead_str = "";
    } else if (is_msvc) {
      lead_str =
          (!dinfo.is_fn_decl || dinfo.is_void_fn) ? "__declspec(noreturn)" : "";
    } else if (is_iso_c89) {
      lead_str = "";
    } else if (is_iso_c99) {
      if (with_awm) {
        lead_str = dinfo.is_void_fn
                       ? "\n#if defined(__GNUC__) || defined(__clang__)\n"
                         "__attribute__((__noreturn__))\n"
                         "#elif defined(_MSC_VER)\n__declspec(noreturn)\n"
                         "#elif defined(__STDC_VERSION__) && "
                         "__STDC_VERSION__ >= 201112L\n_Noreturn\n#endif\n"
                       : "\n#if defined(__GNUC__) || defined(__clang__)\n"
                         "__attribute__((__noreturn__))\n"
                         "#elif defined(__STDC_VERSION__) && "
                         "__STDC_VERSION__ >= 201112L\n_Noreturn\n#endif\n";
      } else {
        lead_str = "";
      }
    } else {
      lead_str = "_Noreturn";
    }

    if (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx) {
      /* Postfix `_Noreturn` (`void exraise(int) _Noreturn;`) -> move leading */
      rc = replace_token_with_text(tree, t, t->kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lead_str[0] != '\0') {
        char pbuf[320];
        CDD_SNPRINTF(pbuf, sizeof(pbuf), "%s ", lead_str);
        rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx], pbuf);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (strcmp(lead_str, "_Noreturn") != 0) {
      rc =
          replace_token_with_text(tree, t, t->kind, lead_str, strlen(lead_str));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Pass 2: Synthesize fallback `__assume(0);` / `return (T)0;` after terminal
     calls to tracked `noreturn` functions inside non-`void` callers */
  for (i = 0; i < total; i++) {
    struct gnu_decl_attr_info_t fn_info;
    size_t body_lb;
    size_t body_rb;
    int bd;
    char ret_ty[128];
    int ret_is_agg = 0;
    size_t k;

    if (tree->base_tokens->tokens[i].kind != CDD_TOKEN_LBRACE || i < 3)
      continue;
    /* Check if `{` opens a function definition body */
    {
      size_t decl_s = i;
      rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_inspect_decl_context(tree->base_tokens->tokens, total, decl_s,
                                    &fn_info);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!fn_info.is_fn_decl || !fn_info.has_fn_body || fn_info.end_idx != i) {
        continue;
      }
    }

    body_lb = i;
    bd = 1;
    body_rb = body_lb + 1;
    while (body_rb < total) {
      if (tree->base_tokens->tokens[body_rb].kind == CDD_TOKEN_LBRACE)
        bd++;
      else if (tree->base_tokens->tokens[body_rb].kind == CDD_TOKEN_RBRACE)
        bd--;
      if (bd == 0)
        break;
      body_rb++;
    }
    if (body_rb >= total || fn_info.is_void_fn) {
      i = body_rb;
      continue;
    }

    /* Extract clean return type string of this non-`void` caller */
    {
      static const char *const k_skip_specs[] = {
          "static",   "extern",     "inline",        "STATIC",
          "__inline", "__inline__", "__forceinline", "_Noreturn"};
      size_t rp_w = 0;
      size_t rk;
      ret_ty[0] = '\0';
      for (rk = fn_info.full_decl_idx; rk < fn_info.fn_name_idx; rk++) {
        const cdd_token_t *rtk = &tree->base_tokens->tokens[rk];
        int is_pp = 0;
        int skip_sp = 0;
        size_t si;
        if (rtk->length == 0)
          continue;
        rc = gnu_is_preproc_tok(rtk, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        for (si = 0; si < sizeof(k_skip_specs) / sizeof(k_skip_specs[0]);
             si++) {
          size_t kl = strlen(k_skip_specs[si]);
          if (rtk->length == kl &&
              memcmp(rtk->start, k_skip_specs[si], kl) == 0) {
            skip_sp = 1;
            break;
          }
        }
        if (skip_sp ||
            (rtk->length >= 10 && memcmp(rtk->start, "__declspec", 10) == 0)) {
          if (rtk->length == 10 && rk + 1 < fn_info.fn_name_idx &&
              tree->base_tokens->tokens[rk + 1].kind == CDD_TOKEN_LPAREN) {
            int dpd = 0;
            rk++;
            for (;;) {
              if (tree->base_tokens->tokens[rk].kind == CDD_TOKEN_LPAREN)
                dpd++;
              else if (tree->base_tokens->tokens[rk].kind == CDD_TOKEN_RPAREN) {
                dpd--;
                if (dpd == 0)
                  break;
              }
              rk++;
            }
          }
          continue;
        }
        if ((rtk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (rtk->length == 5 && memcmp(rtk->start, "union", 5) == 0))) {
          ret_is_agg = 1;
        }
        if (rtk->kind == CDD_TOKEN_STAR)
          ret_is_agg = 0;
        rc = gnu_buf_cat_len(ret_ty, sizeof(ret_ty), &rp_w,
                             rtk->kind != CDD_TOKEN_STAR,
                             (const char *)rtk->start, rtk->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (ret_ty[0] == '\0') {
        CDD_SNPRINTF(ret_ty, sizeof(ret_ty), "int");
      }
    }

    for (k = body_lb + 1; k + 2 < body_rb; k++) {
      cdd_token_t *ct = &tree->base_tokens->tokens[k];
      int nr_found = 0;
      int nr_active = 0;
      size_t crp;
      int cpd;
      size_t semi_k;
      size_t prev_k;
      size_t next_k;
      int unbraced_branch = 0;

      if (ct->kind != CDD_TOKEN_IDENTIFIER || ct->length == 0 ||
          tree->base_tokens->tokens[k + 1].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = gnu_nr_lookup(tbl, (const char *)ct->start, ct->length, &nr_found,
                         &nr_active);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!nr_found || nr_active)
        continue;

      /* Verify `ct(args...);` is a standalone call statement */
      prev_k = k;
      for (;;) {
        int is_pp = 0;
        prev_k--;
        if (tree->base_tokens->tokens[prev_k].length == 0)
          continue;
        rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[prev_k], &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_pp)
          break;
      }
      {
        const cdd_token_t *ptk = &tree->base_tokens->tokens[prev_k];
        if (ptk->kind == CDD_TOKEN_RPAREN ||
            ptk->kind == CDD_TOKEN_KEYWORD_ELSE) {
          unbraced_branch = 1;
        } else if (ptk->kind != CDD_TOKEN_SEMICOLON &&
                   ptk->kind != CDD_TOKEN_LBRACE &&
                   ptk->kind != CDD_TOKEN_RBRACE &&
                   ptk->kind != CDD_TOKEN_COLON) {
          continue;
        }
      }

      cpd = 1;
      crp = k + 2;
      while (crp < body_rb) {
        if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_LPAREN)
          cpd++;
        else if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_RPAREN)
          cpd--;
        if (cpd == 0)
          break;
        crp++;
      }
      if (crp + 1 >= body_rb ||
          tree->base_tokens->tokens[crp + 1].kind != CDD_TOKEN_SEMICOLON) {
        continue;
      }
      semi_k = crp + 1;

      next_k = semi_k + 1;
      while (next_k < body_rb) {
        int is_pp = 0;
        if (tree->base_tokens->tokens[next_k].length != 0) {
          rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[next_k], &is_pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_pp)
            break;
        }
        next_k++;
      }
      {
        const cdd_token_t *ntk = &tree->base_tokens->tokens[next_k];
        if (ntk->kind == CDD_TOKEN_KEYWORD_RETURN ||
            (ntk->length == 8 && memcmp(ntk->start, "__assume", 8) == 0)) {
          k = semi_k;
          continue;
        }
        /* Only emit fallback on terminal control-flow exits (`}`, `else`,
           `case`, `default`) so subsequent reachable statements never trigger
           unreachable-code diagnostics */
        if (ntk->kind != CDD_TOKEN_RBRACE &&
            ntk->kind != CDD_TOKEN_KEYWORD_ELSE &&
            !(ntk->length == 4 && memcmp(ntk->start, "case", 4) == 0) &&
            !(ntk->length == 7 && memcmp(ntk->start, "default", 7) == 0)) {
          k = semi_k;
          continue;
        }
      }

      {
        char fb[320];
        const char *pooled_fb = NULL;
        if (is_msvc) {
          CDD_SNPRINTF(fb, sizeof(fb), "; __assume(0);%s",
                       unbraced_branch ? " }" : "");
        } else if (ret_is_agg) {
          CDD_SNPRINTF(fb, sizeof(fb),
                       "; { %s __cdd_nr_z; memset(&__cdd_nr_z, 0, "
                       "sizeof(__cdd_nr_z)); return __cdd_nr_z; }%s",
                       ret_ty, unbraced_branch ? " }" : "");
        } else {
          CDD_SNPRINTF(fb, sizeof(fb), "; return (%s)0;%s", ret_ty,
                       unbraced_branch ? " }" : "");
        }
        if (unbraced_branch) {
          rc = gnu_prepend_tok(tree, ct, "{ ");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = cdd_pool_string_safe(tree, fb, &pooled_fb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[semi_k],
                                     CDD_TOKEN_SEMICOLON, pooled_fb,
                                     strlen(pooled_fb));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      k = semi_k;
    }

    i = body_rb;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a function or global definition of `sym[0..slen)` exists in
 * `tree` outside the attribute prototype ending at `proto_end_idx`.
 *
 * @param[in] tree CST tree.
 * @param[in] sym Symbol identifier bytes.
 * @param[in] slen Byte length of `sym`.
 * @param[in] proto_start_idx Start token index of current prototype.
 * @param[in] proto_end_idx End `;` token index of current prototype.
 * @param[out] out_has_def Receives 1 if defined elsewhere in TU, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_tu_has_symbol_def(
    const cdd_cst_tree_t *tree, const char *sym, size_t slen,
    size_t proto_start_idx, size_t proto_end_idx, int *out_has_def) {
  size_t i;
  int bd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_def = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->kind == CDD_TOKEN_LBRACE) {
      bd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (bd > 0)
        bd--;
      continue;
    }
    if (bd != 0 || (i >= proto_start_idx && i <= proto_end_idx))
      continue;
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == slen &&
        memcmp(t->start, sym, slen) == 0) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size && pd > 0) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          rp++;
        }
        while (rp < tree->base_tokens->size &&
               tree->base_tokens->tokens[rp].length == 0) {
          rp++;
        }
        if (rp < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LBRACE) {
          *out_has_def = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `__attribute__((weak))` and `__attribute__((weak, alias(...)))`
 * across PE/COFF MSVC (`/alternatename:` + `__cdd_weak_default_*` /
 * `__declspec(selectany)` sentinel), `iso-c99`/`iso-c11` (`#if
 * defined(__GNUC__)` guards), and `iso-c89` / `watcom`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing declaration classification.
 * @param[in] decl_idx Declaration start token index.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @param[in] has_weak Non-zero if `weak` was present.
 * @param[in] has_noinline Non-zero if `noinline` was also in the attribute
 * list.
 * @param[in] alias_target Optional `alias("...")` target symbol (`""` if none).
 * @param[in,out] io_emitted_weak_helper Set to 1 once `__cdd_weak_present` is
 * injected in `tree`.
 * @param[out] out_inline_repl Receives inline token replacement string.
 * @param[in] repl_cap Capacity of `out_inline_repl`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_apply_weak_or_alias(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, int is_msvc, int is_iso_c89,
    int has_weak, int has_noinline, const char *alias_target,
    int *io_emitted_weak_helper, char *out_inline_repl, size_t repl_cap) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  cdd_c_error_t rc;

  out_inline_repl[0] = '\0';

  if (!is_msvc) {
    if (!is_iso_c89) {
      if (alias_target[0] != '\0' && has_weak) {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__weak__, __alias__(\"%s\")))\n#endif\n",
                     has_noinline ? "__noinline__, " : "", alias_target);
      } else if (alias_target[0] != '\0') {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__alias__(\"%s\")))\n#endif\n",
                     has_noinline ? "__noinline__, " : "", alias_target);
      } else {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__weak__))\n#endif\n",
                     has_noinline ? "__noinline__, " : "");
      }
    } else {
      CDD_SNPRINTF(out_inline_repl, repl_cap, "/* weak */");
    }
    return CDD_C_SUCCESS;
  }

  /* MSVC PE/COFF lowering */
  if (dinfo->is_fn_decl) {
    char sym[128];
    size_t slen = toks[dinfo->fn_name_idx].length < sizeof(sym) - 1
                      ? toks[dinfo->fn_name_idx].length
                      : sizeof(sym) - 1;
    memcpy(sym, toks[dinfo->fn_name_idx].start, slen);
    sym[slen] = '\0';

    /* Case 1: `alias("target")` (with or without `weak`) */
    if (alias_target[0] != '\0' && !dinfo->has_fn_body &&
        dinfo->end_idx < total) {
      char pragma_b[512];
      size_t tk_i;
      size_t tlen = strlen(alias_target);
      /* Un-staticize TU-local `target` so COFF `/alternatename` resolves it */
      for (tk_i = 0; tk_i + 1 < total; tk_i++) {
        if (toks[tk_i].kind == CDD_TOKEN_IDENTIFIER &&
            toks[tk_i].length == tlen &&
            memcmp(toks[tk_i].start, alias_target, tlen) == 0 &&
            toks[tk_i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t sk = tk_i;
          while (sk > 0) {
            sk--;
            if (toks[sk].kind == CDD_TOKEN_SEMICOLON ||
                toks[sk].kind == CDD_TOKEN_RBRACE ||
                toks[sk].kind == CDD_TOKEN_LBRACE) {
              break;
            }
            if (toks[sk].length == 6 &&
                memcmp(toks[sk].start, "static", 6) == 0) {
              rc = replace_token_with_text(tree, &toks[sk], toks[sk].kind, "",
                                           0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
      CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                   "\n#if defined(_M_IX86)\n"
                   "#pragma comment(linker, \"/alternatename:_%s=_%s\")\n"
                   "#else\n"
                   "#pragma comment(linker, \"/alternatename:%s=%s\")\n"
                   "#endif\n",
                   sym, alias_target, sym, alias_target);
      return gnu_append_tok(tree, &toks[dinfo->end_idx], pragma_b);
    }

    /* Case 2: Weak function definition `Ret sym(Params) { Body }` */
    if (dinfo->has_fn_body) {
      char proto[1024];
      size_t pw = 0;
      size_t pk;
      char def_nm[160];
      const char *pooled_nm = NULL;
      size_t body_rb = dinfo->end_idx + 1;
      int bd = 1;
      char pragma_b[1280];
      int is_main_fn = (strcmp(sym, "main") == 0 || strcmp(sym, "wmain") == 0);

      proto[0] = '\0';
      for (pk = decl_idx; pk <= dinfo->fn_rparen_idx; pk++) {
        const cdd_token_t *pt;
        int is_pp = 0;
        if (pk >= attr_s && pk <= attr_e)
          continue;
        pt = &toks[pk];
        if (pt->length == 0)
          continue;
        rc = gnu_is_preproc_tok(pt, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        if (pt->length == 6 && memcmp(pt->start, "static", 6) == 0)
          continue;
        rc = gnu_buf_cat_len(proto, sizeof(proto), &pw,
                             (pw > 0 && pt->kind != CDD_TOKEN_LPAREN &&
                              pt->kind != CDD_TOKEN_RPAREN &&
                              pt->kind != CDD_TOKEN_COMMA &&
                              proto[pw - 1] != '(' && proto[pw - 1] != '*'),
                             (const char *)pt->start, pt->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      CDD_SNPRINTF(pragma_b, sizeof(pragma_b), "%s;%s\n", proto,
                   is_main_fn
                       ? "\n#pragma comment(linker, \"/SUBSYSTEM:CONSOLE\")"
                       : "");
      rc = gnu_prepend_tok(tree, &toks[decl_idx], pragma_b);
      if (rc != CDD_C_SUCCESS)
        return rc;

      CDD_SNPRINTF(def_nm, sizeof(def_nm), "__cdd_weak_default_%s", sym);
      rc = cdd_pool_string_safe(tree, def_nm, &pooled_nm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &toks[dinfo->fn_name_idx],
                                   CDD_TOKEN_IDENTIFIER, pooled_nm,
                                   strlen(pooled_nm));
      if (rc != CDD_C_SUCCESS)
        return rc;

      while (body_rb < total) {
        if (toks[body_rb].kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (toks[body_rb].kind == CDD_TOKEN_RBRACE)
          bd--;
        if (bd == 0)
          break;
        body_rb++;
      }
      if (body_rb < total) {
        CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                     "\n#if defined(_M_IX86)\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:_%s=___cdd_weak_default_%s\")\n"
                     "#else\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:%s=__cdd_weak_default_%s\")\n"
                     "#endif\n",
                     sym, sym, sym, sym);
        rc = gnu_append_tok(tree, &toks[body_rb], pragma_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      return CDD_C_SUCCESS;
    }

    /* Case 3: Weak extern function prototype `void optional_hook(...)` */
    if (dinfo->end_idx < total) {
      int has_tu_def = 0;
      char sentinel_b[1024];
      size_t uk;
      rc = gnu_tu_has_symbol_def(tree, sym, slen, decl_idx, dinfo->end_idx,
                                 &has_tu_def);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_tu_def)
        return CDD_C_SUCCESS;

      if (!*io_emitted_weak_helper) {
        rc = gnu_prepend_tok(
            tree, &toks[decl_idx],
            "#ifndef CDD_WEAK_PRESENT_DEFINED\n"
            "#define CDD_WEAK_PRESENT_DEFINED\n"
            "static __inline int __cdd_weak_present(const void *s, "
            "const void *n) {\n"
            "  const void * volatile p = s;\n"
            "  return p != n;\n}\n#endif\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        *io_emitted_weak_helper = 1;
      }

      CDD_SNPRINTF(
          sentinel_b, sizeof(sentinel_b),
          "\n__declspec(selectany) unsigned char __cdd_weak_nil_%s = 0;\n"
          "#if defined(_M_IX86)\n"
          "#pragma comment(linker, "
          "\"/alternatename:_%s=___cdd_weak_nil_%s\")\n"
          "#else\n"
          "#pragma comment(linker, \"/alternatename:%s=__cdd_weak_nil_%s\")\n"
          "#endif\n",
          sym, sym, sym, sym, sym);
      rc = gnu_append_tok(tree, &toks[dinfo->end_idx], sentinel_b);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* Rewrite non-call value checks (`if (optional_hook)`, `optional_hook !=
         NULL`, `!optional_hook`) to `__cdd_weak_present(...)` */
      for (uk = dinfo->end_idx + 1; uk < total; uk++) {
        cdd_token_t *ut = &toks[uk];
        size_t nx = uk + 1;
        size_t pv = uk;
        char chk_b[512];
        const char *pooled_c = NULL;
        if (ut->kind != CDD_TOKEN_IDENTIFIER || ut->length != slen ||
            memcmp(ut->start, sym, slen) != 0) {
          continue;
        }
        if (nx < total && toks[nx].kind == CDD_TOKEN_LPAREN)
          continue;
        if (toks[pv - 1].kind == CDD_TOKEN_DOT ||
            toks[pv - 1].kind == CDD_TOKEN_ARROW ||
            (toks[pv - 1].length == 1 && toks[pv - 1].start[0] == '&')) {
          continue;
        }
        if (nx + 1 < total &&
            (toks[nx].kind == CDD_TOKEN_NEQ || toks[nx].kind == CDD_TOKEN_EQ) &&
            ((toks[nx + 1].length == 1 && toks[nx + 1].start[0] == '0') ||
             (toks[nx + 1].length == 4 &&
              memcmp(toks[nx + 1].start, "NULL", 4) == 0))) {
          int is_eq0 = (toks[nx].kind == CDD_TOKEN_EQ);
          CDD_SNPRINTF(chk_b, sizeof(chk_b),
                       "(%s__cdd_weak_present((const void *)(size_t)&%s, "
                       "(const void *)&__cdd_weak_nil_%s))",
                       is_eq0 ? "!" : "", sym, sym);
          rc = cdd_pool_string_safe(tree, chk_b, &pooled_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, ut, CDD_TOKEN_IDENTIFIER, pooled_c,
                                       strlen(pooled_c));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &toks[nx], toks[nx].kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &toks[nx + 1], toks[nx + 1].kind,
                                       "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          uk = nx + 1;
          continue;
        }
        CDD_SNPRINTF(chk_b, sizeof(chk_b),
                     "(__cdd_weak_present((const void *)(size_t)&%s, "
                     "(const void *)&__cdd_weak_nil_%s))",
                     sym, sym);
        rc = cdd_pool_string_safe(tree, chk_b, &pooled_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, ut, CDD_TOKEN_IDENTIFIER, pooled_c,
                                     strlen(pooled_c));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      return CDD_C_SUCCESS;
    }
  }

  /* Case 4: Weak global variable definition (`int g_wk __attribute__((weak)) =
     2;`) */
  if (!dinfo->is_fn_decl && !dinfo->is_typedef && dinfo->end_idx < total) {
    size_t var_idx = (size_t)-1;
    int has_extern = 0;
    size_t vk;
    for (vk = decl_idx; vk < dinfo->end_idx; vk++) {
      if (vk >= attr_s && vk <= attr_e)
        continue;
      if (toks[vk].kind == CDD_TOKEN_ASSIGN ||
          toks[vk].kind == CDD_TOKEN_LBRACKET) {
        break;
      }
      if (toks[vk].length == 6 && memcmp(toks[vk].start, "extern", 6) == 0) {
        has_extern = 1;
      } else if (toks[vk].kind == CDD_TOKEN_IDENTIFIER) {
        int is_tkw = 0;
        rc = gnu_is_type_kw_tok(&toks[vk], &is_tkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_tkw)
          var_idx = vk;
      }
    }
    if (!has_extern && var_idx != (size_t)-1 && toks[var_idx].length < 96) {
      char sym[96];
      char ty_pre[256];
      size_t tw = 0;
      char ext_pre[384];
      char def_nm[140];
      const char *pooled_nm = NULL;
      char pragma_b[640];
      memcpy(sym, toks[var_idx].start, toks[var_idx].length);
      sym[toks[var_idx].length] = '\0';
      ty_pre[0] = '\0';
      for (vk = decl_idx; vk < var_idx; vk++) {
        if (vk >= attr_s && vk <= attr_e)
          continue;
        if (toks[vk].length == 0)
          continue;
        rc = gnu_buf_cat_len(ty_pre, sizeof(ty_pre), &tw,
                             toks[vk].kind != CDD_TOKEN_STAR,
                             (const char *)toks[vk].start, toks[vk].length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (ty_pre[0] != '\0') {
        CDD_SNPRINTF(ext_pre, sizeof(ext_pre), "extern %s %s;\n", ty_pre, sym);
        rc = gnu_prepend_tok(tree, &toks[decl_idx], ext_pre);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(def_nm, sizeof(def_nm), "__cdd_weak_default_%s", sym);
        rc = cdd_pool_string_safe(tree, def_nm, &pooled_nm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &toks[var_idx], CDD_TOKEN_IDENTIFIER,
                                     pooled_nm, strlen(pooled_nm));
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                     "\n#if defined(_M_IX86)\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:_%s=___cdd_weak_default_%s\")\n"
                     "#else\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:%s=__cdd_weak_default_%s\")\n"
                     "#endif\n",
                     sym, sym, sym, sym);
        rc = gnu_append_tok(tree, &toks[dinfo->end_idx], pragma_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `__attribute__((ifunc("resolver_fn")))` (`valkey/src/util.c`
 * `string2ll`) into a lazy caching C89 dispatch wrapper calling `resolver_fn()`
 * on non-ELF targets (`is_msvc`, Watcom, Mach-O, C89) and `#if
 * defined(__ELF__)` guarded fallback on `iso-c99` / `iso-c11`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing function prototype classification.
 * @param[in] decl_idx Start token index of function prototype.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] resolver_fn Unquoted resolver function identifier.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_apply_ifunc_wrapper(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *resolver_fn,
    int is_msvc, int is_iso_c89) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  char ret_ty[256];
  char fn_nm[128];
  char param_sig[512];
  char call_args[256];
  char *full_def = NULL;
  size_t full_cap = 5120;
  size_t rw = 0;
  size_t pw = 0;
  size_t aw = 0;
  size_t pk;
  int arg_idx = 0;
  cdd_c_error_t rc;

  if (!dinfo->is_fn_decl || dinfo->has_fn_body || dinfo->end_idx >= total) {
    return CDD_C_SUCCESS;
  }

  {
    size_t nl = toks[dinfo->fn_name_idx].length < sizeof(fn_nm) - 1
                    ? toks[dinfo->fn_name_idx].length
                    : sizeof(fn_nm) - 1;
    memcpy(fn_nm, toks[dinfo->fn_name_idx].start, nl);
    fn_nm[nl] = '\0';
  }

  ret_ty[0] = '\0';
  for (pk = decl_idx; pk < dinfo->fn_name_idx; pk++) {
    if (pk >= attr_s && pk <= attr_e)
      continue;
    if (toks[pk].length == 0)
      continue;
    if (toks[pk].length == 6 && memcmp(toks[pk].start, "extern", 6) == 0)
      continue;
    rc = gnu_buf_cat_len(ret_ty, sizeof(ret_ty), &rw,
                         toks[pk].kind != CDD_TOKEN_STAR,
                         (const char *)toks[pk].start, toks[pk].length);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ret_ty[0] == '\0')
    CDD_SNPRINTF(ret_ty, sizeof(ret_ty), "int");

  param_sig[0] = '\0';
  call_args[0] = '\0';

  /* Parse comma-separated parameter declarations inside `( ... )` */
  if (dinfo->fn_rparen_idx == dinfo->fn_lparen_idx + 1 ||
      (dinfo->fn_rparen_idx == dinfo->fn_lparen_idx + 2 &&
       toks[dinfo->fn_lparen_idx + 1].length == 4 &&
       memcmp(toks[dinfo->fn_lparen_idx + 1].start, "void", 4) == 0)) {
    CDD_SNPRINTF(param_sig, sizeof(param_sig), "void");
  } else {
    size_t seg_s = dinfo->fn_lparen_idx + 1;
    int pd = 0;
    for (pk = seg_s; pk <= dinfo->fn_rparen_idx; pk++) {
      int at_sep = 0;
      if (pk == dinfo->fn_rparen_idx) {
        at_sep = 1;
      } else if (toks[pk].kind == CDD_TOKEN_LPAREN) {
        pd++;
      } else if (toks[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
      } else if (pd == 0 && toks[pk].kind == CDD_TOKEN_COMMA) {
        at_sep = 1;
      }
      if (at_sep) {
        size_t last_id = (size_t)-1;
        size_t tk_k;
        int has_name = 0;
        char pname[64];
        for (tk_k = seg_s; tk_k < pk; tk_k++) {
          if (toks[tk_k].kind == CDD_TOKEN_IDENTIFIER &&
              toks[tk_k].length > 0) {
            last_id = tk_k;
          }
        }
        if (last_id != (size_t)-1 && last_id > seg_s) {
          int is_tkw = 0;
          rc = gnu_is_type_kw_tok(&toks[last_id], &is_tkw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_tkw && !(toks[last_id - 1].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                           (toks[last_id - 1].length == 5 &&
                            memcmp(toks[last_id - 1].start, "union", 5) == 0) ||
                           (toks[last_id - 1].length == 4 &&
                            memcmp(toks[last_id - 1].start, "enum", 4) == 0))) {
            has_name = 1;
          }
        }
        if (arg_idx > 0) {
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, 0, ", ", 2);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_buf_cat_len(call_args, sizeof(call_args), &aw, 0, ", ", 2);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        for (tk_k = seg_s; tk_k < pk; tk_k++) {
          int need_sp =
              (tk_k > seg_s && toks[tk_k].kind != CDD_TOKEN_RBRACKET &&
               toks[tk_k].kind != CDD_TOKEN_LBRACKET &&
               toks[tk_k - 1].kind != CDD_TOKEN_STAR);
          if (toks[tk_k].length == 0)
            continue;
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, need_sp,
                               (const char *)toks[tk_k].start,
                               toks[tk_k].length);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (has_name) {
          size_t pnl = toks[last_id].length < sizeof(pname) - 1
                           ? toks[last_id].length
                           : sizeof(pname) - 1;
          memcpy(pname, toks[last_id].start, pnl);
          pname[pnl] = '\0';
        } else {
          CDD_SNPRINTF(pname, sizeof(pname), "__cdd_ifp_%d", arg_idx);
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, 1, pname,
                               strlen(pname));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = gnu_buf_cat_len(call_args, sizeof(call_args), &aw, 0, pname,
                             strlen(pname));
        if (rc != CDD_C_SUCCESS)
          return rc;
        arg_idx++;
        seg_s = pk + 1;
      }
    }
  }

  rc = gnu_malloc(full_cap, (void **)&full_def);
  if (rc != CDD_C_SUCCESS)
    return rc;

  {
    char body_def[3584];
    const char *tail_rb = "}";
    CDD_SNPRINTF(body_def, sizeof(body_def),
                 "%s %s(%s) {\n"
                 "  typedef %s (*__cdd_ifunc_%s_t)(%s);\n"
                 "  static __cdd_ifunc_%s_t __cdd_ifunc_cache_%s = "
                 "(__cdd_ifunc_%s_t)0;\n"
                 "  __cdd_ifunc_%s_t __cdd_fn = __cdd_ifunc_cache_%s;\n"
                 "  if (__cdd_fn == (__cdd_ifunc_%s_t)0) {\n"
                 "    __cdd_fn = (__cdd_ifunc_%s_t)%s();\n"
                 "    __cdd_ifunc_cache_%s = __cdd_fn;\n"
                 "  }\n"
                 "  %s__cdd_fn(%s);\n",
                 ret_ty, fn_nm, param_sig, ret_ty, fn_nm, param_sig, fn_nm,
                 fn_nm, fn_nm, fn_nm, fn_nm, fn_nm, fn_nm, resolver_fn, fn_nm,
                 dinfo->is_void_fn ? "" : "return ", call_args);
    if (is_msvc || is_iso_c89) {
      CDD_SNPRINTF(full_def, full_cap, "%s", body_def);
    } else {
      CDD_SNPRINTF(
          full_def, full_cap,
          "\n#if defined(__ELF__) && (defined(__GNUC__) || "
          "defined(__clang__)) && !defined(_WIN32) && !defined(__APPLE__)\n"
          "%s %s(%s) __attribute__((__ifunc__(\"%s\")));\n"
          "#else\n%s",
          ret_ty, fn_nm, param_sig, resolver_fn, body_def);
      tail_rb = "}\n#endif\n";
    }
    {
      const char *pooled = NULL;
      size_t wk;
      rc = cdd_pool_string_safe(tree, full_def, &pooled);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(full_def);
        return rc;
      }
      C_CDD_FREE(full_def);
      rc = replace_token_with_text(tree, &toks[decl_idx], CDD_TOKEN_IDENTIFIER,
                                   pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (wk = decl_idx + 1; wk < dinfo->end_idx; wk++) {
        rc = replace_token_with_text(tree, &toks[wk], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = replace_token_with_text(tree, &toks[dinfo->end_idx],
                                   CDD_TOKEN_RBRACE, tail_rb, strlen(tail_rb));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `__attribute__((vector_size(N)))` (`valkey/src/crccombine.h:6`
 * `typedef unsigned long long v2uq`) on MSVC / C89 to an `N`-byte aligned array
 * or union SIMD type instead of stripping to an 8-byte scalar.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing declaration classification.
 * @param[in] decl_idx Start token index of declaration.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] sz_expr Byte-size expression inside `vector_size(...)`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @param[in] is_iso_c11 Non-zero when targeting explicit
 * `--target-msvc=iso-c11`.
 * @param[out] out_handled Receives 1 if rewritten completely in-place.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_apply_vector_size(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *sz_expr,
    int is_msvc, int is_iso_c89, int is_iso_c11, int *out_handled) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t name_idx = (size_t)-1;
  char elem_ty[192];
  size_t ew = 0;
  size_t k;
  int used_as_ret = 0;
  char repl[512];
  const char *pooled = NULL;
  cdd_c_error_t rc;

  *out_handled = 0;
  if (dinfo->end_idx >= total || !(is_msvc || is_iso_c89 || is_iso_c11)) {
    return CDD_C_SUCCESS;
  }

  if (is_iso_c11) {
    CDD_SNPRINTF(repl, sizeof(repl), "__attribute__((__vector_size__(%s)))",
                 sz_expr);
    rc = cdd_pool_string_safe(tree, repl, &pooled);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &toks[attr_s], toks[attr_s].kind, pooled,
                                 strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = attr_s + 1; k <= attr_e; k++) {
      rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *out_handled = 1;
    return CDD_C_SUCCESS;
  }

  for (k = decl_idx; k < dinfo->end_idx; k++) {
    if (k >= attr_s && k <= attr_e)
      continue;
    if (toks[k].kind == CDD_TOKEN_ASSIGN || toks[k].kind == CDD_TOKEN_LBRACKET)
      break;
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER && toks[k].length > 0 &&
        !(toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)) {
      name_idx = k;
    }
  }
  if (name_idx == (size_t)-1 || name_idx == decl_idx)
    return CDD_C_SUCCESS;

  elem_ty[0] = '\0';
  for (k = decl_idx; k < name_idx; k++) {
    if (k >= attr_s && k <= attr_e)
      continue;
    if (toks[k].length == 0)
      continue;
    if (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)
      continue;
    rc = gnu_buf_cat_len(elem_ty, sizeof(elem_ty), &ew, 1,
                         (const char *)toks[k].start, toks[k].length);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (elem_ty[0] == '\0')
    return CDD_C_SUCCESS;

  /* Check if typedef name is returned by value (`TypeName fn(`) in this TU */
  if (dinfo->is_typedef) {
    size_t uk;
    for (uk = dinfo->end_idx + 1; uk + 2 < total; uk++) {
      if (toks[uk].kind == CDD_TOKEN_IDENTIFIER &&
          toks[uk].length == toks[name_idx].length &&
          memcmp(toks[uk].start, toks[name_idx].start, toks[uk].length) == 0 &&
          toks[uk + 1].kind == CDD_TOKEN_IDENTIFIER &&
          toks[uk + 2].kind == CDD_TOKEN_LPAREN) {
        used_as_ret = 1;
        break;
      }
    }
  }

  if (dinfo->is_typedef && used_as_ret) {
    if (is_msvc) {
      CDD_SNPRINTF(
          repl, sizeof(repl),
          "typedef __declspec(align(%s)) union { %s __cdd_v[(%s) / sizeof(%s)];"
          " } %.*s;",
          sz_expr, elem_ty, sz_expr, elem_ty, (int)toks[name_idx].length,
          (const char *)toks[name_idx].start);
    } else {
      CDD_SNPRINTF(repl, sizeof(repl),
                   "typedef union { %s __cdd_v[(%s) / sizeof(%s)]; } %.*s;",
                   elem_ty, sz_expr, elem_ty, (int)toks[name_idx].length,
                   (const char *)toks[name_idx].start);
    }
    rc = cdd_pool_string_safe(tree, repl, &pooled);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &toks[decl_idx], CDD_TOKEN_IDENTIFIER,
                                 pooled, strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = decl_idx + 1; k <= dinfo->end_idx; k++) {
      rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *out_handled = 1;
    return CDD_C_SUCCESS;
  }

  if (is_msvc) {
    char al_pre[96];
    size_t tgt_i = decl_idx;
    if (dinfo->is_typedef) {
      for (k = decl_idx;; k++) {
        if (k >= attr_s && k <= attr_e)
          continue;
        if (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)
          continue;
        if (toks[k].length > 0) {
          tgt_i = k;
          break;
        }
      }
    }
    CDD_SNPRINTF(al_pre, sizeof(al_pre), "__declspec(align(%s)) ", sz_expr);
    rc = gnu_prepend_tok(tree, &toks[tgt_i], al_pre);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  CDD_SNPRINTF(repl, sizeof(repl), "[(%s) / sizeof(%s)]", sz_expr, elem_ty);
  rc = gnu_append_tok(tree, &toks[name_idx], repl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = attr_s; k <= attr_e; k++) {
    rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_handled = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a 32-bit FNV-1a hash of `<kw>` + whitespace-normalized
 * `<body_s..body_e)` for cross-header-deduplicated `__cdd_sizeof_type_<hex>`
 * tag synthesis (`MSVC C4116` fix).
 *
 * @param[in] kw Aggregate keyword (`"struct"` or `"union"`).
 * @param[in] body_s Start of `{ ... }` member list (after `{`).
 * @param[in] blen Byte length inside `{ ... }`.
 * @param[out] out_hash Receives 32-bit FNV-1a hash.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_hash_anon_sizeof_body(
    const char *kw, const char *body_s, size_t blen, unsigned long *out_hash) {
  unsigned long h = 2166136261UL;
  size_t i;
  int in_ws = 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; kw[i] != '\0'; i++) {
    h = ((h ^ (unsigned long)(unsigned char)kw[i]) * 16777619UL) & 0xFFFFFFFFUL;
  }
  for (i = 0; i < blen; i++) {
    unsigned char c = (unsigned char)body_s[i];
    if (isspace(c) || c == '\\') {
      if (!in_ws) {
        h = ((h ^ 32UL) * 16777619UL) & 0xFFFFFFFFUL;
        in_ws = 1;
      }
      continue;
    }
    in_ws = 0;
    h = ((h ^ (unsigned long)c) * 16777619UL) & 0xFFFFFFFFUL;
  }
  *out_hash = h;
  return CDD_C_SUCCESS;
}

/**
 * @brief Lifts unnamed `struct { ... }` / `union { ... }` definitions inside
 * `sizeof(...)`, `_Alignof(...)`, or `__alignof__(...)` (both inside `#define`
 * directives like `dash/src/memalloc.h:76` `SHELL_ALIGN` and in C expressions)
 * to deduplicated file-scope `#ifndef __CDD_SIZEOF_TYPE_<HASH>` tag
 * declarations, eliminating MSVC `warning C4116`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lift_sizeof_anon_aggregates(
    cdd_cst_tree_t *tree, int is_msvc, int is_iso_c89) {
  static const char *const k_def_sz_ops[] = {"sizeof", "_Alignof",
                                             "__alignof__", "__alignof"};
  static const char *const k_c_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                           "__alignof__", "alignof"};
  unsigned long seen_slots[64];
  size_t i;
  size_t total = tree->base_tokens->size;
  int brace_d = 0;
  size_t top_decl_idx = 0;
  cdd_c_error_t rc;

  if (!(is_msvc || is_iso_c89))
    return CDD_C_SUCCESS;

  memset(seen_slots, 0, sizeof(seen_slots));

  for (i = 0; i < total; i++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[i];
    if (tk->length == 0)
      continue;

    /* 1. Lift `sizeof(union { ... })` / `sizeof(struct { ... })` inside
          `#define` directives (`SHELL_ALIGN`) */
    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      char *clean = NULL;
      size_t clen;
      char *out_def = NULL;
      char pre_tags[2048];
      size_t pre_w = 0;
      size_t r = 0;
      size_t w = 0;
      int changed = 0;

      rc = gnu_clean_define_text(tk->start, tk->length, &clean);
      if (rc != CDD_C_SUCCESS)
        return rc;
      clen = strlen(clean);
      rc = gnu_malloc(clen * 2 + 256, (void **)&out_def);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      pre_tags[0] = '\0';

      while (r < clen) {
        size_t op_len = 0;
        int prev_id = (r > 0 && (isalnum((unsigned char)clean[r - 1]) ||
                                 clean[r - 1] == '_'));
        if (!prev_id) {
          size_t oi;
          for (oi = 0; oi < sizeof(k_def_sz_ops) / sizeof(k_def_sz_ops[0]);
               oi++) {
            size_t olen = strlen(k_def_sz_ops[oi]);
            if (r + olen <= clen &&
                memcmp(clean + r, k_def_sz_ops[oi], olen) == 0 &&
                !(isalnum((unsigned char)clean[r + olen]) ||
                  clean[r + olen] == '_')) {
              op_len = olen;
              break;
            }
          }
        }
        if (op_len > 0) {
          size_t q = r + op_len;
          while (q < clen && (clean[q] == ' ' || clean[q] == '\t'))
            q++;
          if (q < clen && clean[q] == '(') {
            size_t a = q + 1;
            const char *agg_kw = NULL;
            size_t agg_len = 0;
            while (a < clen && (clean[a] == ' ' || clean[a] == '\t'))
              a++;
            if (a + 6 <= clen && memcmp(clean + a, "struct", 6) == 0 &&
                (clean[a + 6] == ' ' || clean[a + 6] == '\t' ||
                 clean[a + 6] == '{')) {
              agg_kw = "struct";
              agg_len = 6;
            } else if (a + 5 <= clen && memcmp(clean + a, "union", 5) == 0 &&
                       (clean[a + 5] == ' ' || clean[a + 5] == '\t' ||
                        clean[a + 5] == '{')) {
              agg_kw = "union";
              agg_len = 5;
            }
            if (agg_kw) {
              size_t lb = a + agg_len;
              while (clean[lb] == ' ' || clean[lb] == '\t')
                lb++;
              if (clean[lb] == '{') {
                size_t rb = lb + 1;
                int abd = 1;
                while (rb < clen) {
                  if (clean[rb] == '{')
                    abd++;
                  else if (clean[rb] == '}')
                    abd--;
                  if (abd == 0)
                    break;
                  rb++;
                }
                if (rb < clen) {
                  unsigned long h = 0;
                  rc = gnu_hash_anon_sizeof_body(agg_kw, clean + lb + 1,
                                                 rb - (lb + 1), &h);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(out_def);
                    C_CDD_FREE(clean);
                    return rc;
                  }
                  if (seen_slots[h & 63UL] != (h | 1UL)) {
                    seen_slots[h & 63UL] = (h | 1UL);
                    pre_w += (size_t)CDD_SNPRINTF(
                        pre_tags + pre_w, sizeof(pre_tags) - pre_w,
                        "#ifndef __CDD_SIZEOF_TYPE_%08lX\n"
                        "#define __CDD_SIZEOF_TYPE_%08lX\n"
                        "%s __cdd_sizeof_type_%08lx { %.*s };\n"
                        "#endif\n",
                        h, h, agg_kw, h, (int)(rb - (lb + 1)), clean + lb + 1);
                  }
                  memcpy(out_def + w, clean + r, (q + 1) - r);
                  w += (q + 1) - r;
                  w += (size_t)CDD_SNPRINTF(out_def + w, clen * 2 + 256 - w,
                                            "%s __cdd_sizeof_type_%08lx",
                                            agg_kw, h);
                  r = rb + 1;
                  changed = 1;
                  continue;
                }
              }
            }
          }
        }
        out_def[w++] = clean[r++];
      }
      out_def[w] = '\0';

      if (changed) {
        size_t full_cap = pre_w + w + 4;
        char *combined = NULL;
        const char *pooled = NULL;
        rc = gnu_malloc(full_cap, (void **)&combined);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
        CDD_SNPRINTF(combined, full_cap, "%s%s", pre_tags, out_def);
        rc = cdd_pool_string_safe(tree, combined, &pooled);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(combined);
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
        C_CDD_FREE(combined);
        rc = replace_token_with_text(tree, tk, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
      }
      C_CDD_FREE(out_def);
      C_CDD_FREE(clean);
      continue;
    }

    if (brace_d == 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(tk, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pp && tk->kind != CDD_TOKEN_SEMICOLON &&
          tk->kind != CDD_TOKEN_RBRACE) {
        if (i == 0 ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_SEMICOLON ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE ||
            (tree->base_tokens->tokens[i - 1].kind >=
                 CDD_TOKEN_PREPROC_INCLUDE &&
             tree->base_tokens->tokens[i - 1].kind <=
                 CDD_TOKEN_PREPROC_PRAGMA)) {
          top_decl_idx = i;
        }
      }
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    /* 2. Lift `sizeof(struct/union { ... })` / `_Alignof(...)` in C tokens */
    if (tk->kind == CDD_TOKEN_IDENTIFIER && i + 4 < total &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      int is_sz_kw = 0;
      size_t oi;
      for (oi = 0; oi < sizeof(k_c_sz_ops) / sizeof(k_c_sz_ops[0]); oi++) {
        size_t olen = strlen(k_c_sz_ops[oi]);
        if (tk->length == olen &&
            memcmp(tk->start, k_c_sz_ops[oi], olen) == 0) {
          is_sz_kw = 1;
          break;
        }
      }
      if (is_sz_kw) {
        size_t ak = i + 2;
        const char *agg_kw = NULL;
        if ((tree->base_tokens->tokens[ak].length == 5 &&
             memcmp(tree->base_tokens->tokens[ak].start, "const", 5) == 0) ||
            (tree->base_tokens->tokens[ak].length == 8 &&
             memcmp(tree->base_tokens->tokens[ak].start, "volatile", 8) == 0)) {
          ak++;
        }
        if (ak + 2 < total &&
            tree->base_tokens->tokens[ak + 1].kind == CDD_TOKEN_LBRACE) {
          if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_KEYWORD_STRUCT)
            agg_kw = "struct";
          else if (tree->base_tokens->tokens[ak].length == 5 &&
                   memcmp(tree->base_tokens->tokens[ak].start, "union", 5) == 0)
            agg_kw = "union";
        }
        if (agg_kw != NULL) {
          size_t lb_i = ak + 1;
          size_t rb_i = lb_i + 1;
          int abd = 1;
          while (rb_i < total) {
            if (tree->base_tokens->tokens[rb_i].kind == CDD_TOKEN_LBRACE)
              abd++;
            else if (tree->base_tokens->tokens[rb_i].kind == CDD_TOKEN_RBRACE)
              abd--;
            if (abd == 0)
              break;
            rb_i++;
          }
          /* Do not lift C99 compound literals `(struct { ... }){ init }`: in
             `sizeof`, `rb_i + 1` is `)` or `*` (and if `)`, token after `)`
             must NOT be `{`!) */
          if (rb_i > lb_i + 1 && rb_i + 1 < total) {
            size_t close_p = rb_i + 1;
            while (close_p < total &&
                   tree->base_tokens->tokens[close_p].kind == CDD_TOKEN_STAR) {
              close_p++;
            }
            if (close_p < total &&
                tree->base_tokens->tokens[close_p].kind == CDD_TOKEN_RPAREN &&
                !(close_p + 1 < total &&
                  tree->base_tokens->tokens[close_p + 1].kind ==
                      CDD_TOKEN_LBRACE)) {
              char body_s[512];
              unsigned long h = 0;
              char tag_ref[64];
              const char *pooled_t = NULL;
              size_t wk;
              rc = gnu_tokens_to_str(&tree->base_tokens->tokens[lb_i + 1],
                                     rb_i - (lb_i + 1), body_s, sizeof(body_s));
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  gnu_hash_anon_sizeof_body(agg_kw, body_s, strlen(body_s), &h);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (seen_slots[h & 63UL] != (h | 1UL)) {
                char tag_def[768];
                size_t hoist_at = (brace_d > 0) ? top_decl_idx : i;
                seen_slots[h & 63UL] = (h | 1UL);
                CDD_SNPRINTF(tag_def, sizeof(tag_def),
                             "#ifndef __CDD_SIZEOF_TYPE_%08lX\n"
                             "#define __CDD_SIZEOF_TYPE_%08lX\n"
                             "%s __cdd_sizeof_type_%08lx { %s };\n"
                             "#endif\n",
                             h, h, agg_kw, h, body_s);
                rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[hoist_at],
                                     tag_def);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              CDD_SNPRINTF(tag_ref, sizeof(tag_ref),
                           "%s __cdd_sizeof_type_%08lx", agg_kw, h);
              rc = cdd_pool_string_safe(tree, tag_ref, &pooled_t);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[ak],
                                           CDD_TOKEN_IDENTIFIER, pooled_t,
                                           strlen(pooled_t));
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (wk = lb_i; wk <= rb_i; wk++) {
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[wk],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              i = rb_i;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers a single `__attribute__((...))` span inside a `#define` macro
 * replacement body into target-appropriate `__declspec(...)` or empty text
 * without emitting block comments inside macros.
 *
 * @param[in] body Raw `#define` body slice starting at `((` interior.
 * @param[in] inner_len Length of tokens inside `(( ... ))`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_legacy_msvc Non-zero when targeting legacy MSVC (`< 1928`).
 * @param[in] msvc_ver Configured `_MSC_VER` (`0` for modern default).
 * @param[out] out_repl Destination buffer for lowered specifier(s).
 * @param[in] cap Capacity of `out_repl`.
 * @param[out] out_has_forceinline Set to 1 if `__forceinline` was emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lower_attr_in_define_body(
    const char *body, size_t inner_len, int is_msvc, int is_legacy_msvc,
    int msvc_ver, char *out_repl, size_t cap, int *out_has_forceinline) {
  size_t p = 0;
  size_t w = 0;
  cdd_c_error_t rc;

  out_repl[0] = '\0';
  *out_has_forceinline = 0;
  if (!is_msvc)
    return CDD_C_SUCCESS;

  while (p < inner_len) {
    size_t is;
    size_t ie;
    size_t arg_s = 0;
    size_t arg_e = 0;
    int has_arg = 0;
    char aname[64];
    const char *add_s = NULL;
    char dyn_s[256];

    while (p < inner_len &&
           (body[p] == ' ' || body[p] == '\t' || body[p] == ',')) {
      p++;
    }
    if (p >= inner_len)
      break;
    is = p;
    while (p < inner_len && (isalnum((unsigned char)body[p]) || body[p] == '_'))
      p++;
    ie = p;
    if (ie == is) {
      p++;
      continue;
    }
    rc = gnu_norm_attr_name((const uint8_t *)(body + is), ie - is, aname,
                            sizeof(aname));
    if (rc != CDD_C_SUCCESS)
      return rc;

    while (p < inner_len && (body[p] == ' ' || body[p] == '\t'))
      p++;
    if (p < inner_len && body[p] == '(') {
      int pd = 1;
      p++;
      arg_s = p;
      for (;;) {
        if (body[p] == '"' || body[p] == '\'') {
          char q = body[p++];
          for (;;) {
            if (body[p] == '\\') {
              p += 2;
              continue;
            }
            if (body[p++] == q)
              break;
          }
          continue;
        }
        if (body[p] == '(')
          pd++;
        else if (body[p] == ')')
          pd--;
        if (pd == 0)
          break;
        p++;
      }
      arg_e = p;
      p++;
      has_arg = 1;
    }

    if (strcmp(aname, "noinline") == 0) {
      add_s = "__declspec(noinline)";
    } else if (strcmp(aname, "noreturn") == 0) {
      add_s = "__declspec(noreturn)";
    } else if (strcmp(aname, "always_inline") == 0) {
      add_s = "__forceinline";
      *out_has_forceinline = 1;
    } else if (strcmp(aname, "malloc") == 0) {
      add_s = "__declspec(restrict)";
    } else if (strcmp(aname, "warn_unused_result") == 0) {
      add_s = "_Check_return_";
    } else if (strcmp(aname, "deprecated") == 0) {
      if (has_arg && arg_e > arg_s && (msvc_ver == 0 || msvc_ver >= 1400)) {
        CDD_SNPRINTF(dyn_s, sizeof(dyn_s), "__declspec(deprecated(%.*s))",
                     (int)(arg_e - arg_s), body + arg_s);
        add_s = dyn_s;
      } else {
        add_s = "__declspec(deprecated)";
      }
    } else if (strcmp(aname, "aligned") == 0 && has_arg && arg_e > arg_s) {
      CDD_SNPRINTF(dyn_s, sizeof(dyn_s), "__declspec(align(%.*s))",
                   (int)(arg_e - arg_s), body + arg_s);
      add_s = dyn_s;
    } else if (!is_legacy_msvc && (strcmp(aname, "no_sanitize_address") == 0 ||
                                   (strcmp(aname, "no_sanitize") == 0 &&
                                    has_arg && arg_e > arg_s))) {
      int is_addr = (strcmp(aname, "no_sanitize_address") == 0);
      if (!is_addr) {
        char abuf[128];
        size_t al = (arg_e - arg_s) < sizeof(abuf) - 1 ? (arg_e - arg_s)
                                                       : sizeof(abuf) - 1;
        memcpy(abuf, body + arg_s, al);
        abuf[al] = '\0';
        if (strstr(abuf, "\"address\"") != NULL)
          is_addr = 1;
      }
      if (is_addr)
        add_s = "__declspec(no_sanitize_address)";
    }

    if (add_s != NULL) {
      rc = gnu_buf_cat_len(out_repl, cap, &w, 1, add_s, strlen(add_s));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers C99/C11/GNU keywords (`__restrict__`, `restrict`, `inline`,
 * `__inline__`, `_Noreturn`, `__attribute__((...))`, `__extension__`) and
 * `#define uninitialized_var(x) x = x` inside `#define` macro replacement
 * bodies while preserving string literals, `#` stringification, and `##` paste,
 * and guards `#define inline ...` with `#undef inline`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tok `CDD_TOKEN_PREPROC_DEFINE` token.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_legacy_msvc Non-zero when targeting legacy MSVC (`< 1928`).
 * @param[in] msvc_ver Configured `_MSC_VER`.
 * @param[in] is_watcom Non-zero when targeting OpenWatcom.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] is_iso_c11 Non-zero when targeting ISO C11.
 * @param[out] out_self_init_mac Optional buffer receiving 1-arg self-init macro
 * name (e.g. `"uninitialized_var"`).
 * @param[in] self_init_cap Capacity of `out_self_init_mac`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lower_define_keywords(
    cdd_cst_tree_t *tree, cdd_token_t *tok, int is_msvc, int is_legacy_msvc,
    int msvc_ver, int is_watcom, int is_iso_c89, int is_iso_c99, int is_iso_c11,
    char *out_self_init_mac, size_t self_init_cap) {
  const char *raw = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 1;
  size_t nm_s;
  size_t nm_e;
  char mname[96];
  char param0[64];
  int is_fn_mac = 0;
  int num_params = 0;
  size_t body_s;
  char *out = NULL;
  size_t out_cap;
  size_t w = 0;
  int changed = 0;
  int need_undef_inline = 0;
  int saw_forceinline = 0;
  cdd_c_error_t rc;

  if (len < 10 ||
      !(is_msvc || is_watcom || is_iso_c89 || is_iso_c99 || is_iso_c11)) {
    return CDD_C_SUCCESS;
  }

  rc = gnu_skip_def_ws(raw, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p += 6;
  rc = gnu_skip_def_ws(raw, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  nm_s = p;
  while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
    p++;
  nm_e = p;
  if (nm_e == nm_s || (nm_e - nm_s) >= sizeof(mname))
    return CDD_C_SUCCESS;
  memcpy(mname, raw + nm_s, nm_e - nm_s);
  mname[nm_e - nm_s] = '\0';

  if (strcmp(mname, "__attribute__") == 0 ||
      strcmp(mname, "__attribute") == 0 || strncmp(mname, "CDD_BI_", 7) == 0) {
    return CDD_C_SUCCESS;
  }
  if (strcmp(mname, "inline") == 0) {
    int already_guarded = 0;
    if (tok > tree->base_tokens->tokens) {
      const cdd_token_t *ptk = tok - 1;
      if (ptk->kind == CDD_TOKEN_PREPROC_ENDIF &&
          ptk > tree->base_tokens->tokens && (ptk - 1)->length >= 13 &&
          memcmp((ptk - 1)->start, "#undef inline", 13) == 0) {
        already_guarded = 1;
      }
    }
    if (!already_guarded)
      need_undef_inline = 1;
  }

  param0[0] = '\0';
  if (p < len && raw[p] == '(') {
    is_fn_mac = 1;
    p++;
    while (p < len && raw[p] != ')') {
      size_t ps;
      rc = gnu_skip_def_ws(raw, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p >= len || raw[p] == ')')
        break;
      ps = p;
      while (p < len &&
             (isalnum((unsigned char)raw[p]) || raw[p] == '_' || raw[p] == '.'))
        p++;
      if (p == ps)
        break;
      if (num_params == 0) {
        size_t pl =
            (p - ps) < sizeof(param0) - 1 ? (p - ps) : sizeof(param0) - 1;
        memcpy(param0, raw + ps, pl);
        param0[pl] = '\0';
      }
      num_params++;
      rc = gnu_skip_def_ws(raw, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p < len && raw[p] == ',')
        p++;
      else
        break;
    }
    if (p >= len || raw[p] != ')')
      return CDD_C_SUCCESS;
    p++;
  }
  body_s = p;

  /* Detect `#define uninitialized_var(x) x = x` (or `(x) = (x)`) */
  if (is_fn_mac && num_params == 1 && strcmp(param0, "...") != 0) {
    size_t q = body_s;
    size_t pl = strlen(param0);
    int lhs_par = 0;
    int rhs_par = 0;
    rc = gnu_skip_def_ws(raw, len, &q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (q < len && raw[q] == '(') {
      lhs_par = 1;
      q++;
      rc = gnu_skip_def_ws(raw, len, &q);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (q + pl <= len && memcmp(raw + q, param0, pl) == 0 &&
        (q + pl == len ||
         !(isalnum((unsigned char)raw[q + pl]) || raw[q + pl] == '_'))) {
      q += pl;
      rc = gnu_skip_def_ws(raw, len, &q);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lhs_par && q < len && raw[q] == ')') {
        q++;
        rc = gnu_skip_def_ws(raw, len, &q);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (q < len && raw[q] == '=' && (q + 1 >= len || raw[q + 1] != '=')) {
        q++;
        rc = gnu_skip_def_ws(raw, len, &q);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (q < len && raw[q] == '(') {
          rhs_par = 1;
          q++;
          rc = gnu_skip_def_ws(raw, len, &q);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (q + pl <= len && memcmp(raw + q, param0, pl) == 0 &&
            (q + pl == len ||
             !(isalnum((unsigned char)raw[q + pl]) || raw[q + pl] == '_'))) {
          q += pl;
          rc = gnu_skip_def_ws(raw, len, &q);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rhs_par && q < len && raw[q] == ')') {
            q++;
            rc = gnu_skip_def_ws(raw, len, &q);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          while (q < len && raw[q] == '\r')
            q++;
          if (q == len) {
            char sbuf[256];
            const char *pooled_s = NULL;
            CDD_SNPRINTF(out_self_init_mac, self_init_cap, "%s", mname);
            CDD_SNPRINTF(sbuf, sizeof(sbuf), "#define %s(%s) %s = 0", mname,
                         param0, param0);
            rc = cdd_pool_string_safe(tree, sbuf, &pooled_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            return replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE,
                                           pooled_s, strlen(pooled_s));
          }
        }
      }
    }
  }

  out_cap = len * 2 + 256;
  rc = gnu_malloc(out_cap, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (need_undef_inline) {
    const char *ug = "#ifdef inline\n#undef inline\n#endif\n";
    size_t ugl = strlen(ug);
    memcpy(out, ug, ugl);
    w = ugl;
    changed = 1;
  }
  memcpy(out + w, raw, body_s);
  w += body_s;

  p = body_s;
  while (p < len) {
    /* Preserve string and character literals verbatim */
    if (raw[p] == '"' || raw[p] == '\'') {
      char q = raw[p];
      out[w++] = raw[p++];
      while (p < len) {
        if (raw[p] == '\\' && p + 1 < len) {
          out[w++] = raw[p++];
          out[w++] = raw[p++];
          continue;
        }
        out[w++] = raw[p];
        if (raw[p++] == q)
          break;
      }
      continue;
    }
    /* Preserve block and line comments verbatim */
    if (p + 1 < len && raw[p] == '/' && raw[p + 1] == '*') {
      out[w++] = raw[p++];
      out[w++] = raw[p++];
      while (p < len) {
        if (p + 1 < len && raw[p] == '*' && raw[p + 1] == '/') {
          out[w++] = raw[p++];
          out[w++] = raw[p++];
          break;
        }
        out[w++] = raw[p++];
      }
      continue;
    }
    if (p + 1 < len && raw[p] == '/' && raw[p + 1] == '/') {
      while (p < len)
        out[w++] = raw[p++];
      break;
    }
    /* Preserve `#param` stringification and `##` paste operands */
    if (raw[p] == '#') {
      if (p + 1 < len && raw[p + 1] == '#') {
        out[w++] = raw[p++];
        out[w++] = raw[p++];
        rc = gnu_skip_def_ws(raw, len, &p);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
          out[w++] = raw[p++];
        continue;
      }
      out[w++] = raw[p++];
      while (p < len && (raw[p] == ' ' || raw[p] == '\t'))
        out[w++] = raw[p++];
      while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
        out[w++] = raw[p++];
      continue;
    }

    if (isalpha((unsigned char)raw[p]) || raw[p] == '_') {
      size_t is = p;
      size_t ilen;
      size_t nx;
      const char *kw_repl = NULL;
      while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
        p++;
      ilen = p - is;
      nx = p;
      rc = gnu_skip_def_ws(raw, len, &nx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out);
        return rc;
      }
      /* Never rewrite left-hand operand of `##` token paste */
      if (nx + 1 < len && raw[nx] == '#' && raw[nx + 1] == '#') {
        memcpy(out + w, raw + is, ilen);
        w += ilen;
        continue;
      }

      /* `__attribute__((...))` / `__attribute((...))` inside `#define` */
      if (((ilen == 13 && memcmp(raw + is, "__attribute__", 13) == 0) ||
           (ilen == 11 && memcmp(raw + is, "__attribute", 11) == 0)) &&
          nx + 1 < len && raw[nx] == '(') {
        size_t q = nx + 1;
        rc = gnu_skip_def_ws(raw, len, &q);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (q < len && raw[q] == '(') {
          size_t in_s = q + 1;
          size_t k = in_s;
          int pd = 2;
          while (k < len) {
            if (raw[k] == '"' || raw[k] == '\'') {
              char qc = raw[k++];
              while (k < len) {
                if (raw[k] == '\\' && k + 1 < len) {
                  k += 2;
                  continue;
                }
                if (raw[k++] == qc)
                  break;
              }
              continue;
            }
            if (raw[k] == '(')
              pd++;
            else if (raw[k] == ')')
              pd--;
            if (pd == 0)
              break;
            k++;
          }
          if (pd == 0 && (is_msvc || is_watcom || is_iso_c89 || is_iso_c99)) {
            char attr_repl[256];
            int has_fi = 0;
            size_t in_e = k;
            while (raw[in_e - 1] != ')')
              in_e--;
            in_e--;
            rc = gnu_lower_attr_in_define_body(
                raw + in_s, in_e - in_s, is_msvc, is_legacy_msvc, msvc_ver,
                attr_repl, sizeof(attr_repl), &has_fi);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(out);
              return rc;
            }
            if (has_fi)
              saw_forceinline = 1;
            if (attr_repl[0] != '\0') {
              size_t al = strlen(attr_repl);
              memcpy(out + w, attr_repl, al);
              w += al;
            }
            p = k + 1;
            changed = 1;
            continue;
          }
        }
      }

      if (ilen == 13 && memcmp(raw + is, "__extension__", 13) == 0) {
        kw_repl = "";
      } else if (ilen == 12 && memcmp(raw + is, "__restrict__", 12) == 0) {
        kw_repl = is_msvc ? "__restrict"
                          : ((is_watcom || is_iso_c89) ? "" : "restrict");
      } else if (ilen == 10 && memcmp(raw + is, "__restrict", 10) == 0) {
        if (is_watcom || is_iso_c89)
          kw_repl = "";
        else if (is_iso_c99 || is_iso_c11)
          kw_repl = "restrict";
      } else if (ilen == 8 && memcmp(raw + is, "restrict", 8) == 0) {
        if (is_msvc)
          kw_repl = "__restrict";
        else if (is_watcom || is_iso_c89)
          kw_repl = "";
      } else if (ilen == 10 && memcmp(raw + is, "__inline__", 10) == 0) {
        kw_repl =
            (is_msvc || is_watcom) ? "__inline" : (is_iso_c89 ? "" : "inline");
      } else if (ilen == 6 && memcmp(raw + is, "inline", 6) == 0) {
        if (is_msvc || is_watcom)
          kw_repl = "__inline";
        else if (is_iso_c89)
          kw_repl = "";
      } else if (ilen == 9 && memcmp(raw + is, "_Noreturn", 9) == 0) {
        if (is_msvc)
          kw_repl = "__declspec(noreturn)";
        else if (is_watcom || is_iso_c89 || is_iso_c99)
          kw_repl = "";
      }

      if (kw_repl != NULL) {
        size_t rl = strlen(kw_repl);
        memcpy(out + w, kw_repl, rl);
        w += rl;
        changed = 1;
        continue;
      }
      memcpy(out + w, raw + is, ilen);
      w += ilen;
      continue;
    }

    out[w++] = raw[p++];
  }
  out[w] = '\0';

  /* Strip redundant `__inline` adjacent to `__forceinline` inside `#define`
     (`C4141: 'inline' used more than once`) */
  if (saw_forceinline) {
    char *hit = strstr(out, "__inline");
    while (hit != NULL) {
      if (!isalnum((unsigned char)hit[8]) && hit[8] != '_' &&
          !(isalnum((unsigned char)hit[-1]) || hit[-1] == '_')) {
        size_t rm = 8;
        if (hit[rm] == ' ')
          rm++;
        memmove(hit, hit + rm, strlen(hit + rm) + 1);
        changed = 1;
        hit = strstr(hit, "__inline");
      } else {
        hit = strstr(hit + 8, "__inline");
      }
    }
  }

  if (changed) {
    const char *pooled = NULL;
    rc = cdd_pool_string_safe(tree, out, &pooled);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(out);
      return rc;
    }
    C_CDD_FREE(out);
    return replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                   strlen(pooled));
  }
  C_CDD_FREE(out);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` is passed as a bare single-token identifier
 * argument inside `MACRO(restrict)`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens.
 * @param[in] idx Token index of restrict keyword.
 * @param[out] out_is_arg Receives 1 if bare macro argument, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_is_bare_macro_ident_arg(
    const cdd_token_t *toks, size_t total, size_t idx, int *out_is_arg) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_arg = 0;
  if (idx >= 2 && idx + 1 < total &&
      (toks[idx - 1].kind == CDD_TOKEN_LPAREN ||
       toks[idx - 1].kind == CDD_TOKEN_COMMA) &&
      (toks[idx + 1].kind == CDD_TOKEN_RPAREN ||
       toks[idx + 1].kind == CDD_TOKEN_COMMA)) {
    size_t s = idx - 1;
    int pd = 0;
    for (;;) {
      if (toks[s].kind == CDD_TOKEN_LPAREN) {
        if (pd == 0) {
          if (s > 0 && toks[s - 1].kind == CDD_TOKEN_IDENTIFIER &&
              !(toks[s - 1].length == 6 &&
                memcmp(toks[s - 1].start, "sizeof", 6) == 0)) {
            *out_is_arg = 1;
          }
          break;
        }
        pd--;
      } else if (toks[s].kind == CDD_TOKEN_RPAREN) {
        pd++;
      } else if (pd == 0 && (toks[s].kind == CDD_TOKEN_SEMICOLON ||
                             toks[s].kind == CDD_TOKEN_LBRACE ||
                             toks[s].kind == CDD_TOKEN_RBRACE)) {
        break;
      }
      if (s == 0)
        break;
      s--;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers all three `restrict` spellings (`restrict`, `__restrict`,
 * `__restrict__`) across `tree` (preserving separating whitespace when stripped
 * on `watcom`/`iso-c89`) and lowers GCC self-initialization declarations
 * `T x = x;` (and `struct S uninitialized_var(x);`) to `= 0` / `= { 0 }`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] ctx_p GNU standardizer context.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_watcom Non-zero when targeting OpenWatcom.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] is_iso_c11 Non-zero when targeting ISO C11.
 * @param[in] self_init_mac Optional 1-arg self-init macro name (`""` if none).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lower_restrict_and_self_init(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, int is_msvc,
    int is_watcom, int is_iso_c89, int is_iso_c99, int is_iso_c11,
    const char *self_init_mac) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t sim_len = strlen(self_init_mac);
  int brace_d = 0;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < total; i++) {
    cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;

    /* 1. `restrict` / `__restrict` / `__restrict__` */
    if ((t->length == 8 && memcmp(t->start, "restrict", 8) == 0) ||
        (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) ||
        (t->length == 12 && memcmp(t->start, "__restrict__", 12) == 0)) {
      int is_arg = 0;
      const char *r_repl = NULL;
      rc = gnu_is_bare_macro_ident_arg(toks, total, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc) {
          if (t->length != 10)
            r_repl = "__restrict";
        } else if (is_watcom || is_iso_c89) {
          r_repl = "";
        } else if ((is_iso_c99 || is_iso_c11) && t->length != 8) {
          r_repl = "restrict";
        }
        if (r_repl != NULL) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, r_repl,
                                       strlen(r_repl));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      continue;
    }

    /* 2. Aggregate call site `struct Tag uninitialized_var(s);` -> `s = { 0 }`
     */
    if (brace_d > 0 && sim_len > 0 && t->length == sim_len &&
        memcmp(t->start, self_init_mac, sim_len) == 0 && i + 4 < total &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN &&
        toks[i + 2].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i + 3].kind == CDD_TOKEN_RPAREN &&
        (toks[i + 4].kind == CDD_TOKEN_SEMICOLON ||
         toks[i + 4].kind == CDD_TOKEN_COMMA)) {
      size_t bk = i;
      int saw_agg = 0;
      int saw_star = 0;
      for (;;) {
        bk--;
        if (toks[bk].kind == CDD_TOKEN_SEMICOLON ||
            toks[bk].kind == CDD_TOKEN_LBRACE ||
            toks[bk].kind == CDD_TOKEN_RBRACE) {
          break;
        }
        if (toks[bk].kind == CDD_TOKEN_STAR)
          saw_star = 1;
        else if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                 (toks[bk].length == 5 &&
                  memcmp(toks[bk].start, "union", 5) == 0)) {
          saw_agg = 1;
        }
      }
      if (saw_agg && !saw_star) {
        char *ag_init = NULL;
        const char *pooled_a = NULL;
        rc = gnu_malloc(toks[i + 2].length + 16, (void **)&ag_init);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(ag_init, toks[i + 2].length + 16, "%.*s = { 0 }",
                     (int)toks[i + 2].length, (const char *)toks[i + 2].start);
        rc = cdd_pool_string_safe(tree, ag_init, &pooled_a);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ag_init);
          return rc;
        }
        C_CDD_FREE(ag_init);
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled_a,
                                     strlen(pooled_a));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 1], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 2], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 3], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i += 3;
        continue;
      }
    }

    /* 3. Local GCC self-initialization `T x = x;` / `T x = (x);` */
    if (brace_d > 0 && i + 3 < total && toks[i + 1].kind == CDD_TOKEN_ASSIGN) {
      size_t rhs_s = i + 2;
      size_t rhs_id = rhs_s;
      size_t rhs_e = rhs_s;
      if (toks[rhs_s].kind == CDD_TOKEN_LPAREN && rhs_s + 2 < total &&
          toks[rhs_s + 2].kind == CDD_TOKEN_RPAREN) {
        rhs_id = rhs_s + 1;
        rhs_e = rhs_s + 2;
      }
      if (rhs_e + 1 < total && toks[rhs_id].kind == CDD_TOKEN_IDENTIFIER &&
          toks[rhs_id].length == t->length &&
          memcmp(toks[rhs_id].start, t->start, t->length) == 0 &&
          (toks[rhs_e + 1].kind == CDD_TOKEN_SEMICOLON ||
           toks[rhs_e + 1].kind == CDD_TOKEN_COMMA)) {
        /* Confirm `t` is a declarator (`T x = x;`), not `x = x;` statement */
        size_t bk = i;
        int has_decl_spec = 0;
        int saw_agg = 0;
        int saw_star = 0;
        int in_expr_stmt = 0;
        for (;;) {
          bk--;
          if (toks[bk].length == 0)
            continue;
          if (toks[bk].kind == CDD_TOKEN_SEMICOLON ||
              toks[bk].kind == CDD_TOKEN_LBRACE ||
              toks[bk].kind == CDD_TOKEN_RBRACE ||
              toks[bk].kind == CDD_TOKEN_COLON) {
            break;
          }
          if (toks[bk].kind == CDD_TOKEN_LPAREN) {
            if (toks[bk - 1].length == 3 &&
                memcmp(toks[bk - 1].start, "for", 3) == 0) {
              break;
            }
            in_expr_stmt = 1;
            break;
          }
          if (toks[bk].kind == CDD_TOKEN_STAR) {
            saw_star = 1;
            has_decl_spec = 1;
          } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                     (toks[bk].length == 5 &&
                      memcmp(toks[bk].start, "union", 5) == 0)) {
            saw_agg = 1;
            has_decl_spec = 1;
          } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_INT ||
                     toks[bk].kind == CDD_TOKEN_IDENTIFIER) {
            has_decl_spec = 1;
            if (!saw_agg && ctx_p->sem_env && toks[bk].length < 96) {
              char tnm[96];
              cdd_cst_symbol_t *tsym = NULL;
              memcpy(tnm, toks[bk].start, toks[bk].length);
              tnm[toks[bk].length] = '\0';
              rc = gnu_opt_scope_lookup(ctx_p->sem_env->global_scope, tnm,
                                        CDD_CST_SYMBOL_TYPEDEF, &tsym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (tsym && strchr(tsym->type_str, '*') == NULL &&
                  (strncmp(tsym->type_str, "struct ", 7) == 0 ||
                   strncmp(tsym->type_str, "union ", 6) == 0 ||
                   strchr(tsym->type_str, '[') != NULL)) {
                saw_agg = 1;
              }
            }
          }
        }
        if (has_decl_spec && !in_expr_stmt) {
          const char *zinit = (saw_agg && !saw_star) ? "{ 0 }" : "0";
          size_t wk;
          rc = replace_token_with_text(tree, &toks[rhs_s], CDD_TOKEN_NUMBER,
                                       zinit, strlen(zinit));
          if (rc != CDD_C_SUCCESS)
            return rc;
          for (wk = rhs_s + 1; wk <= rhs_e; wk++) {
            rc = replace_token_with_text(tree, &toks[wk], CDD_TOKEN_OTHER, "",
                                         0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rhs_e;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal worker pass standardizing GNU type, attribute, `#define`
 * keyword, `noreturn`, `weak`, `ifunc`, `vector_size`, and self-initialization
 * extensions in `tree`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @param[in,out] nr_tbl TU-wide tracked `noreturn` symbol table.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
gnu_standardize_types_inner(cdd_cst_tree_t *tree,
                            struct gnu_standardizer_ctx_t *ctx_p,
                            struct gnu_nr_table_t *nr_tbl) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int saw_variadic_macro = 0;
  int saw_fn_macro = 0;
  int top_is_msvc = 0;
  int top_is_legacy_msvc = 0;
  int top_msvc_ver = 0;
  int top_is_watcom = 0;
  int top_is_iso_c89 = 0;
  int top_is_iso_c99 = 0;
  int top_is_iso_c11 = 0;
  int top_with_awm = 0;
  int emitted_weak_helper = 0;
  char self_init_mac[96];

  self_init_mac[0] = '\0';
  if (ctx_p->config) {
    rc = gnu_is_msvc_target(ctx_p->config, &top_is_msvc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_is_strict_iso_c89(ctx_p->config, &top_is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
    top_msvc_ver = ctx_p->config->msvc_ver;
    top_is_legacy_msvc =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
         (top_msvc_ver > 0 && top_msvc_ver < 1928));
    top_is_watcom =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_WATCOM);
    top_is_iso_c99 =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
         ctx_p->config->target_c99 != 0);
    top_is_iso_c11 =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C11);
    top_with_awm = (ctx_p->config->with_auto_win_msvc != 0);
  }

  /* Lift unnamed `struct { ... }` / `union { ... }` inside `sizeof(...)` /
     `_Alignof(...)` (`MSVC C4116`, `dash/src/memalloc.h:76` `SHELL_ALIGN`) */
  rc = gnu_lift_sizeof_anon_aggregates(tree, top_is_msvc, top_is_iso_c89);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Seed `nr_tbl` from standard C/POSIX and included `-I`/local headers */
  if (ctx_p->config) {
    int act_v = (!top_is_iso_c89 && (!top_is_iso_c99 || top_with_awm)) ? 1 : 0;
    int act_nv =
        (!top_is_msvc && !top_is_iso_c89 && (!top_is_iso_c99 || top_with_awm))
            ? 1
            : 0;
    rc = gnu_collect_included_noreturns(tree, ctx_p->config, top_is_msvc, act_v,
                                        act_nv, nr_tbl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    if (tok->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *p = (const char *)tok->start;
      size_t len = tok->length;
      char *buf;
      rc = gnu_malloc(len + 1, (void **)&buf);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memcpy(buf, p, len);
      buf[len] = '\0';

      {
        char *id_start = buf;
        while (*id_start && *id_start != ' ' && *id_start != '\t')
          id_start++;
        while (*id_start == ' ' || *id_start == '\t')
          id_start++;

        if (*id_start) {
          char *id_end = id_start;
          while (isalnum((unsigned char)*id_end) || *id_end == '_')
            id_end++;

          /* Rewrite `#define noinline __attribute__((noinline))` on MSVC/C89 to
             avoid double `__declspec(__declspec(noinline))` (`C2485`) across
             multi-round macro + GNU lowering passes. */
          if ((id_end - id_start) == 8 &&
              memcmp(id_start, "noinline", 8) == 0 &&
              (*id_end == ' ' || *id_end == '\t')) {
            char *b_p = id_end;
            while (*b_p == ' ' || *b_p == '\t')
              b_p++;
            if ((strncmp(b_p, "__attribute__", 13) == 0 ||
                 strncmp(b_p, "__attribute", 11) == 0) &&
                strstr(b_p, "noinline") != NULL && ctx_p->config) {
              int ni_msvc = 0;
              int ni_c89 = 0;
              rc = gnu_is_msvc_target(ctx_p->config, &ni_msvc);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(buf);
                return rc;
              }
              rc = gnu_is_strict_iso_c89(ctx_p->config, &ni_c89);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(buf);
                return rc;
              }
              if (ni_msvc || ni_c89) {
                size_t nk;
                const char *ni_repl = ni_msvc ? "__declspec(noinline)" : "";
                for (nk = i + 1; nk < tree->base_tokens->size; nk++) {
                  cdd_token_t *ntk = &tree->base_tokens->tokens[nk];
                  if (ntk->kind == CDD_TOKEN_IDENTIFIER && ntk->length == 8 &&
                      memcmp(ntk->start, "noinline", 8) == 0) {
                    if (nk >= 2 &&
                        tree->base_tokens->tokens[nk - 1].kind ==
                            CDD_TOKEN_LPAREN &&
                        (tree->base_tokens->tokens[nk - 2].kind ==
                             CDD_TOKEN_LPAREN ||
                         (tree->base_tokens->tokens[nk - 2].length >= 10 &&
                          memcmp(tree->base_tokens->tokens[nk - 2].start,
                                 "__declspec", 10) == 0))) {
                      continue;
                    }
                    rc = replace_token_with_text(tree, ntk, ntk->kind, ni_repl,
                                                 strlen(ni_repl));
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(buf);
                      return rc;
                    }
                  }
                }
                rc =
                    replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE,
                                            "/* #define noinline */", 22);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(buf);
                  return rc;
                }
                C_CDD_FREE(buf);
                continue;
              }
            }
          }

          if (*id_end == '(') {
            char *lparen = id_end;
            char *rparen = strchr(lparen, ')');
            if (rparen) {
              char *ellipsis = strstr(lparen, "...");
              saw_fn_macro = 1;
              if (!ellipsis) {
                const char *cm = strchr(rparen + 1, ',');
                while (cm) {
                  const char *cp_q = cm + 1;
                  while (*cp_q == ' ' || *cp_q == '\t')
                    cp_q++;
                  if (cp_q[0] == '#' && cp_q[1] == '#') {
                    saw_variadic_macro = 1;
                    break;
                  }
                  cm = strchr(cm + 1, ',');
                }
              }
              if (ellipsis && ellipsis < rparen) {
                char *var_name = NULL;
                size_t var_len = 0;
                char *start_id = ellipsis;
                saw_variadic_macro = 1;
                while (isalnum((unsigned char)start_id[-1]) ||
                       start_id[-1] == '_') {
                  start_id--;
                }
                if (start_id < ellipsis) {
                  var_len = (size_t)(ellipsis - start_id);
                  rc = gnu_malloc(var_len + 1, (void **)&var_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  memcpy(var_name, start_id, var_len);
                  var_name[var_len] = '\0';
                } else {
                  rc = gnu_malloc(12, (void **)&var_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  memcpy(var_name, "__VA_ARGS__", 11);
                  var_name[11] = '\0';
                  var_len = 11;
                }

                {
                  size_t out_cap = len * 2 + 128;
                  char *out_buf;
                  char *out_p;
                  char *in_p;
                  rc = gnu_malloc(out_cap, (void **)&out_buf);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(var_name);
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  out_p = out_buf;
                  in_p = buf;

                  memcpy(out_p, in_p, (size_t)(start_id - in_p));
                  out_p += (start_id - in_p);
                  in_p = start_id;

                  memcpy(out_p, "...", 3);
                  out_p += 3;
                  in_p = ellipsis + 3;

                  memcpy(out_p, in_p, (size_t)((rparen + 1) - in_p));
                  out_p += (rparen + 1) - in_p;
                  in_p = rparen + 1;

                  while (*in_p) {
                    int matched = 0;
                    if (*in_p == ',') {
                      char *t = in_p + 1;
                      while (*t == ' ' || *t == '\t')
                        t++;
                      if (t[0] == '#' && t[1] == '#') {
                        t += 2;
                        while (*t == ' ' || *t == '\t')
                          t++;
                        if (strncmp(t, var_name, var_len) == 0 &&
                            !isalnum((unsigned char)t[var_len]) &&
                            t[var_len] != '_') {
                          const char *va_paste =
                              (ctx_p->config &&
                               (ctx_p->config->target_profile ==
                                    CDD_TARGET_PROFILE_WATCOM ||
                                ctx_p->config->with_auto_win_msvc))
                                  ? ", ##__VA_ARGS__"
                                  : ", __VA_ARGS__";
                          CDD_STRCPY(out_p, out_cap - (size_t)(out_p - out_buf),
                                     va_paste);
                          out_p += strlen(va_paste);
                          in_p = t + var_len;
                          matched = 1;
                        }
                      }
                    }
                    if (!matched && strncmp(in_p, var_name, var_len) == 0 &&
                        !isalnum((unsigned char)in_p[var_len]) &&
                        in_p[var_len] != '_' &&
                        !isalnum((unsigned char)in_p[-1]) && in_p[-1] != '_') {
                      CDD_STRCPY(out_p, out_cap - (size_t)(out_p - out_buf),
                                 "__VA_ARGS__");
                      out_p += strlen("__VA_ARGS__");
                      in_p += var_len;
                      matched = 1;
                    }

                    if (!matched) {
                      *out_p++ = *in_p++;
                    }
                  }
                  *out_p = '\0';
                  {
                    const char *pooled = NULL;
                    rc = cdd_pool_string_safe(tree, out_buf, &pooled);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(out_buf);
                      C_CDD_FREE(var_name);
                      C_CDD_FREE(buf);
                      return rc;
                    }
                    rc = replace_token_with_text(
                        tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                        (size_t)(out_p - out_buf));
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(out_buf);
                      C_CDD_FREE(var_name);
                      C_CDD_FREE(buf);
                      return rc;
                    }
                    C_CDD_FREE(out_buf);
                  }
                }
                C_CDD_FREE(var_name);
              }
            }
          }
        }
      }
      C_CDD_FREE(buf);
      rc = gnu_lower_define_keywords(
          tree, tok, top_is_msvc, top_is_legacy_msvc, top_msvc_ver,
          top_is_watcom, top_is_iso_c89, top_is_iso_c99, top_is_iso_c11,
          self_init_mac, sizeof(self_init_mac));
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___INT128) {
      int is_unsigned = 0;
      ctx_p->used_int128 = 1;
      if (i > 0) {
        cdd_token_t *prev = &tree->base_tokens->tokens[i - 1];
        if (prev->length == 8 && memcmp(prev->start, "unsigned", 8) == 0)
          is_unsigned = 1;
      }
      if (is_unsigned) {
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i - 1],
                                     CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_uint128_t", 13);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_int128_t", 12);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      /* Rewrite scalar literal initializers `= 10` / `= -5` to `{ lo, hi }` */
      {
        size_t ik = i + 1;
        while (ik < tree->base_tokens->size &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_SEMICOLON &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_LBRACE &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_RPAREN) {
          if (tree->base_tokens->tokens[ik].kind == CDD_TOKEN_ASSIGN) {
            if (ik + 2 < tree->base_tokens->size &&
                tree->base_tokens->tokens[ik + 1].kind == CDD_TOKEN_NUMBER &&
                tree->base_tokens->tokens[ik + 1].length < 32 &&
                (tree->base_tokens->tokens[ik + 2].kind == CDD_TOKEN_COMMA ||
                 tree->base_tokens->tokens[ik + 2].kind ==
                     CDD_TOKEN_SEMICOLON)) {
              char nchk[36];
              size_t clen = 0;
              int is_pint = 0;
              int fits_64 = 0;
              int exc_64 = 0;
              rc = gnu_strip_and_check_int_literal(
                  (const char *)tree->base_tokens->tokens[ik + 1].start,
                  tree->base_tokens->tokens[ik + 1].length, nchk, &clen,
                  &is_pint);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_pint) {
                rc = gnu_classify_num_literal(nchk, &fits_64, &exc_64);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (fits_64) {
                char ibuf[128];
                const char *ipooled = NULL;
                CDD_SNPRINTF(ibuf, sizeof(ibuf), "{ (uint64_t)(%s), 0 }", nchk);
                rc = cdd_pool_string_safe(tree, ibuf, &ipooled);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(
                    tree, &tree->base_tokens->tokens[ik + 1], CDD_TOKEN_OTHER,
                    ipooled, strlen(ipooled));
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            } else if (ik + 3 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[ik + 1].kind ==
                           CDD_TOKEN_MINUS &&
                       tree->base_tokens->tokens[ik + 2].kind ==
                           CDD_TOKEN_NUMBER &&
                       tree->base_tokens->tokens[ik + 2].length < 24 &&
                       (tree->base_tokens->tokens[ik + 3].kind ==
                            CDD_TOKEN_COMMA ||
                        tree->base_tokens->tokens[ik + 3].kind ==
                            CDD_TOKEN_SEMICOLON)) {
              char ibuf[128];
              const char *ipooled = NULL;
              CDD_SNPRINTF(
                  ibuf, sizeof(ibuf), "{ (uint64_t)(-(int64_t)(%.*s)), %s }",
                  (int)tree->base_tokens->tokens[ik + 2].length,
                  (const char *)tree->base_tokens->tokens[ik + 2].start,
                  is_unsigned ? "(uint64_t)(-(int64_t)1)" : "-1");
              rc = cdd_pool_string_safe(tree, ibuf, &ipooled);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(
                  tree, &tree->base_tokens->tokens[ik + 1], CDD_TOKEN_OTHER,
                  ipooled, strlen(ipooled));
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[ik + 2],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          ik++;
        }
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD__DECIMAL32 ||
               tok->kind == CDD_TOKEN_KEYWORD__FRACT) {
      rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "float", 5);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD__DECIMAL64 ||
               tok->kind == CDD_TOKEN_KEYWORD__DECIMAL128 ||
               tok->kind == CDD_TOKEN_KEYWORD__ACCUM) {
      rc =
          replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "double", 6);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___FP16 ||
               tok->kind == CDD_TOKEN_KEYWORD__FLOAT16 ||
               tok->kind == CDD_TOKEN_KEYWORD___BF16) {
      rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "uint16_t",
                                   8);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___COMPLEX__) {
      /* `__complex__ int` -> `struct { int real, imag; }` */
      if (i + 1 < tree->base_tokens->size) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "struct { %.*s real, imag; } ",
                     (int)next_tok->length, (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___REAL__) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "%.*s.real ", (int)next_tok->length,
                     (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___IMAG__) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "%.*s.imag ", (int)next_tok->length,
                     (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD_TYPEOF ||
               (tok->kind == CDD_TOKEN_IDENTIFIER &&
                ((tok->length == 8 && memcmp(tok->start, "__typeof", 8) == 0) ||
                 (tok->length == 15 &&
                  memcmp(tok->start, "__typeof_unqual", 15) == 0)))) {
      int is_unqual =
          (tok->length == 13 || tok->length == 15 || tok->length == 17);
      if (ctx_p->config &&
          ctx_p->config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
          ctx_p->config->msvc_ver >= 1939 && !ctx_p->config->target_c89 &&
          !ctx_p->config->target_c99) {
        const char *kw = is_unqual ? "typeof_unqual" : "typeof";
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_KEYWORD_TYPEOF, kw,
                                     strlen(kw));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      if (i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rparen_idx = 0;
        int paren_depth = 0;
        size_t j;
        for (j = i + 1; j < tree->base_tokens->size; j++) {
          if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_LPAREN)
            paren_depth++;
          else if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_RPAREN) {
            paren_depth--;
            if (paren_depth == 0) {
              rparen_idx = j;
              break;
            }
          }
        }
        if (rparen_idx > 0) {
          size_t num_inner = rparen_idx - (i + 1) - 1;
          cdd_token_t *inner = &tree->base_tokens->tokens[i + 2];
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char eval_buf[512];
          int is_type_expr = 0;
          int has_unmatched_bracket = 0;
          size_t k;
          int b_depth = 0;

          for (k = 0; k < num_inner; k++) {
            if (inner[k].kind == CDD_TOKEN_LBRACKET)
              b_depth++;
            else if (inner[k].kind == CDD_TOKEN_RBRACKET)
              b_depth--;
          }
          if (b_depth != 0)
            has_unmatched_bracket = 1;

          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;

          eval_buf[0] = '\0';
          if (!has_unmatched_bracket && num_inner > 0) {
            int ev_ok = 0;
            rc = gnu_opt_eval_type_scoped(
                ctx_p, owning_node, inner, num_inner,
                is_unqual ? CDD_CST_TYPE_MODE_UNQUAL : CDD_CST_TYPE_MODE_EXACT,
                eval_buf, sizeof(eval_buf), &is_type_expr, &ev_ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!ev_ok)
              eval_buf[0] = '\0';
          }

          {
            char *lb_in_eval = strchr(eval_buf, '[');

            if (!has_unmatched_bracket && eval_buf[0] != '\0' && !lb_in_eval &&
                !is_type_expr) {
              char snip[540];
              CDD_SNPRINTF(snip, sizeof(snip), "%s ", eval_buf);
              rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                         (rparen_idx - i) + 1, snip);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else {
              /* Parse CST declarator or evaluated array type into base + dims
               */
              char base[512];
              char arr_dims[512];
              char *bp = base;
              char *ap = arr_dims;
              size_t first_lbracket = num_inner;
              int has_matching_rbracket = 0;

              base[0] = '\0';
              arr_dims[0] = '\0';

              if (!has_unmatched_bracket && lb_in_eval && !is_type_expr) {
                size_t b_len = (size_t)(lb_in_eval - eval_buf);
                memcpy(base, eval_buf, b_len);
                base[b_len] = ' ';
                base[b_len + 1] = '\0';
                CDD_SNPRINTF(arr_dims, sizeof(arr_dims), "%s", lb_in_eval);
                has_matching_rbracket = 1;
              } else {
                for (k = 0; k < num_inner; k++) {
                  if (inner[k].kind == CDD_TOKEN_LBRACKET &&
                      first_lbracket == num_inner) {
                    first_lbracket = k;
                  } else if (inner[k].kind == CDD_TOKEN_RBRACKET) {
                    has_matching_rbracket = 1;
                  }
                }
                if (has_unmatched_bracket)
                  has_matching_rbracket = 0;

                for (k = 0; k < num_inner; k++) {
                  int is_qual = 0;
                  if (inner[k].kind == CDD_TOKEN_IDENTIFIER) {
                    if ((inner[k].length == 5 &&
                         memcmp(inner[k].start, "const", 5) == 0) ||
                        (inner[k].length == 8 &&
                         memcmp(inner[k].start, "volatile", 8) == 0) ||
                        (inner[k].length == 8 &&
                         memcmp(inner[k].start, "restrict", 8) == 0)) {
                      is_qual = 1;
                    }
                  }
                  if (is_unqual && is_qual) {
                    continue;
                  }
                  if (has_matching_rbracket && k >= first_lbracket) {
                    memcpy(ap, inner[k].start, inner[k].length);
                    ap += inner[k].length;
                  } else {
                    if (bp != base && inner[k].kind != CDD_TOKEN_STAR) {
                      *bp++ = ' ';
                    }
                    memcpy(bp, inner[k].start, inner[k].length);
                    bp += inner[k].length;
                  }
                }
                *bp++ = ' ';
                *bp = '\0';
                *ap = '\0';
              }

              if (has_matching_rbracket) {
                char snip[1280];
                int cur_arr_idx = ctx_p->typeof_arr_idx++;
                CDD_SNPRINTF(snip, sizeof(snip),
                             "typedef %s__cdd_typeof_arr_%d%s; "
                             "__cdd_typeof_arr_%d ",
                             base, cur_arr_idx, arr_dims, cur_arr_idx);
                rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                           (rparen_idx - i) + 1, snip);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              } else {
                rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                           (rparen_idx - i) + 1, base);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
            for (k = i; k <= rparen_idx; k++) {
              tree->base_tokens->tokens[k].kind = CDD_TOKEN_OTHER;
            }
            i = rparen_idx;
          }
        }
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___AUTO_TYPE) {
      size_t child_idx;
      cdd_cst_node_t *owning_node = NULL;
      rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
      if (rc != CDD_C_SUCCESS)
        return rc;
      {
        /* __auto_type inference: search forward for = and infer full RHS */
        size_t j;
        char auto_buf[256];
        char snip[280];
        const char *inferred = "int";
        auto_buf[0] = '\0';
        for (j = i + 1;
             j < tree->base_tokens->size &&
             tree->base_tokens->tokens[j].kind != CDD_TOKEN_SEMICOLON;
             j++) {
          if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_ASSIGN) {
            size_t rhs_end = j + 1;
            int d = 0;
            while (rhs_end < tree->base_tokens->size) {
              enum cdd_token_kind_t rk =
                  tree->base_tokens->tokens[rhs_end].kind;
              if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET ||
                  rk == CDD_TOKEN_LBRACE)
                d++;
              else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET ||
                       rk == CDD_TOKEN_RBRACE) {
                if (d == 0)
                  break;
                d--;
              } else if (d == 0 &&
                         (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA)) {
                break;
              }
              rhs_end++;
            }
            if (rhs_end > j + 1) {
              int is_tn = 0;
              int ev_ok = 0;
              rc = gnu_opt_eval_type_scoped(
                  ctx_p, owning_node, &tree->base_tokens->tokens[j + 1],
                  rhs_end - (j + 1), CDD_CST_TYPE_MODE_RVALUE, auto_buf,
                  sizeof(auto_buf), &is_tn, &ev_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ev_ok && !is_tn) {
                inferred = auto_buf;
              }
            }
            break;
          }
        }
        CDD_SNPRINTF(snip, sizeof(snip), "%s ", inferred);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
      }
    } else if (tok->kind == CDD_TOKEN_STRING || tok->kind == CDD_TOKEN_CHAR) {
      rc = gnu_lower_esc_e_token(tree, tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_OTHER && tok->length >= 8 &&
               tok->start[0] == '#') {
      const char *wp = (const char *)tok->start + 1;
      size_t rem = tok->length - 1;
      while (rem > 0 && (*wp == ' ' || *wp == '\t')) {
        wp++;
        rem--;
      }
      if (rem >= 7 && memcmp(wp, "warning", 7) == 0 &&
          (rem == 7 || !isalnum((unsigned char)wp[7]))) {
        int is_msvc = 0;
        int is_iso_c89 = 0;
        if (ctx_p->config) {
          rc = gnu_is_msvc_target(ctx_p->config, &is_msvc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (is_msvc || is_iso_c89) {
          const char *msg = wp + 7;
          size_t mlen = rem - 7;
          char wbuf[512];
          const char *pooled_w = NULL;
          while (mlen > 0 && (*msg == ' ' || *msg == '\t')) {
            msg++;
            mlen--;
          }
          while (mlen > 0 && (msg[mlen - 1] == '\n' || msg[mlen - 1] == '\r' ||
                              msg[mlen - 1] == ' ' || msg[mlen - 1] == '\t')) {
            mlen--;
          }
          if (mlen >= 2 && msg[0] == '"' && msg[mlen - 1] == '"') {
            msg++;
            mlen -= 2;
          }
          if (is_msvc) {
            CDD_SNPRINTF(wbuf, sizeof(wbuf),
                         "#pragma message(\"warning: %.*s\")", (int)mlen, msg);
          } else {
            CDD_SNPRINTF(wbuf, sizeof(wbuf), "/* #warning %.*s */", (int)mlen,
                         msg);
          }
          rc = cdd_pool_string_safe(tree, wbuf, &pooled_w);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, tok->kind, pooled_w,
                                       strlen(pooled_w));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (tok->kind == CDD_TOKEN_NUMBER) {
      char buf[256];
      size_t copy_len = tok->length < 255 ? tok->length : 255;
      const char *u64_sfx = (ctx_p->config && ctx_p->config->msvc_ver > 0 &&
                             ctx_p->config->msvc_ver < 1400)
                                ? "UI64"
                                : "ULL";
      memcpy(buf, tok->start, copy_len);
      buf[copy_len] = '\0';
      if (copy_len >= 3 && buf[0] == '0' && (buf[1] == 'b' || buf[1] == 'B')) {
        uint64_t high = 0;
        uint64_t low = 0;
        size_t sfx_idx = 2;
        rc = cdd_parse_bin_128_literal(buf, copy_len, &high, &low);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (sfx_idx < copy_len &&
               (buf[sfx_idx] == '0' || buf[sfx_idx] == '1' ||
                buf[sfx_idx] == '\'')) {
          sfx_idx++;
        }
        if (high == 0) {
          char hex_buf[128];
          char sfx_buf[16];
          const char *pooled_hex = NULL;
          size_t sl = copy_len - sfx_idx;
          if (sl >= sizeof(sfx_buf))
            sl = sizeof(sfx_buf) - 1;
          memcpy(sfx_buf, buf + sfx_idx, sl);
          sfx_buf[sl] = '\0';
          if (ctx_p->config && ctx_p->config->msvc_ver > 0 &&
              ctx_p->config->msvc_ver < 1400) {
            if (strcmp(sfx_buf, "ULL") == 0 || strcmp(sfx_buf, "ull") == 0)
              CDD_SNPRINTF(sfx_buf, sizeof(sfx_buf), "UI64");
            else if (strcmp(sfx_buf, "LL") == 0 || strcmp(sfx_buf, "ll") == 0)
              CDD_SNPRINTF(sfx_buf, sizeof(sfx_buf), "I64");
          }
          if ((low >> 32) != 0) {
            CDD_SNPRINTF(hex_buf, sizeof(hex_buf), "0x%lx%08lx%s",
                         (unsigned long)(low >> 32),
                         (unsigned long)(low & 0xFFFFFFFFUL), sfx_buf);
          } else {
            CDD_SNPRINTF(hex_buf, sizeof(hex_buf), "0x%lx%s",
                         (unsigned long)low, sfx_buf);
          }
          rc = cdd_pool_string_safe(tree, hex_buf, &pooled_hex);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, CDD_TOKEN_NUMBER, pooled_hex,
                                       strlen(pooled_hex));
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        /* >64-bit binary literal falls through to cdd_make_uint128 */
        ctx_p->used_int128 = 1;
        {
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char snip[280];
          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(snip, sizeof(snip),
                       "cdd_make_uint128(0x%08lx%08lx%s, 0x%08lx%08lx%s)",
                       (unsigned long)(high >> 32),
                       (unsigned long)(high & 0xFFFFFFFFUL), u64_sfx,
                       (unsigned long)(low >> 32),
                       (unsigned long)(low & 0xFFFFFFFFUL), u64_sfx);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tok->kind = CDD_TOKEN_OTHER;
        }
      } else {
        char clean_num[256];
        size_t clean_len = 0;
        int is_plain_int = 0;
        int fits_64 = 0;
        int exc_64 = 0;
        rc = gnu_strip_and_check_int_literal(buf, copy_len, clean_num,
                                             &clean_len, &is_plain_int);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_plain_int) {
          rc = gnu_classify_num_literal(clean_num, &fits_64, &exc_64);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (exc_64) {
          /* Exceeds 64-bit */
          uint64_t high = 0, low = 0;
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char snip[280];
          ctx_p->used_int128 = 1;
          if (clean_num[0] == '0' &&
              (clean_num[1] == 'x' || clean_num[1] == 'X')) {
            rc = cdd_parse_hex_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = cdd_parse_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(snip, sizeof(snip),
                       "cdd_make_uint128(0x%08lx%08lx%s, 0x%08lx%08lx%s)",
                       (unsigned long)(high >> 32),
                       (unsigned long)(high & 0xFFFFFFFF), u64_sfx,
                       (unsigned long)(low >> 32),
                       (unsigned long)(low & 0xFFFFFFFF), u64_sfx);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tok->kind = CDD_TOKEN_OTHER;
        } else if (fits_64 && clean_len >= 10 && clean_num[0] >= '1' &&
                   ctx_p->config &&
                   (ctx_p->config->msvc_ver > 0 ||
                    ctx_p->config->target_profile ==
                        CDD_TARGET_PROFILE_MSVC_MODERN ||
                    ctx_p->config->target_profile ==
                        CDD_TARGET_PROFILE_MSVC_LEGACY ||
                    ctx_p->config->with_auto_win_msvc)) {
          size_t di = 0;
          while (di < clean_len && isdigit((unsigned char)clean_num[di]))
            di++;
          if (di == clean_len) {
            uint64_t high = 0, low = 0;
            uint64_t min_s64 = ((uint64_t)1UL) << 31;
            uint64_t max_s64 =
                (((uint64_t)0x7FFFFFFFUL) << 32) | (uint64_t)0xFFFFFFFFUL;
            rc = cdd_parse_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (low >= min_s64 && low <= max_s64) {
              char s64_buf[272];
              const char *pooled_s64 = NULL;
              const char *s64_sfx = (ctx_p->config->msvc_ver > 0 &&
                                     ctx_p->config->msvc_ver < 1400)
                                        ? "I64"
                                        : "LL";
              CDD_SNPRINTF(s64_buf, sizeof(s64_buf), "%s%s", clean_num,
                           s64_sfx);
              rc = cdd_pool_string_safe(tree, s64_buf, &pooled_s64);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, tok, CDD_TOKEN_NUMBER,
                                           pooled_s64, strlen(pooled_s64));
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    } else if (tok->kind == CDD_TOKEN_IDENTIFIER &&
               ((tok->length == 13 &&
                 memcmp(tok->start, "__attribute__", 13) == 0) ||
                (tok->length == 11 &&
                 memcmp(tok->start, "__attribute", 11) == 0))) {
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
              } else if (ptk->kind == CDD_TOKEN_LPAREN) {
                size_t pv2 = pv - 1;
                if (pv2 > 0 &&
                    tree->base_tokens->tokens[pv2 - 1].length == 10 &&
                    memcmp(tree->base_tokens->tokens[pv2 - 1].start,
                           "__declspec", 10) == 0) {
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
            rc =
                gnu_is_preproc_tok(&tree->base_tokens->tokens[nx_d], &nx_is_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (nx_is_pp) {
              emit_in_place_before_pp = 1;
            } else {
              decl_idx = nx_d;
            }
          }
          rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                        tree->base_tokens->size, decl_idx,
                                        &dinfo);
          if (rc != CDD_C_SUCCESS)
            return rc;

          /* Check if single `cleanup(fn)` / `__cleanup__(fn)`: leave for
             `gnu_standardize_unroll_ctx`. */
          {
            char anm0[64];
            rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                    tree->base_tokens->tokens[i + 3].length,
                                    anm0, sizeof(anm0));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (strcmp(anm0, "cleanup") == 0)
              has_cleanup_only = 1;
          }
          if (has_cleanup_only)
            continue;

          /* Preserve exact legacy single-arg `aligned(N)` CST splice on
             default non-MSVC, non-C89/C99 object declarations so existing
             node-OOM tests hold while excluding typedefs, functions, and
             tag-only struct/union declarations (`7c`). */
          if (!is_msvc && !is_iso_c89 && !is_iso_c99 && !inside_declspec &&
              !emit_in_place_before_pp && !dinfo.is_typedef &&
              !dinfo.is_fn_decl && !dinfo.is_tag_only_agg && !prev_is_agg_kw &&
              attr_end == i + 8 &&
              tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_LPAREN &&
              tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_RPAREN) {
            char anm_al[64];
            rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                    tree->base_tokens->tokens[i + 3].length,
                                    anm_al, sizeof(anm_al));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (strcmp(anm_al, "aligned") == 0) {
              size_t child_idx;
              cdd_cst_node_t *owning_node = NULL;
              char snip[160];
              rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
              if (rc != CDD_C_SUCCESS)
                return rc;
              CDD_SNPRINTF(
                  snip, sizeof(snip), "_Alignas(%.*s)",
                  (int)tree->base_tokens->tokens[i + 5].length,
                  (const char *)tree->base_tokens->tokens[i + 5].start);
              rc =
                  gnu_splice_snippet_at(tree, &owning_node, child_idx, 9, snip);
              if (rc != CDD_C_SUCCESS)
                return rc;
              tok->kind = CDD_TOKEN_OTHER;
              i = attr_end;
              continue;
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
                rc = gnu_norm_attr_name(at->start, at->length, aname,
                                        sizeof(aname));
                if (rc != CDD_C_SUCCESS)
                  return rc;

                if (strcmp(aname, "packed") == 0) {
                  size_t push_idx = decl_idx;
                  size_t k_semi;
                  size_t found_semi = tree->base_tokens->size;
                  int bd = 0;
                  rc = gnu_prepend_tok(tree,
                                       &tree->base_tokens->tokens[push_idx],
                                       "\n#pragma pack(push, 1)\n");
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  for (k_semi = i; k_semi < tree->base_tokens->size; k_semi++) {
                    if (tree->base_tokens->tokens[k_semi].kind ==
                        CDD_TOKEN_LBRACE)
                      bd++;
                    else if (tree->base_tokens->tokens[k_semi].kind ==
                             CDD_TOKEN_RBRACE)
                      bd--;
                    else if (bd == 0 &&
                             tree->base_tokens->tokens[k_semi].kind ==
                                 CDD_TOKEN_SEMICOLON) {
                      found_semi = k_semi;
                      rc = gnu_append_tok(tree,
                                          &tree->base_tokens->tokens[k_semi],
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
                  int al_all_digits = 1;
                  int al_truncated = 0;
                  int al_is_msvc_const = 0;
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
                      if (tree->base_tokens->tokens[av_e].kind ==
                          CDD_TOKEN_LPAREN)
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
                      unsigned long eval_al = 0;
                      rc = gnu_eval_align_tokens(
                          tree, ctx_p->config, &tree->base_tokens->tokens[av_s],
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
                      CDD_SNPRINTF(dspec, sizeof(dspec),
                                   "__declspec(align(%s)) ", al_val);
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
                        CDD_SNPRINTF(al_sp, sizeof(al_sp),
                                     "__declspec(align(%s))", al_val);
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
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "_Alignas(%s)", al_val);
                      inline_repl = inline_dyn;
                    } else {
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "/* aligned(%s) */", al_val);
                      inline_repl = inline_dyn;
                    }
                  } else if (is_iso_c99 ||
                             (is_iso_c11 && dinfo.is_tag_only_agg)) {
                    CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                 "__attribute__((__aligned__(%s)))", al_val);
                    inline_repl = inline_dyn;
                  } else if (is_iso_c89 || dinfo.is_tag_only_agg) {
                    CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                 "/* aligned(%s) */", al_val);
                    inline_repl = inline_dyn;
                  } else if (prev_is_agg_kw) {
                    char aspec[192];
                    CDD_SNPRINTF(aspec, sizeof(aspec), "_Alignas(%s) ", al_val);
                    rc = gnu_prepend_tok(
                        tree, &tree->base_tokens->tokens[decl_idx], aspec);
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
                    rc = gnu_nr_add(nr_tbl, (const char *)fnt->start,
                                    fnt->length, dinfo.is_void_fn, act_nr);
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
                      rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                           &idyn_w, 1, "__declspec(noreturn)",
                                           20);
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
                    rc = gnu_prepend_tok(tree,
                                         &tree->base_tokens->tokens[decl_idx],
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
                      rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                           &idyn_w, 1, "__declspec(noinline)",
                                           20);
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
                      while (ek < tree->base_tokens->size &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_LPAREN &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_SEMICOLON &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_LBRACE) {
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
                    for (ki = scan_start_ai < i ? scan_start_ai : i;
                         ki < scan_lim; ki++) {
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
                        rc = replace_token_with_text(tree, itk, itk->kind, "",
                                                     0);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      }
                    }
                    if (emit_in_place_before_pp || !dinfo.is_fn_decl ||
                        i < dinfo.fn_lparen_idx) {
                      rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                           &idyn_w, 1, "__forceinline", 13);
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
                    if (tree->base_tokens->tokens[da_e].kind ==
                            CDD_TOKEN_RPAREN &&
                        da_e > item_s + 2) {
                      rc = gnu_tokens_to_str(
                          &tree->base_tokens->tokens[item_s + 2],
                          da_e - (item_s + 2), dep_arg, sizeof(dep_arg));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                  if (inside_declspec) {
                    if (dep_arg[0] != '\0' &&
                        (top_msvc_ver == 0 || top_msvc_ver >= 1400)) {
                      idyn_w += (size_t)CDD_SNPRINTF(
                          inline_dyn + idyn_w, sizeof(inline_dyn) - idyn_w,
                          "deprecated(%s)", dep_arg);
                      inline_repl = inline_dyn;
                    } else {
                      inline_repl = "deprecated";
                    }
                    did_action = 1;
                  } else if (is_msvc) {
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
                      rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                           &idyn_w, 1, dep_spec,
                                           strlen(dep_spec));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = inline_dyn;
                    } else {
                      ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                                   sizeof(lead_dspec) - ld_w,
                                                   "%s ", dep_spec);
                      inline_repl = "";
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
                        rc = gnu_buf_cat_len(inline_dyn, sizeof(inline_dyn),
                                             &idyn_w, 1, "__declspec(restrict)",
                                             20);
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
                      rc = gnu_buf_cat_len(
                          inline_dyn, sizeof(inline_dyn), &idyn_w, 1,
                          "__declspec(no_sanitize_address)", 31);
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
                  const cdd_token_t *ast =
                      &tree->base_tokens->tokens[item_s + 2];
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
                  const cdd_token_t *ist =
                      &tree->base_tokens->tokens[item_s + 2];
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
                } else if (strcmp(aname, "warn_unused_result") == 0 &&
                           is_msvc) {
                  ld_w += (size_t)CDD_SNPRINTF(lead_dspec + ld_w,
                                               sizeof(lead_dspec) - ld_w,
                                               "_Check_return_ ");
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "format") == 0 &&
                           item_s + 4 < item_e) {
                  char archetype[32];
                  cdd_token_t *arch_t = &tree->base_tokens->tokens[item_s + 2];
                  rc = gnu_norm_attr_name(arch_t->start, arch_t->length,
                                          archetype, sizeof(archetype));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (is_msvc && strcmp(archetype, "printf") == 0 &&
                      tree->base_tokens->tokens[item_s + 4].kind ==
                          CDD_TOKEN_NUMBER) {
                    char fnum[16];
                    size_t fl = tree->base_tokens->tokens[item_s + 4].length;
                    if (fl >= sizeof(fnum))
                      fl = sizeof(fnum) - 1;
                    memcpy(fnum, tree->base_tokens->tokens[item_s + 4].start,
                           fl);
                    fnum[fl] = '\0';
                    rc = gnu_inject_printf_sal(tree, decl_idx, attr_end,
                                               atoi(fnum));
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
                  rc = gnu_emit_msvc_crt_xcu(
                      tree, decl_idx, attr_end,
                      strcmp(aname, "destructor") == 0 ? 1 : 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "vector_size") == 0) {
                  if (item_s + 2 < item_e &&
                      tree->base_tokens->tokens[item_s + 1].kind ==
                          CDD_TOKEN_LPAREN) {
                    size_t ve = item_e - 1;
                    if (tree->base_tokens->tokens[ve].kind ==
                            CDD_TOKEN_RPAREN &&
                        ve > item_s + 2) {
                      rc = gnu_tokens_to_str(
                          &tree->base_tokens->tokens[item_s + 2],
                          ve - (item_s + 2), vec_sz_expr, sizeof(vec_sz_expr));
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
              i = (dinfo.end_idx < tree->base_tokens->size) ? dinfo.end_idx
                                                            : attr_end;
              continue;
            }

            if (vec_sz_expr[0] != '\0' && ctx_p->config != NULL) {
              rc = gnu_apply_vector_size(tree, &dinfo, decl_idx, i, attr_end,
                                         vec_sz_expr, is_msvc, is_iso_c89,
                                         top_is_iso_c11, &handled_entire_decl);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (handled_entire_decl) {
                i = attr_end;
                continue;
              }
            }

            if (has_weak_attr || alias_target[0] != '\0') {
              char wk_repl[256];
              rc = gnu_apply_weak_or_alias(
                  tree, &dinfo, decl_idx, i, attr_end, is_msvc, is_iso_c89,
                  has_weak_attr, has_noinline_attr, alias_target,
                  &emitted_weak_helper, wk_repl, sizeof(wk_repl));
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
                rc = gnu_needs_newline_after_prev_preproc(tree, tok,
                                                          &need_nl_pre);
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
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[wipe],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (attr_end + 1 < tree->base_tokens->size) {
                int next_is_pp = 0;
                rc = gnu_is_preproc_tok(
                    &tree->base_tokens->tokens[attr_end + 1], &next_is_pp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (next_is_pp && !has_nl_to_pp) {
                  int prev_pp_nl = 0;
                  rc = gnu_needs_newline_after_prev_preproc(
                      tree, &tree->base_tokens->tokens[attr_end + 1],
                      &prev_pp_nl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!prev_pp_nl) {
                    rc = gnu_append_tok(
                        tree, &tree->base_tokens->tokens[attr_end], "\n");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
              }
            }
            i = attr_end;
          }
        }
      }
    }
  }

  if ((saw_variadic_macro || saw_fn_macro) && ctx_p->config) {
    int is_iso_c89 = 0;
    rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_iso_c89) {
      int did_macro_expand = 0;
      if (saw_variadic_macro) {
        rc = cdd_transform_macros(tree, ctx_p->config);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = gnu_expand_c89_macros(tree, &did_macro_expand);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (did_macro_expand) {
        rc = cdd_cst_reparse_in_place(tree);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ctx_p->sem_env) {
          cdd_c_error_t free_rc = cdd_cst_scope_env_free(ctx_p->sem_env);
          ctx_p->sem_env = NULL;
          rc = cdd_c_keep_err(free_rc, cdd_cst_build_semantic_info_ex(
                                           tree, ctx_p->config->include_dirs,
                                           ctx_p->config->num_include_dirs,
                                           &ctx_p->sem_env));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  {
    int bsd_msvc = 0;
    int bsd_c89 = 0;
    if (ctx_p->config) {
      rc = gnu_is_msvc_target(ctx_p->config, &bsd_msvc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_is_strict_iso_c89(ctx_p->config, &bsd_c89);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc =
        gnu_standardize_bsd_and_escapes(tree, ctx_p->config, bsd_msvc, bsd_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  /* Lower `restrict` / `__restrict` / `__restrict__` and GCC `T x = x;` */
  rc = gnu_lower_restrict_and_self_init(tree, ctx_p, top_is_msvc, top_is_watcom,
                                        top_is_iso_c89, top_is_iso_c99,
                                        top_is_iso_c11, self_init_mac);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Normalize standalone `_Noreturn` placement and synthesize fallback
     `__assume(0);` / `return (T)0;` after terminal `noreturn` calls */
  rc = gnu_normalize_noreturn_and_callers(tree, top_is_msvc, top_is_iso_c89,
                                          top_is_iso_c99, top_with_awm, nr_tbl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU type and macro extensions (named variadic macros,
 * `__int128`, decimal/half floats, `__complex__`, `typeof`, `__auto_type`, and
 * `__attribute__`) using semantic context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_types_ctx(cdd_cst_tree_t *tree,
                                        struct gnu_standardizer_ctx_t *gctx) {
  struct gnu_standardizer_ctx_t local_ctx;
  struct gnu_standardizer_ctx_t *ctx_p = gctx;
  struct gnu_nr_table_t nr_tbl;
  cdd_c_error_t rc;

  if (!ctx_p) {
    memset(&local_ctx, 0, sizeof(local_ctx));
    ctx_p = &local_ctx;
  }
  memset(&nr_tbl, 0, sizeof(nr_tbl));
  rc = gnu_standardize_types_inner(tree, ctx_p, &nr_tbl);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(nr_tbl.items);
    return rc;
  }
  C_CDD_FREE(nr_tbl.items);
  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU type and macro extensions without external context.
 *
 * @param[in,out] tree CST tree to transform.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_types(cdd_cst_tree_t *tree) {
  return gnu_standardize_types_ctx(tree, NULL);
}
