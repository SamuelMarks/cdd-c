/**
 * @file macros_rewrite.c
 * @brief `#include_next` path resolution, GNU variadic / empty-asm barrier
 * `#define` normalization, and CST call/object macro site rewriting.
 */

/* clang-format off */
#include "transformers/macros/macros_internal.h"
/* clang-format on */

/* Checks whether `s` begins with standalone `__VA_ARGS__`. */
cdd_c_error_t cdd_macro_is_va_args_tail(const char *s, int *out_ok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok =
      (strncmp(s, "__VA_ARGS__", 11) == 0 && !MACRO_IS_ALNUM(s[11])) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether a macro body carries GNU/C99 extensions that must be
 * lowered at AST expansion sites (`({ ... })`, `__attribute__`, `_Pragma`,
 * inline `asm`, compound literals, or `(Param)` compound-literal prefixes).
 *
 * @param[in] def Parsed macro definition candidate.
 * @param[out] out_is_ext Receives 1 if macro should be selectively expanded.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t
macro_check_is_extension_body(struct cdd_ext_macro_def_t *def,
                              int *out_is_ext) {
  const char *b = def->body;
  size_t blen = strlen(b);
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ext = 0;
  def->is_cast_prefix = 0;
  if (blen == 0)
    return CDD_C_SUCCESS;

  {
    static const char *const k_ext_needles[] = {"({",
                                                "__attribute",
                                                "_Pragma",
                                                "__asm",
                                                "asm volatile",
                                                "asm __volatile",
                                                "asm(",
                                                "__packed",
                                                "__aligned",
                                                "__alignof",
                                                "((void *)",
                                                "(void *)(unsigned long)",
                                                "(void *)(long)"};
    size_t ni;
    size_t n_needles = def->is_arch_conditional
                           ? 10u
                           : (sizeof(k_ext_needles) / sizeof(k_ext_needles[0]));
    for (ni = 0; ni < n_needles; ni++) {
      if (strstr(b, k_ext_needles[ni]) != NULL) {
        *out_is_ext = 1;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* GNU `, ##__VA_ARGS__` empty-variadic comma elision extension */
  if (def->is_variadic) {
    const char *hh = strstr(b, "##");
    while (hh != NULL) {
      const char *vp = hh + 2;
      int is_va = 0;
      while (*vp == ' ' || *vp == '\t')
        vp++;
      rc = cdd_macro_is_va_args_tail(vp, &is_va);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_va) {
        *out_is_ext = 1;
        return CDD_C_SUCCESS;
      }
      hh = strstr(hh + 2, "##");
    }
  }

  /* Compound literal inside macro body: `&(const T){ ... }` or `(T){ ... }` */
  {
    const char *rp = strchr(b, ')');
    while (rp != NULL) {
      const char *q = rp + 1;
      while (*q == ' ' || *q == '\t')
        q++;
      if (*q == '{') {
        const char *lp = rp;
        int pd = 1;
        while (lp > b && pd > 0) {
          lp--;
          if (*lp == ')')
            pd++;
          else if (*lp == '(')
            pd--;
        }
        if (pd == 0) {
          const char *pre = lp;
          while (pre > b && (pre[-1] == ' ' || pre[-1] == '\t'))
            pre--;
          if (pre == b ||
              (pre[-1] != ')' &&
               !(isalnum((unsigned char)pre[-1]) || pre[-1] == '_'))) {
            *out_is_ext = 1;
            return CDD_C_SUCCESS;
          } else {
            const char *ws = pre;
            while (ws > b && (isalnum((unsigned char)ws[-1]) || ws[-1] == '_'))
              ws--;
            if ((size_t)(pre - ws) == 6 && memcmp(ws, "return", 6) == 0) {
              *out_is_ext = 1;
              return CDD_C_SUCCESS;
            }
          }
        }
      }
      rp = strchr(rp + 1, ')');
    }
  }

  /* Cast-prefix macro `#define LITERAL(T) (T)` used before `{ ... }` */
  if (def->is_func && def->num_params == 1 && !def->is_variadic &&
      b[0] == '(' && b[blen - 1] == ')') {
    char inner[64];
    size_t k = 1;
    size_t iw = 0;
    while (b[k] == ' ' || b[k] == '\t')
      k++;
    while (b[k] != ')' && b[k] != ' ' && b[k] != '\t' &&
           iw + 1 < sizeof(inner)) {
      inner[iw++] = b[k++];
    }
    inner[iw] = '\0';
    while (b[k] == ' ' || b[k] == '\t')
      k++;
    if (k + 1 == blen && strcmp(inner, def->params[0]) == 0) {
      def->is_cast_prefix = 1;
      *out_is_ext = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `def->body` references any non-parameter, non-keyword
 * identifier that could resolve transitively to an extension macro.
 *
 * @param[in] def Parsed macro definition candidate.
 * @param[out] out_has_ref Receives 1 if an external identifier is referenced.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
macro_body_has_ext_ref(const struct cdd_ext_macro_def_t *def,
                       int *out_has_ref) {
  static const char *const k_c_kws[] = {
      "do",     "while",  "if",     "else",       "for",   "return",
      "sizeof", "void",   "char",   "short",      "int",   "long",
      "float",  "double", "signed", "unsigned",   "const", "volatile",
      "struct", "union",  "enum",   "__VA_ARGS__"};
  const char *b = def->body;
  size_t i = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_ref = 0;
  while (b[i] != '\0') {
    size_t s;
    size_t len;
    size_t k;
    int is_param_or_kw = 0;
    rc = cdd_macro_next_ident_start(b, &i);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!MACRO_IS_ALPHA(b[i]))
      continue;
    s = i;
    while (MACRO_IS_ALNUM(b[i]))
      i++;
    len = i - s;
    for (k = 0; k < def->num_params; k++) {
      if (strlen(def->params[k]) == len &&
          memcmp(def->params[k], b + s, len) == 0) {
        is_param_or_kw = 1;
        break;
      }
    }
    if (!is_param_or_kw) {
      rc = cdd_macro_id_in_list(b + s, len, k_c_kws,
                                sizeof(k_c_kws) / sizeof(k_c_kws[0]),
                                &is_param_or_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!is_param_or_kw) {
      *out_has_ref = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/* Parses a `#define` directive, rewrites GNU variadics/barriers, and indexes.
 */
cdd_c_error_t cdd_macro_parse_and_index_define(
    cdd_cst_tree_t *tree, cdd_token_t *tok, const uint8_t *raw, size_t raw_len,
    int index_active, int in_arch_cond, size_t def_tok_idx,
    struct cdd_ext_macro_table_t *tbl) {
  char line[1536];
  size_t p = 0;
  size_t name_s;
  size_t name_e;
  struct cdd_ext_macro_def_t cand;
  char gnu_var_name[48];
  int is_ext = 0;
  int has_ref = 0;
  cdd_c_error_t rc;

  rc = cdd_macro_splice_directive(raw, raw_len, line, sizeof(line));
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (line[p] == '#')
    p++;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (strncmp(line + p, "define", 6) != 0 ||
      !(line[p + 6] == ' ' || line[p + 6] == '\t')) {
    return CDD_C_SUCCESS;
  }
  p += 6;
  while (line[p] == ' ' || line[p] == '\t')
    p++;

  name_s = p;
  while (isalnum((unsigned char)line[p]) || line[p] == '_')
    p++;
  name_e = p;
  if (name_e == name_s || (name_e - name_s) >= sizeof(cand.name))
    return CDD_C_SUCCESS;

  memset(&cand, 0, sizeof(cand));
  cand.def_tok_idx = def_tok_idx;
  gnu_var_name[0] = '\0';
  memcpy(cand.name, line + name_s, name_e - name_s);
  cand.name[name_e - name_s] = '\0';

  if (line[p] == '(') {
    /* Function-like macro immediately adjacent to name */
    cand.is_func = 1;
    p++;
    for (;;) {
      size_t ps;
      size_t pe;
      while (line[p] == ' ' || line[p] == '\t')
        p++;
      if (line[p] == ')' || line[p] == '\0')
        break;
      if (strncmp(line + p, "...", 3) == 0) {
        cand.is_variadic = 1;
        p += 3;
        while (line[p] == ' ' || line[p] == '\t')
          p++;
        break;
      }
      ps = p;
      while (isalnum((unsigned char)line[p]) || line[p] == '_')
        p++;
      pe = p;
      if (strncmp(line + p, "...", 3) == 0) {
        /* GNU named variadic parameter: `args...` */
        cand.is_variadic = 1;
        if ((pe - ps) < sizeof(gnu_var_name)) {
          memcpy(gnu_var_name, line + ps, pe - ps);
          gnu_var_name[pe - ps] = '\0';
        }
        p += 3;
        while (line[p] == ' ' || line[p] == '\t')
          p++;
        break;
      }
      if (pe > ps && cand.num_params < CDD_MAX_MACRO_PARAMS &&
          (pe - ps) < sizeof(cand.params[0])) {
        memcpy(cand.params[cand.num_params], line + ps, pe - ps);
        cand.params[cand.num_params][pe - ps] = '\0';
        cand.num_params++;
      }
      while (line[p] == ' ' || line[p] == '\t')
        p++;
      if (line[p] == ',') {
        p++;
        continue;
      }
      break;
    }
    if (line[p] != ')')
      return CDD_C_SUCCESS;
    p++;
  }

  while (line[p] == ' ' || line[p] == '\t')
    p++;
  CDD_SNPRINTF(cand.body, sizeof(cand.body), "%s", line + p);

  /* Normalize GNU named variadic parameter `args...` -> `__VA_ARGS__` while
     preserving `, ##__VA_ARGS__` comma-elision tokens intact */
  if (gnu_var_name[0] != '\0') {
    char norm_body[1024];
    size_t bi = 0;
    size_t bw = 0;
    size_t vlen = strlen(gnu_var_name);
    while (cand.body[bi] != '\0' && bw + 16 < sizeof(norm_body)) {
      if (cand.body[bi] == '#' && cand.body[bi + 1] == '#') {
        size_t hk = bi + 2;
        while (cand.body[hk] == ' ' || cand.body[hk] == '\t')
          hk++;
        if (strncmp(cand.body + hk, gnu_var_name, vlen) == 0 &&
            !(isalnum((unsigned char)cand.body[hk + vlen]) ||
              cand.body[hk + vlen] == '_')) {
          memcpy(norm_body + bw, "##__VA_ARGS__", 13);
          bw += 13;
          bi = hk + vlen;
          continue;
        }
      }
      if ((isalpha((unsigned char)cand.body[bi]) || cand.body[bi] == '_')) {
        size_t id_s = bi;
        while (isalnum((unsigned char)cand.body[bi]) || cand.body[bi] == '_')
          bi++;
        if ((bi - id_s) == vlen &&
            memcmp(cand.body + id_s, gnu_var_name, vlen) == 0) {
          memcpy(norm_body + bw, "__VA_ARGS__", 11);
          bw += 11;
        } else {
          size_t cl = bi - id_s;
          if (bw + cl < sizeof(norm_body)) {
            memcpy(norm_body + bw, cand.body + id_s, cl);
            bw += cl;
          }
        }
        continue;
      }
      norm_body[bw++] = cand.body[bi++];
    }
    norm_body[bw] = '\0';
    CDD_SNPRINTF(cand.body, sizeof(cand.body), "%s", norm_body);

    if (tok) {
      char rebuilt[1536];
      size_t rpos = 0;
      size_t pi;
      const char *pooled = NULL;
      rpos += (size_t)CDD_SNPRINTF(rebuilt, sizeof(rebuilt), "#define %s(",
                                   cand.name);
      for (pi = 0; pi < cand.num_params; pi++) {
        rpos += (size_t)CDD_SNPRINTF(rebuilt + rpos, sizeof(rebuilt) - rpos,
                                     "%s, ", cand.params[pi]);
      }
      rpos += (size_t)CDD_SNPRINTF(rebuilt + rpos, sizeof(rebuilt) - rpos,
                                   "...) %s", cand.body);
      rc = cdd_pool_string_safe(tree, rebuilt, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          replace_token_with_text(tree, tok, tok->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Rewrite standalone 0-arg or object-like empty-asm barrier
     `#define M[()] [({] asm ... "" : : : "memory"` in transformed headers so
     MSVC / OpenWatcom never see GCC extended asm. */
  if (tok && (!cand.is_func || (cand.num_params == 0 && !cand.is_variadic)) &&
      (strstr(cand.body, "__asm") != NULL ||
       strstr(cand.body, "asm ") != NULL ||
       strstr(cand.body, "asm(") != NULL) &&
      strstr(cand.body, "\"\"") != NULL &&
      strstr(cand.body, "\"memory\"") != NULL &&
      (cand.is_func || strcmp(cand.name, "barrier") == 0 ||
       strstr(cand.name, "BARRIER") != NULL ||
       strstr(cand.name, "_barrier") != NULL)) {
    char bar_def[512];
    const char *pooled_b = NULL;
    const char *parens = cand.is_func ? "()" : "";
    CDD_SNPRINTF(bar_def, sizeof(bar_def),
                 "#undef %s\n#if defined(_MSC_VER) && !defined(__clang__)\n"
                 "#define %s%s _ReadWriteBarrier()\n#else\n"
                 "#define %s%s ((void)0)\n#endif",
                 cand.name, cand.name, parens, cand.name, parens);
    rc = cdd_pool_string_safe(tree, bar_def, &pooled_b);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, tok, tok->kind, pooled_b,
                                 strlen(pooled_b));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (!index_active) {
    if (in_arch_cond) {
      rc = cdd_macro_record_pp_sym(tbl, cand.name, cand.body, 0, 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }

  rc = cdd_macro_record_pp_sym(tbl, cand.name, cand.body, 1, in_arch_cond);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Never index or expand internal builtin shim macros (`CDD_BI_INLINE`) */
  if (strncmp(cand.name, "CDD_BI_", 7) == 0)
    return CDD_C_SUCCESS;

  {
    size_t si;
    for (si = 0; si < tbl->num_syms; si++) {
      if (strcmp(tbl->syms[si].name, cand.name) == 0) {
        cand.is_arch_conditional = tbl->syms[si].is_arch_conditional;
        break;
      }
    }
  }

  rc = macro_check_is_extension_body(&cand, &is_ext);
  if (rc != CDD_C_SUCCESS)
    return rc;
  cand.direct_has_gnu_ext = is_ext;
  cand.has_gnu_ext = is_ext;
  if (!is_ext) {
    rc = macro_body_has_ext_ref(&cand, &has_ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  {
    size_t ei;
    for (ei = 0; ei < tbl->count; ei++) {
      if (tbl->defs[ei].undef_tok_idx == 0 &&
          strcmp(tbl->defs[ei].name, cand.name) == 0) {
        if (is_ext || has_ref) {
          tbl->defs[ei] = cand;
        } else {
          size_t k;
          for (k = ei; k + 1 < tbl->count; k++) {
            tbl->defs[k] = tbl->defs[k + 1];
          }
          tbl->count--;
        }
        return CDD_C_SUCCESS;
      }
    }
  }
  if ((is_ext || has_ref) && tbl->count < CDD_MAX_EXT_MACROS) {
    tbl->defs[tbl->count++] = cand;
  }
  return CDD_C_SUCCESS;
}

/* Lowers `#include_next <hdr>` or `#include_next "hdr"` into portable C. */
cdd_c_error_t
cdd_macro_lower_include_next(cdd_cst_tree_t *tree, cdd_token_t *tok,
                             const cdd_transform_config_t *config) {
  char line[512];
  size_t p = 0;
  char hdr[192];
  size_t hl = 0;
  char close_ch;
  const char *msvc_sub = "../ucrt";
  char repl[768];
  const char *pooled = NULL;
  cdd_c_error_t rc;

  rc = cdd_macro_splice_directive(tok->start, tok->length, line, sizeof(line));
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (line[0] == '\0')
    return CDD_C_SUCCESS;
  p = 1;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (strncmp(line + p, "include_next", 12) != 0)
    return CDD_C_SUCCESS;
  p += 12;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (line[p] != '<' && line[p] != '"')
    return CDD_C_SUCCESS;
  close_ch = (line[p] == '<') ? '>' : '"';
  p++;
  while (line[p] != '\0' && line[p] != close_ch && hl + 1 < sizeof(hdr)) {
    hdr[hl++] = line[p++];
  }
  hdr[hl] = '\0';
  if (hl == 0)
    return CDD_C_SUCCESS;

  /* Search `config->include_dirs` for a matching fallback header (e.g.
     auto-win-msvc's `unistd.h` when `libopenbsd/unistd.h` wraps it). */
  if (config->include_dirs && config->num_include_dirs > 0) {
    size_t di;
    size_t hits = 0;
    char first_hit[320];
    char second_hit[320];
    first_hit[0] = '\0';
    second_hit[0] = '\0';
    for (di = 0; di < config->num_include_dirs; di++) {
      char *cand_path = NULL;
      FILE *probe = NULL;
      rc = fs_path_join(config->include_dirs[di], hdr, &cand_path);
      if (rc != CDD_C_SUCCESS)
        return rc;
#if defined(_MSC_VER)
      if (fopen_s(&probe, cand_path, "rb") != 0)
        probe = NULL;
#else
      probe = fopen(cand_path, "rb");
#endif
      if (probe) {
        size_t ci;
        fclose(probe);
        for (ci = 0; cand_path[ci] != '\0'; ci++) {
          int is_bs = (cand_path[ci] == '\\');
          cand_path[ci] = (char)(cand_path[ci] + is_bs * ('/' - '\\'));
        }
        hits++;
        if (hits == 1) {
          CDD_SNPRINTF(first_hit, sizeof(first_hit), "%s", cand_path);
        } else {
          CDD_SNPRINTF(second_hit, sizeof(second_hit), "%s", cand_path);
          C_CDD_FREE(cand_path);
          break;
        }
      }
      C_CDD_FREE(cand_path);
    }
    if (hits >= 2 || (hits == 1 && strcmp(hdr, "unistd.h") == 0)) {
      const char *chosen = (hits >= 2) ? second_hit : first_hit;
      CDD_SNPRINTF(repl, sizeof(repl), "#include \"%s\"", chosen);
      rc = cdd_pool_string_safe(tree, repl, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return replace_token_with_text(tree, tok, tok->kind, pooled,
                                     strlen(pooled));
    }
  }

  /* MSVC VC compiler headers vs Windows SDK UCRT headers */
  {
    static const char *const k_vc_hdrs[] = {"limits.h", "stdint.h",  "stddef.h",
                                            "stdarg.h", "stdbool.h", "float.h"};
    size_t vi;
    for (vi = 0; vi < sizeof(k_vc_hdrs) / sizeof(k_vc_hdrs[0]); vi++) {
      if (strcmp(hdr, k_vc_hdrs[vi]) == 0) {
        msvc_sub = "../include";
        break;
      }
    }
  }

  CDD_SNPRINTF(repl, sizeof(repl),
               "#if defined(_MSC_VER)\n#include <%s/%s>\n#elif "
               "defined(__WATCOMC__)\n#include <../h/%s>\n#else\n"
               "#include_next <%s>\n#endif",
               msvc_sub, hdr, hdr, hdr);
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return replace_token_with_text(tree, tok, tok->kind, pooled, strlen(pooled));
}

/**
 * @brief Inspects a backward-scanned `)` token in a potential function
 * declarator prefix, rewinding `*io_k` to its matching `(` and checking
 * whether `__attribute__` or `__declspec` precedes it.
 *
 * @param[in] list Token list of the TU.
 * @param[in,out] io_k Backward token cursor.
 * @param[out] out_was_rparen Receives 1 if `list->tokens[*io_k]` was `)`.
 * @param[out] out_matched Receives 1 if preceded by a leading attribute token.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_step_pre_attr_rparen(const cdd_token_list_t *list,
                                                size_t *io_k,
                                                int *out_was_rparen,
                                                int *out_matched) {
  static const char *const k_pre_attrs[] = {"__attribute__", "__declspec"};
  size_t k = *io_k;
  int pd = 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_was_rparen = 0;
  *out_matched = 0;
  if (list->tokens[k].kind != CDD_TOKEN_RPAREN)
    return CDD_C_SUCCESS;
  *out_was_rparen = 1;
  while (k > 0 && pd > 0) {
    k--;
    if (list->tokens[k].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (list->tokens[k].kind == CDD_TOKEN_LPAREN)
      pd--;
  }
  *io_k = k;
  if (k > 0) {
    return cdd_macro_id_in_list((const char *)list->tokens[k - 1].start,
                                list->tokens[k - 1].length, k_pre_attrs, 2,
                                out_matched);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `NAME(...)` at `name_idx..rp_idx` is a C function
 * prototype or function definition declarator (preceded by return type
 * specifiers and followed by `;`, `{`, or `,`) rather than a macro call site.
 *
 * @param[in] list Token list of the TU.
 * @param[in] name_idx Token index of `NAME`.
 * @param[in] rp_idx Token index of matching `)`.
 * @param[in] min_idx Minimum token index floor (`def->def_tok_idx`).
 * @param[out] out_is_decl Receives 1 if function declaration/definition site.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_is_fn_declarator_site(const cdd_token_list_t *list,
                                                 size_t name_idx, size_t rp_idx,
                                                 size_t min_idx,
                                                 int *out_is_decl) {
  static const char *const k_post_attrs[] = {"__attribute__", "__declspec",
                                             "__asm__", "__asm"};
  static const char *const k_ctrl[] = {"while",   "for", "switch", "case",
                                       "default", "do",  "sizeof"};
  size_t nxt = rp_idx + 1;
  size_t k = name_idx;
  int saw_type = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;

  /* Skip trailing `__attribute__((...))` / `__declspec(...)` / `__asm__(...)`
     and trailing attribute macros (e.g. `FAST_FUNC`, `NORETURN`) */
  while (nxt < list->size) {
    const cdd_token_t *nt = &list->tokens[nxt];
    int is_attr = 0;
    rc = cdd_macro_id_in_list((const char *)nt->start, nt->length, k_post_attrs,
                              sizeof(k_post_attrs) / sizeof(k_post_attrs[0]),
                              &is_attr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_attr && nt->kind == CDD_TOKEN_IDENTIFIER) {
      int is_ct = 0;
      rc = cdd_macro_id_in_list((const char *)nt->start, nt->length, k_ctrl,
                                sizeof(k_ctrl) / sizeof(k_ctrl[0]), &is_ct);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ct)
        is_attr = 1;
    }
    if (!is_attr)
      break;
    nxt++;
    if (nxt < list->size && list->tokens[nxt].kind == CDD_TOKEN_LPAREN) {
      int pd = 1;
      nxt++;
      while (nxt < list->size && pd > 0) {
        if (list->tokens[nxt].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (list->tokens[nxt].kind == CDD_TOKEN_RPAREN)
          pd--;
        nxt++;
      }
    }
  }

  if (nxt >= list->size || !(list->tokens[nxt].kind == CDD_TOKEN_SEMICOLON ||
                             list->tokens[nxt].kind == CDD_TOKEN_LBRACE ||
                             list->tokens[nxt].kind == CDD_TOKEN_COMMA)) {
    return CDD_C_SUCCESS;
  }

  while (k > min_idx) {
    const cdd_token_t *pt;
    int was_rparen = 0;
    int matched = 0;
    k--;
    pt = &list->tokens[k];
    if (pt->length == 0)
      continue;
    if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_LBRACE ||
        pt->kind == CDD_TOKEN_RBRACE || pt->kind == CDD_TOKEN_COLON ||
        (pt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
         pt->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
      break;
    }
    rc = macro_step_pre_attr_rparen(list, &k, &was_rparen, &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (was_rparen) {
      if (matched) {
        k--;
        continue;
      }
      *out_is_decl = 0;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_STAR)
      continue;
    if (pt->kind == CDD_TOKEN_STRING && k > 0 &&
        list->tokens[k - 1].length == 6 &&
        memcmp(list->tokens[k - 1].start, "extern", 6) == 0) {
      continue;
    }
    if (pt->kind == CDD_TOKEN_KEYWORD_RETURN ||
        pt->kind == CDD_TOKEN_KEYWORD_IF ||
        pt->kind == CDD_TOKEN_KEYWORD_ELSE ||
        pt->kind == CDD_TOKEN_KEYWORD_GOTO) {
      *out_is_decl = 0;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_KEYWORD_INT ||
        pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
        pt->kind == CDD_TOKEN_KEYWORD___INT128) {
      saw_type = 1;
      continue;
    }
    if (pt->kind == CDD_TOKEN_IDENTIFIER) {
      rc = cdd_macro_id_in_list((const char *)pt->start, pt->length, k_ctrl,
                                sizeof(k_ctrl) / sizeof(k_ctrl[0]), &matched);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (matched) {
        *out_is_decl = 0;
        return CDD_C_SUCCESS;
      }
      saw_type = 1;
      continue;
    }
    *out_is_decl = 0;
    return CDD_C_SUCCESS;
  }

  *out_is_decl = saw_type;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether the tokens inside `( ... )` of a `is_cast_prefix`
 * macro (`#define M(T) (T)`) form a pure C type name rather than a function
 * parameter declaration (`unsigned long n`) or value expression.
 *
 * @param[in] list Token list of the TU.
 * @param[in] lp_idx Index of `(`.
 * @param[in] rp_idx Index of `)`.
 * @param[out] out_is_type Receives 1 if pure C type name, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_is_pure_type_arg(const cdd_token_list_t *list,
                                            size_t lp_idx, size_t rp_idx,
                                            int *out_is_type) {
  static const char *const k_quals[] = {"const", "volatile", "restrict",
                                        "__restrict"};
  static const char *const k_aggs[] = {"union", "enum"};
  static const char *const k_builtins[] = {
      "void",   "char",   "short",    "int",   "long", "float",
      "double", "signed", "unsigned", "_Bool", "bool"};
  size_t k;
  int has_agg = 0;
  int has_builtin = 0;
  int non_kw_ids = 0;
  int prev_was_agg = 0;
  int in_brackets = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_type = 0;

  for (k = lp_idx + 1; k < rp_idx; k++) {
    const cdd_token_t *tk = &list->tokens[k];
    int matched = 0;
    if (tk->kind == CDD_TOKEN_LBRACKET) {
      in_brackets++;
      prev_was_agg = 0;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACKET && in_brackets > 0) {
      in_brackets--;
      continue;
    }
    if (in_brackets > 0 && tk->kind == CDD_TOKEN_NUMBER)
      continue;
    if (in_brackets == 0 && tk->kind == CDD_TOKEN_STAR) {
      prev_was_agg = 0;
      continue;
    }
    rc = cdd_macro_id_in_list((const char *)tk->start, tk->length, k_aggs, 2,
                              &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tk->kind == CDD_TOKEN_KEYWORD_STRUCT || matched) {
      has_agg = 1;
      prev_was_agg = 1;
      continue;
    }
    if (tk->kind == CDD_TOKEN_KEYWORD_INT ||
        tk->kind == CDD_TOKEN_KEYWORD___INT128) {
      has_builtin = 1;
      prev_was_agg = 0;
      continue;
    }
    if (tk->kind != CDD_TOKEN_IDENTIFIER)
      return CDD_C_SUCCESS;

    rc = cdd_macro_id_in_list((const char *)tk->start, tk->length, k_quals,
                              sizeof(k_quals) / sizeof(k_quals[0]), &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched)
      continue;

    rc = cdd_macro_id_in_list((const char *)tk->start, tk->length, k_builtins,
                              sizeof(k_builtins) / sizeof(k_builtins[0]),
                              &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched) {
      has_builtin = 1;
      prev_was_agg = 0;
      continue;
    }
    if (prev_was_agg) {
      prev_was_agg = 0;
    } else {
      non_kw_ids++;
    }
  }

  if (in_brackets != 0)
    return CDD_C_SUCCESS;
  if (has_agg || has_builtin) {
    *out_is_type = (non_kw_ids == 0) ? 1 : 0;
  } else {
    *out_is_type = (non_kw_ids == 1) ? 1 : 0;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Serializes macro call argument tokens `toks[arg_s..rp)` into `dst`,
 * preserving line separation around embedded `#...` directives and tight
 * adjacent multi-character punctuation.
 *
 * @param[in] toks Base token array.
 * @param[in] arg_s Inclusive start token index of argument.
 * @param[in] rp Exclusive end token index of argument.
 * @param[out] dst Destination NUL-terminated buffer.
 * @param[in] dst_cap Capacity of `dst` in bytes.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_serialize_call_arg(const cdd_token_t *toks,
                                              size_t arg_s, size_t rp,
                                              char *dst, size_t dst_cap) {
  size_t ak;
  size_t aw = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (ak = arg_s; ak < rp; ak++) {
    const cdd_token_t *at = &toks[ak];
    int is_pp_tok = (at->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                     at->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
                    at->start[0] == '#';
    size_t need = at->length + (is_pp_tok ? 2u : (aw > 0 ? 1u : 0u));
    if (aw + need < dst_cap) {
      if (is_pp_tok) {
        if (aw > 0 && dst[aw - 1] != '\n')
          dst[aw++] = '\n';
        memcpy(dst + aw, at->start, at->length);
        aw += at->length;
        dst[aw++] = '\n';
      } else {
        int adj_punct =
            (ak > arg_s &&
             at->start == toks[ak - 1].start + toks[ak - 1].length &&
             !MACRO_IS_ALNUM(dst[aw - 1]) && !MACRO_IS_ALNUM(at->start[0]));
        if (aw > 0 && dst[aw - 1] != '\n' && !adj_punct)
          dst[aw++] = ' ';
        memcpy(dst + aw, at->start, at->length);
        aw += at->length;
      }
    }
  }
  dst[aw] = '\0';
  return CDD_C_SUCCESS;
}

/* Expands all call/object sites of indexed extension macros in CST tokens. */
cdd_c_error_t
cdd_macro_expand_indexed_sites(cdd_cst_tree_t *tree,
                               const struct cdd_ext_macro_table_t *tbl) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tbl->count == 0)
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t mi;
    if (t->length == 0 || t->kind == CDD_TOKEN_PREPROC_DEFINE ||
        t->kind == CDD_TOKEN_STRING || t->kind == CDD_TOKEN_CHAR) {
      continue;
    }
    if (!(t->kind == CDD_TOKEN_IDENTIFIER ||
          isalpha((unsigned char)t->start[0]) || t->start[0] == '_')) {
      continue;
    }
    for (mi = 0; mi < tbl->count; mi++) {
      const struct cdd_ext_macro_def_t *def = &tbl->defs[mi];
      size_t nlen = strlen(def->name);
      if (i < def->def_tok_idx ||
          (def->undef_tok_idx > 0 && i >= def->undef_tok_idx) ||
          t->length != nlen || memcmp(t->start, def->name, nlen) != 0)
        continue;

      if (!def->is_func) {
        const char *pooled = NULL;
        rc = cdd_pool_string_safe(tree, def->body, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS)
          return rc;
        break;
      }

      /* Function-like macro requires `(` as next non-empty token */
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t lp = i + 1;
        size_t rp = lp + 1;
        int pd = 1;
        int arg_pp_d = 0;
        int saw_comma_in_pp = 0;
        int is_decl = 0;
        char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP];
        size_t num_args = 0;
        size_t arg_s = lp + 1;
        char expanded[2048];
        const char *pooled = NULL;
        size_t wk;

        memset(args, 0, sizeof(args));
        while (rp < tree->base_tokens->size) {
          cdd_token_t *rt = &tree->base_tokens->tokens[rp];
          if (rt->kind == CDD_TOKEN_PREPROC_IFDEF ||
              rt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            arg_pp_d++;
          } else if (rt->kind == CDD_TOKEN_PREPROC_ENDIF && arg_pp_d > 0) {
            arg_pp_d--;
          }
          if (rt->kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (rt->kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if (pd == 1 && rt->kind == CDD_TOKEN_COMMA && arg_pp_d > 0) {
            saw_comma_in_pp = 1;
          } else if (pd == 1 && rt->kind == CDD_TOKEN_COMMA &&
                     (!def->is_variadic || num_args < def->num_params)) {
            if (num_args < CDD_MAX_MACRO_PARAMS + 1) {
              rc =
                  macro_serialize_call_arg(tree->base_tokens->tokens, arg_s, rp,
                                           args[num_args], sizeof(args[0]));
              if (rc != CDD_C_SUCCESS)
                return rc;
              num_args++;
            }
            arg_s = rp + 1;
          }
          rp++;
        }
        if (rp >= tree->base_tokens->size || saw_comma_in_pp)
          break;

        /* Never expand function prototypes or function definitions */
        rc = macro_is_fn_declarator_site(tree->base_tokens, i, rp,
                                         def->def_tok_idx, &is_decl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_decl)
          break;

        /* `LITERAL(T)` cast-prefix macros expand only on pure type before `{`
         */
        if (def->is_cast_prefix) {
          int is_pure_type = 0;
          if (!(rp + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
            break;
          }
          rc = macro_is_pure_type_arg(tree->base_tokens, lp, rp, &is_pure_type);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_pure_type)
            break;
        }

        if (rp > lp + 1 && num_args < CDD_MAX_MACRO_PARAMS + 1) {
          rc = macro_serialize_call_arg(tree->base_tokens->tokens, arg_s, rp,
                                        args[num_args], sizeof(args[0]));
          if (rc != CDD_C_SUCCESS)
            return rc;
          num_args++;
        }

        rc = cdd_macro_substitute_body(def, args, num_args, expanded,
                                       sizeof(expanded));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_pool_string_safe(tree, expanded, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (wk = lp; wk <= rp; wk++) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[wk],
                                       tree->base_tokens->tokens[wk].kind, "",
                                       0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        i = rp;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}
