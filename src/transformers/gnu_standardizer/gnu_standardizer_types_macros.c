/**
 * @file gnu_standardizer_types_macros.c
 * @brief `#define` text cleaning, C89 macro expansion, and macro body keyword
 * lowering helpers for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_types_internal.h"
/* clang-format on */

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

/*
 * @brief Splices backslash-newlines and strips comments from raw `#define` text
 * while preserving string and character literals.
 */
NO_DISCARD cdd_c_error_t gnu_clean_define_text(const uint8_t *raw, size_t len,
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
static NO_DISCARD cdd_c_error_t
gnu_is_fn_declarator_site(const cdd_token_t *toks, size_t total, size_t id_idx,
                          size_t rp_idx, int *out_is_decl) {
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
static NO_DISCARD cdd_c_error_t gnu_lookup_c89_macro_param(
    const struct gnu_c89_macro_def_t *def, const char *id, size_t id_len,
    char (*args)[4096], size_t num_args, const char *vargs,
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
static NO_DISCARD cdd_c_error_t gnu_sub_c89_macro_body(
    const struct gnu_c89_macro_def_t *def, char (*args)[4096], size_t num_args,
    const char *vargs, char **out_exp) {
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
static NO_DISCARD cdd_c_error_t
gnu_macro_body_has_unbalanced_delims(const char *body, int *out_unbal) {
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
static NO_DISCARD cdd_c_error_t
gnu_has_other_define_of_name(const cdd_token_list_t *toks, size_t self_idx,
                             const char *name, int *out_has) {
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

/*
 * @brief Expands function-like macro call sites for strict ISO C89 / OpenWatcom
 * without pointer subtraction, supporting multi-argument macros, `##` token
 * pasting, declarator protection, and CST re-synchronization.
 */
NO_DISCARD cdd_c_error_t gnu_expand_c89_macros(cdd_cst_tree_t *tree,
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
      size_t ak;
      int all_dig = 1;
      for (ak = arg_s; ak < arg_e; ak++) {
        if (!isdigit((unsigned char)body[ak]) && body[ak] != ' ') {
          all_dig = 0;
          break;
        }
      }
      if (all_dig && strtoul(body + arg_s, NULL, 10) > 1UL) {
        CDD_SNPRINTF(dyn_s, sizeof(dyn_s), "__declspec(align(%.*s))",
                     (int)(arg_e - arg_s), body + arg_s);
        add_s = dyn_s;
      }
    } else if (!is_legacy_msvc && (strcmp(aname, "no_sanitize_address") == 0 ||
                                   (strcmp(aname, "no_sanitize") == 0 &&
                                    has_arg && arg_e > arg_s))) {
      int is_addr = (strcmp(aname, "no_sanitize_address") == 0);
      if (!is_addr) {
        char abuf[128];
        size_t raw_al = arg_e - arg_s;
        size_t max_al = sizeof(abuf) - 1u;
        size_t al = (size_t)(raw_al < max_al) * raw_al +
                    (size_t)(raw_al >= max_al) * max_al;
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

/*
 * @brief Lowers C99/C11/GNU keywords (`__restrict__`, `restrict`, `inline`,
 * `__inline__`, `_Noreturn`, `__attribute__((...))`, `__extension__`) and
 * `#define uninitialized_var(x) x = x` inside `#define` macro replacement
 * bodies while preserving string literals, `#` stringification, and `##` paste,
 * and guards `#define inline ...` with `#undef inline`.
 */
NO_DISCARD cdd_c_error_t gnu_lower_define_keywords(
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
