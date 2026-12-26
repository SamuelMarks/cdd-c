/**
 * @file msvc_port_tokens.c
 * @brief Token predicates, dynamic array helpers, CST token-span splicing, and
 * top-level function/parameter declaration indexing for `msvc_port`.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_tokens.c`. */
#define C_LOW_FILE_SALT 0x31000
#endif

/*
 * @brief Matches `s[0..len)` against the 20 POSIX identifiers mapped to UCRT
 * `_<name>` equivalents under `raw_msvc`.
 */
NO_DISCARD cdd_c_error_t(msvc_match_raw_posix_sym)(const char *s, size_t len,
                                                   int *out_idx) {
  static const char *const k_raw_posix[20] = {
      "strcasecmp", "strncasecmp", "strdup",   "ssize_t",  "off_t",
      "pid_t",      "mode_t",      "open",     "close",    "read",
      "write",      "fileno",      "unlink",   "mkdir",    "setmode",
      "rmdir",      "getcwd",      "snprintf", "strtok_r", "isnan"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_idx = -1;
  for (k = 0; k < 20; k++) {
    size_t kl = strlen(k_raw_posix[k]);
    if (len == kl && memcmp(s, k_raw_posix[k], kl) == 0) {
      *out_idx = (int)k;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Advances preprocessor-balanced brace depth state `st` across token
 * `tk`, saving brace depth on `#if*` and restoring on `#elif`/`#else`.
 */
NO_DISCARD cdd_c_error_t(msvc_pp_brace_step)(struct msvc_pp_bd_t *st,
                                             const cdd_token_t *tk) {
  enum cdd_token_kind_t k = tk->kind;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (k == CDD_TOKEN_PREPROC_IFDEF || k == CDD_TOKEN_PREPROC_IFNDEF) {
    if (st->sp < 32)
      st->stack[st->sp] = st->bd;
    st->sp++;
  } else if (k == CDD_TOKEN_PREPROC_ELIF || k == CDD_TOKEN_PREPROC_ELSE) {
    if (st->sp > 0) {
      size_t idx_s = (st->sp <= 32 ? st->sp : 32) - 1;
      st->bd = st->stack[idx_s];
    }
  } else if (k == CDD_TOKEN_PREPROC_ENDIF) {
    if (st->sp > 0)
      st->sp--;
  } else if (k == CDD_TOKEN_LBRACE) {
    st->bd++;
  } else if (k == CDD_TOKEN_RBRACE && st->bd > 0) {
    st->bd--;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies an integer specifier or cv-qualifier token adjacent to
 * `long`: 1 = `long`, 2 = `unsigned`, 3 = `signed`/`int`, 4 = `const`/
 * `volatile`, 0 = other.
 *
 * @param[in] tok Token to classify.
 * @param[out] out_cls Receives classification code `0..4`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
msvc_classify_long_neighbor(const cdd_token_t *tok, int *out_cls) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_cls = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_INT ||
      (tok->length == 6 && memcmp(tok->start, "signed", 6) == 0)) {
    *out_cls = 3;
  } else if (tok->length == 4 && memcmp(tok->start, "long", 4) == 0) {
    *out_cls = 1;
  } else if (tok->length == 8 && memcmp(tok->start, "unsigned", 8) == 0) {
    *out_cls = 2;
  } else if ((tok->length == 5 && memcmp(tok->start, "const", 5) == 0) ||
             (tok->length == 8 && memcmp(tok->start, "volatile", 8) == 0)) {
    *out_cls = 4;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_classify_long_neighbor`. */
#define msvc_classify_long_neighbor(tok, out_cls)                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_classify_long_neighbor((tok), (out_cls)))
#endif

/*
 * @brief Parses the full ISO C `long` type-specifier span containing
 * `toks[idx]`
 * (`unsigned long`, `long unsigned`, `signed long`, `long signed`, `long int`,
 * `unsigned long int`, `long`, etc.) and detects `long long` / `unsigned long
 * long` across comments, newlines, wiped tokens, and qualifiers.
 */
NO_DISCARD cdd_c_error_t(msvc_parse_long_type_span)(
    const cdd_token_t *toks, size_t total, size_t idx, size_t *out_spec_s,
    size_t *out_spec_e, int *out_is_unsigned, int *out_is_ll) {
  size_t s = idx;
  size_t e = idx;
  size_t cur;
  int long_cnt = 1;
  int is_uns = 0;
  int saw_qual_l = 0;
  int saw_qual_r = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  cur = idx;
  while (cur > 0) {
    int cls = 0;
    cur--;
    if (toks[cur].length == 0)
      continue;
    rc = msvc_classify_long_neighbor(&toks[cur], &cls);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cls == 0)
      break;
    if (cls == 4) {
      saw_qual_l = 1;
      continue;
    }
    if (cls == 1)
      long_cnt++;
    else if (cls == 2)
      is_uns = 1;
    if (!saw_qual_l)
      s = cur;
  }
  cur = idx + 1;
  while (cur < total) {
    int cls = 0;
    if (toks[cur].length == 0) {
      cur++;
      continue;
    }
    rc = msvc_classify_long_neighbor(&toks[cur], &cls);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cls == 0)
      break;
    if (cls == 4) {
      saw_qual_r = 1;
      cur++;
      continue;
    }
    if (cls == 1)
      long_cnt++;
    else if (cls == 2)
      is_uns = 1;
    if (!saw_qual_r)
      e = cur;
    cur++;
  }
  *out_spec_s = s;
  *out_spec_e = e;
  *out_is_unsigned = is_uns;
  *out_is_ll = (long_cnt >= 2) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Resolves the 1-based function ID enclosing `tok_idx`, or 0 at file
 * scope.
 */
NO_DISCARD
cdd_c_error_t(msvc_get_fn_id_at)(const struct msvc_fn_range_t *fn_ranges,
                                 size_t num_fns, size_t tok_idx,
                                 size_t *out_fn_id) {
  size_t fi;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_fn_id = 0;
  for (fi = 0; fi < num_fns; fi++) {
    if (tok_idx >= fn_ranges[fi].start_tok &&
        tok_idx <= fn_ranges[fi].end_tok) {
      *out_fn_id = fi + 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `tok` exactly matches any literal string in `words[0..cnt)`.
 */
NO_DISCARD cdd_c_error_t(msvc_tok_in_words)(const cdd_token_t *tok,
                                            const char *const *words,
                                            size_t cnt, int *out_match) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  for (k = 0; k < cnt; k++) {
    size_t l = strlen(words[k]);
    if (tok->length == l && memcmp(tok->start, words[k], l) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Ensures a dynamically grown heap vector has capacity for at least one
 * more element (`count + 1`), doubling capacity geometrically from 8.
 */
NO_DISCARD cdd_c_error_t(msvc_vec_ensure_cap)(void **io_buf, size_t count,
                                              size_t *io_cap, size_t elem_sz) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (count >= *io_cap) {
    size_t ncap = (*io_cap == 0) ? 8 : (*io_cap * 2);
    void *nbuf = NULL;
    cdd_c_error_t rc = gnu_malloc(ncap * elem_sz, &nbuf);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (count > 0) {
      memcpy(nbuf, *io_buf, count * elem_sz);
    }
    C_CDD_FREE(*io_buf);
    *io_buf = nbuf;
    *io_cap = ncap;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `tok` is a standard C basic type or qualifier keyword.
 */
NO_DISCARD cdd_c_error_t(msvc_is_c_type_kw)(const cdd_token_t *tok,
                                            int *out_is_kw) {
  static const char *const k_ty_kws[] = {
      "void",   "char",     "short", "int",  "long",  "float",   "double",
      "signed", "unsigned", "_Bool", "bool", "const", "volatile"};
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_kw = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_INT) {
    *out_is_kw = 1;
    return CDD_C_SUCCESS;
  }
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  return msvc_tok_in_words(tok, k_ty_kws,
                           sizeof(k_ty_kws) / sizeof(k_ty_kws[0]), out_is_kw);
}

/*
 * @brief Concatenates token texts in `toks[s..e_excl)` into `buf`.
 */
NO_DISCARD cdd_c_error_t(msvc_slice_tokens)(const cdd_token_t *toks, size_t s,
                                            size_t e_excl, char *buf,
                                            size_t cap) {
  const uint8_t *prev_end = NULL;
  size_t k;
  size_t w = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = s; k < e_excl; k++) {
    int add_sp = 0;
    size_t need;
    if (toks[k].length == 0)
      continue;
    if (w > 0) {
      char pc = buf[w - 1];
      char cc = (char)toks[k].start[0];
      int is_comp_op = (toks[k].start == prev_end && toks[k].length == 1 &&
                        ((cc == pc && strchr("<>+-&|", cc) != NULL) ||
                         (cc == '=' && strchr("<>+-*/%&|^!=", pc) != NULL)));
      add_sp = !is_comp_op;
    }
    prev_end = toks[k].start + toks[k].length;
    need = toks[k].length + (add_sp ? 1u : 0u);
    if (w + need < cap) {
      if (add_sp)
        buf[w++] = ' ';
      memcpy(buf + w, toks[k].start, toks[k].length);
      w += toks[k].length;
    }
  }
  buf[w] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Replaces `tree->base_tokens->tokens[s..e_incl]` with `repl` on token
 * `s` and empties `s+1..e_incl`.
 */
NO_DISCARD cdd_c_error_t msvc_replace_token_span(cdd_cst_tree_t *tree, size_t s,
                                                 size_t e_incl,
                                                 const char *repl) {
  const char *pooled = NULL;
  size_t k;
  cdd_c_error_t rc;
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (s < e_incl) {
    cdd_trivia_t *old_tr = tree->base_tokens->tokens[s].trailing_trivia;
    while (old_tr) {
      cdd_trivia_t *nxt_tr = old_tr->next;
      C_CDD_FREE(old_tr);
      old_tr = nxt_tr;
    }
    tree->base_tokens->tokens[s].trailing_trivia =
        tree->base_tokens->tokens[e_incl].trailing_trivia;
    tree->base_tokens->tokens[e_incl].trailing_trivia = NULL;
  }
  rc = replace_token_with_text(tree, &tree->base_tokens->tokens[s],
                               CDD_TOKEN_IDENTIFIER, pooled, strlen(pooled));
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = s + 1; k <= e_incl; k++) {
    cdd_trivia_t *tr_it = tree->base_tokens->tokens[k].leading_trivia;
    while (tr_it) {
      cdd_trivia_t *nxt_it = tr_it->next;
      C_CDD_FREE(tr_it);
      tr_it = nxt_it;
    }
    tree->base_tokens->tokens[k].leading_trivia = NULL;
    tr_it = tree->base_tokens->tokens[k].trailing_trivia;
    while (tr_it) {
      cdd_trivia_t *nxt_it = tr_it->next;
      C_CDD_FREE(tr_it);
      tr_it = nxt_it;
    }
    tree->base_tokens->tokens[k].trailing_trivia = NULL;
#ifdef CDD_BUILD_TESTS
    {
      int keep_f = (int)(k == s + 1);
      int sv_step = g_cdd_step_fail;
      int sv_rep = g_gnu_replace_fail;
      g_cdd_step_fail = keep_f * sv_step;
      g_gnu_replace_fail = keep_f * sv_rep;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                   tree->base_tokens->tokens[k].kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      g_cdd_step_fail = keep_f * g_cdd_step_fail + (1 - keep_f) * sv_step;
      g_gnu_replace_fail = keep_f * g_gnu_replace_fail + (1 - keep_f) * sv_rep;
    }
#else
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                 tree->base_tokens->tokens[k].kind, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
#endif
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the first and last `cdd_token_t` pointers spanned by a CST
 * node.
 *
 * @param[in] node CST node to inspect.
 * @param[out] out_first Receives pointer to the earliest leaf token (or NULL).
 * @param[out] out_last Receives pointer to the latest leaf token (or NULL).
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_node_token_bounds(
    const cdd_cst_node_t *node, const cdd_token_t **out_first,
    const cdd_token_t **out_last);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_node_token_bounds`. */
#define msvc_node_token_bounds(node, out_first, out_last)                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_node_token_bounds((node), (out_first), (out_last)))
#endif

/* Resolves the first and last `cdd_token_t` pointers spanned by a CST node. */
static NO_DISCARD
cdd_c_error_t(msvc_node_token_bounds)(const cdd_cst_node_t *node,
                                      const cdd_token_t **out_first,
                                      const cdd_token_t **out_last) {
  size_t c;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (c = 0; c < node->num_children; c++) {
    if (node->children[c].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[c].val.token;
      if (tk->line == 0)
        continue;
      if (!*out_first)
        *out_first = tk;
      *out_last = tk;
    } else {
      rc = msvc_node_token_bounds(node->children[c].val.node, out_first,
                                  out_last);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Locates the innermost lexical scope in `sc` whose CST subtree spans
 * `tok`.
 */
NO_DISCARD cdd_c_error_t(msvc_find_scope_for_token)(
    cdd_cst_scope_t *sc, const cdd_token_t *tok, cdd_cst_scope_t **best_scope) {
  size_t c;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sc->ast_node) {
    const cdd_token_t *first_t = NULL;
    const cdd_token_t *last_t = NULL;
    rc = msvc_node_token_bounds(sc->ast_node, &first_t, &last_t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tok->offset < first_t->offset || tok->offset > last_t->offset)
      return CDD_C_SUCCESS;
    *best_scope = sc;
  }
  for (c = 0; c < sc->num_children; c++) {
    rc = msvc_find_scope_for_token(sc->children[c], tok, best_scope);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `tok` is a C control/jump keyword that cannot begin a type
 * declaration statement.
 */
NO_DISCARD cdd_c_error_t(msvc_is_non_decl_stmt_kw)(const cdd_token_t *tok,
                                                   int *out_ctrl) {
  static const char *const k_kws[] = {
      "return", "goto", "case",   "default", "if",       "else",   "while",
      "for",    "do",   "switch", "break",   "continue", "sizeof", "typedef"};
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ctrl = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_RETURN ||
      tok->kind == CDD_TOKEN_KEYWORD_IF ||
      tok->kind == CDD_TOKEN_KEYWORD_ELSE) {
    *out_ctrl = 1;
    return CDD_C_SUCCESS;
  }
  return msvc_tok_in_words(tok, k_kws, sizeof(k_kws) / sizeof(k_kws[0]),
                           out_ctrl);
}

/*
 * @brief Checks if `tok` is a C storage-class, aggregate, or stdint declaration
 * starter keyword.
 */
NO_DISCARD cdd_c_error_t(msvc_is_decl_starter_kw)(const cdd_token_t *tok,
                                                  int *out_is_ds) {
  static const char *const k_ds[] = {
      "static",   "extern",    "register", "auto",    "struct",
      "union",    "enum",      "size_t",   "ssize_t", "SSIZE_T",
      "intptr_t", "uintptr_t", "ptrdiff_t"};
  int is_ty = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ds = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) {
    *out_is_ds = 1;
    return CDD_C_SUCCESS;
  }
  rc = msvc_is_c_type_kw(tok, &is_ty);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ty) {
    *out_is_ds = 1;
    return CDD_C_SUCCESS;
  }
  return msvc_tok_in_words(tok, k_ds, sizeof(k_ds) / sizeof(k_ds[0]),
                           out_is_ds);
}

/*
 * @brief Determines whether `&` at `amp_idx` (`length == 1, start[0] == '&'`)
 * is the unary address-of operator rather than binary bitwise-AND.
 */
NO_DISCARD cdd_c_error_t(msvc_is_unary_amp)(const cdd_token_t *toks,
                                            size_t amp_idx,
                                            cdd_cst_scope_env_t *sem_env,
                                            int *out_is_unary) {
  static const char *const k_unary_prev_kws[] = {"return", "case", "sizeof",
                                                 "else", "do"};
  static const char *const k_ctrl_hdrs[] = {"if", "while", "for", "switch"};
  size_t p = amp_idx;
  const cdd_token_t *pt;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (p == 0) {
    *out_is_unary = 1;
    return CDD_C_SUCCESS;
  }
  /* `&&` is lexed by `cdd_lexer` as two adjacent `&` tokens without trivia */
  if (toks[p - 1].length == 1 && toks[p - 1].start[0] == '&' &&
      toks[p - 1].trailing_trivia == NULL && toks[p].leading_trivia == NULL) {
    *out_is_unary = 0;
    return CDD_C_SUCCESS;
  }
  pt = &toks[p - 1];
  if (pt->kind == CDD_TOKEN_NUMBER || pt->kind == CDD_TOKEN_CHAR ||
      pt->kind == CDD_TOKEN_STRING || pt->kind == CDD_TOKEN_RBRACKET ||
      (p >= 2 &&
       ((pt->kind == CDD_TOKEN_PLUS && toks[p - 2].kind == CDD_TOKEN_PLUS) ||
        (pt->kind == CDD_TOKEN_MINUS &&
         toks[p - 2].kind == CDD_TOKEN_MINUS)))) {
    *out_is_unary = 0;
    return CDD_C_SUCCESS;
  }
  if (pt->kind == CDD_TOKEN_KEYWORD_RETURN ||
      pt->kind == CDD_TOKEN_KEYWORD_ELSE) {
    *out_is_unary = 1;
    return CDD_C_SUCCESS;
  }
  if (pt->kind == CDD_TOKEN_IDENTIFIER) {
    int is_ukw = 0;
    rc = msvc_tok_in_words(pt, k_unary_prev_kws, 5, &is_ukw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_is_unary = is_ukw;
    return CDD_C_SUCCESS;
  }
  if (pt->kind == CDD_TOKEN_RPAREN) {
    /* Distinguish `(type_cast)&var` / `if (cond) &var` from `(a + b) & var` */
    size_t lp = p - 1;
    int pd = 1;
    while (lp > 0 && pd > 0) {
      lp--;
      if (toks[lp].kind == CDD_TOKEN_RPAREN)
        pd++;
      else if (toks[lp].kind == CDD_TOKEN_LPAREN)
        pd--;
    }
    if (pd == 0 && lp > 0) {
      int is_ch = (toks[lp - 1].kind == CDD_TOKEN_KEYWORD_IF);
      if (!is_ch && toks[lp - 1].kind == CDD_TOKEN_IDENTIFIER) {
        rc = msvc_tok_in_words(&toks[lp - 1], k_ctrl_hdrs, 4, &is_ch);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_ch) {
        *out_is_unary = 1;
        return CDD_C_SUCCESS;
      }
    }
    if (pd == 0 && lp + 1 < p - 1) {
      int is_ds = 0;
      if (toks[p - 2].kind == CDD_TOKEN_STAR) {
        *out_is_unary = 1;
        return CDD_C_SUCCESS;
      }
      rc = msvc_is_decl_starter_kw(&toks[lp + 1], &is_ds);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_ds) {
        *out_is_unary = 1;
        return CDD_C_SUCCESS;
      }
      if (lp + 2 == p - 1 && toks[lp + 1].kind == CDD_TOKEN_IDENTIFIER &&
          toks[lp + 1].length < 64) {
        char tnm[64];
        const cdd_cst_symbol_t *sym;
        memcpy(tnm, toks[lp + 1].start, toks[lp + 1].length);
        tnm[toks[lp + 1].length] = '\0';
        for (sym = sem_env->global_scope->symbols; sym != NULL;
             sym = sym->next) {
          if (sym->kind == CDD_CST_SYMBOL_TYPEDEF &&
              strcmp(sym->name, tnm) == 0) {
            *out_is_unary = 1;
            return CDD_C_SUCCESS;
          }
        }
      }
    }
    *out_is_unary = 0;
    return CDD_C_SUCCESS;
  }
  *out_is_unary = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Case-insensitive ASCII substring check on a bounded buffer.
 */
NO_DISCARD cdd_c_error_t(msvc_str_icontains)(const char *hay, size_t hay_len,
                                             const char *needle,
                                             int *out_found) {
  size_t nlen;
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  nlen = strlen(needle);
  if (hay_len < nlen)
    return CDD_C_SUCCESS;
  for (i = 0; i + nlen <= hay_len; i++) {
    size_t k;
    int eq = 1;
    for (k = 0; k < nlen; k++) {
      unsigned char ca = (unsigned char)tolower((unsigned char)hay[i + k]);
      unsigned char cb = (unsigned char)tolower((unsigned char)needle[k]);
      if (ca != cb) {
        eq = 0;
        break;
      }
    }
    if (eq) {
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Unwraps balanced outer grouping parentheses `((expr)) -> expr` on a
 * half-open token slice `[*io_s, *io_e)`.
 */
NO_DISCARD cdd_c_error_t(msvc_unwrap_outer_parens)(const cdd_token_t *toks,
                                                   size_t *io_s, size_t *io_e) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (*io_s + 2 <= *io_e && toks[*io_s].kind == CDD_TOKEN_LPAREN &&
         toks[*io_e - 1].kind == CDD_TOKEN_RPAREN) {
    size_t pk;
    int pd = 0;
    int wraps = 1;
    for (pk = *io_s; pk < *io_e; pk++) {
      if (toks[pk].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (toks[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0 && pk + 1 < *io_e) {
          wraps = 0;
          break;
        }
      }
    }
    if (!wraps)
      break;
    (*io_s)++;
    (*io_e)--;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `tok->start[0..tok->length)` contains NUL-terminated
 * substring `sub` without requiring NUL termination on `tok->start`.
 */
NO_DISCARD cdd_c_error_t(msvc_tok_contains_str)(const cdd_token_t *tok,
                                                const char *sub, int *out_has) {
  size_t slen = strlen(sub);
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  if (tok->length < slen)
    return CDD_C_SUCCESS;
  for (k = 0; k + slen <= tok->length; k++) {
    if (memcmp(tok->start + k, sub, slen) == 0) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends `word[0..wlen)` onto `buf` separated by a single space when
 * `*io_pos > 0` and sufficient capacity remains.
 */
NO_DISCARD cdd_c_error_t(msvc_append_word_buf)(char *buf, size_t cap,
                                               size_t *io_pos,
                                               const uint8_t *word,
                                               size_t wlen) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (*io_pos + wlen + 2 < cap) {
    if (*io_pos > 0)
      buf[(*io_pos)++] = ' ';
    memcpy(buf + *io_pos, word, wlen);
    *io_pos += wlen;
    buf[*io_pos] = '\0';
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Looks up a symbol of exact `expected_kind` in `scope` (filtering out
 * same-namespace symbols of different kinds, e.g. `VARIABLE` vs `TYPEDEF`).
 */
NO_DISCARD cdd_c_error_t(msvc_lookup_exact_sym)(
    const cdd_cst_scope_t *scope, const char *name,
    enum cdd_cst_symbol_kind_t expected_kind, cdd_cst_symbol_t **out_sym) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  for (; scope != NULL; scope = scope->parent) {
    cdd_cst_symbol_t *sym;
    for (sym = scope->symbols; sym != NULL; sym = sym->next) {
      if (sym->kind == expected_kind && strcmp(sym->name, name) == 0) {
        *out_sym = sym;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Locates the `(`..`)` span and top-level `;` separators of a `for`
 * header starting at `for_tok` (`toks[for_tok]` is `for`).
 */
NO_DISCARD cdd_c_error_t(msvc_find_for_header_semis)(
    const cdd_token_t *toks, size_t for_tok, size_t limit, size_t *out_lp,
    size_t *out_rp, size_t *out_semi1, size_t *out_semi2) {
  size_t flp = 0;
  size_t frp = limit;
  int fpd = 0;
  size_t fk;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_lp = 0;
  *out_rp = limit;
  *out_semi1 = 0;
  *out_semi2 = 0;
  rc = c_low_next_nz(toks, for_tok + 1, limit, &flp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (flp >= limit || toks[flp].kind != CDD_TOKEN_LPAREN)
    return CDD_C_SUCCESS;
  rc = c_low_find_matching_delim(toks, flp, limit, &frp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (frp >= limit)
    return CDD_C_SUCCESS;
  *out_lp = flp;
  *out_rp = frp;
  fk = flp + 1;
  for (;;) {
    int delta;
    rc = c_low_next_nz(toks, fk, frp, &fk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fk >= frp)
      break;
    delta = C_LOW_TOK_NEST_DELTA(toks[fk].kind);
    if (delta > 0) {
      fpd++;
    } else if (delta < 0) {
      fpd -= (fpd > 0);
    } else if (fpd == 0 && toks[fk].kind == CDD_TOKEN_SEMICOLON) {
      if (*out_semi1 == 0) {
        *out_semi1 = fk;
      } else {
        *out_semi2 = fk;
        break;
      }
    }
    fk++;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `toks[hk]` is a control-header keyword (`if`, `while`,
 * `switch`, or `for`) whose `( ... )` precedes an inner statement.
 */
NO_DISCARD cdd_c_error_t msvc_is_paren_ctrl_hdr(const cdd_token_t *toks,
                                                size_t st_s, size_t rp_idx,
                                                int *out_is_hdr) {
  static const char *const k_hdr_kws[] = {"if", "while", "switch", "for"};
  size_t hk = 0;
  cdd_c_error_t rc;
  *out_is_hdr = 0;
  rc = c_low_next_nz(toks, st_s, rp_idx, &hk);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return msvc_tok_in_words(&toks[hk], k_hdr_kws, 4, out_is_hdr);
}

/*
 * @brief Non-destructively prepends `prefix` onto the first non-empty token and
 * appends `suffix` onto the last non-empty token in `[s..e_excl)`.
 */
NO_DISCARD cdd_c_error_t msvc_wrap_nz_span(cdd_cst_tree_t *tree, size_t s,
                                           size_t e_excl, const char *prefix,
                                           const char *suffix) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t first_i = s;
  size_t last_k = e_excl;
  cdd_c_error_t rc;
  rc = c_low_next_nz(toks, s, e_excl, &first_i);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_prev_nz(toks, e_excl, &last_k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (prefix[0] != '\0') {
    rc = c_low_prepend_tok(tree, &toks[first_i], prefix);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (suffix[0] != '\0') {
    rc = c_low_append_tok(tree, &toks[last_k - 1], suffix);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts named formal parameters from function definition `fn`
 * (`fn->start_tok .. fn->body_lb_tok`).
 */
NO_DISCARD cdd_c_error_t(msvc_extract_fn_param_decls)(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_fn_range_t *fn, struct msvc_fn_param_decl_t *out_params,
    size_t max_params, size_t *out_num) {
  static const char *const k_quals_and_attrs[] = {
      "const",        "volatile",     "restrict",      "__restrict",
      "__restrict__", "register",     "UNUSED_PARAM",  "ATTRIBUTE_UNUSED",
      "ARG_UNUSED",   "MAYBE_UNUSED", "__unused",      "_U_",
      "FAST_FUNC",    "NORETURN",     "ALWAYS_INLINE", "NOINLINE"};
  static const char *const k_type_specs[] = {
      "void",     "char",      "short",    "int",      "long",    "float",
      "double",   "signed",    "unsigned", "_Bool",    "bool",    "struct",
      "union",    "enum",      "size_t",   "ssize_t",  "SSIZE_T", "ptrdiff_t",
      "intptr_t", "uintptr_t", "int8_t",   "uint8_t",  "int16_t", "uint16_t",
      "int32_t",  "uint32_t",  "int64_t",  "uint64_t", "wchar_t", "wint_t",
      "char16_t", "char32_t",  "__int64"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t rp = 0;
  size_t lp = 0;
  size_t pk = 0;
  int pd;
  size_t seg_s;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_num = 0;
  rc = c_low_prev_nz(toks, fn->body_lb_tok, &rp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (rp <= fn->start_tok + 1 || toks[rp - 1].kind != CDD_TOKEN_RPAREN)
    return CDD_C_SUCCESS;
  rp--;
  lp = rp;
  pd = 1;
  while (pd > 0) {
    rc = c_low_prev_nz(toks, lp, &lp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    lp--;
    if (toks[lp].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (toks[lp].kind == CDD_TOKEN_LPAREN)
      pd--;
  }

  /* Handle function returning function pointer: `void (*fn(int a))(int)` */
  rc = c_low_prev_nz(toks, lp, &pk);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (toks[pk - 1].kind == CDD_TOKEN_RPAREN) {
    size_t inner_rp = 0;
    rc = c_low_prev_nz(toks, pk - 1, &inner_rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[inner_rp - 1].kind == CDD_TOKEN_RPAREN) {
      size_t ilp = inner_rp - 1;
      int ipd = 1;
      while (ipd > 0) {
        rc = c_low_prev_nz(toks, ilp, &ilp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        ilp--;
        if (toks[ilp].kind == CDD_TOKEN_RPAREN)
          ipd++;
        else if (toks[ilp].kind == CDD_TOKEN_LPAREN)
          ipd--;
      }
      lp = ilp;
      rp = inner_rp - 1;
    }
  }

  seg_s = lp + 1;
  pd = 0;
  for (k = lp + 1; k <= rp; k++) {
    if (k < rp) {
      int delta;
      if (toks[k].length == 0)
        continue;
      delta = C_LOW_TOK_NEST_DELTA(toks[k].kind);
      if (delta > 0) {
        pd++;
        continue;
      }
      if (delta < 0) {
        pd -= (pd > 0);
        continue;
      }
    }
    if (k == rp || (pd == 0 && toks[k].kind == CDD_TOKEN_COMMA)) {
      size_t ps = 0;
      size_t pe = 0;
      int is_reg = 0;
      int is_decayed_fn = 0;
      int is_restrict = 0;
      int has_type_pfx = 0;
      size_t fptr_name = 0;
      size_t plain_name = 0;
      size_t nz_cnt = 0;
      size_t sk;
      int spd = 0;
      rc = c_low_next_nz(toks, seg_s, k, &ps);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, k, &pe);
      if (rc != CDD_C_SUCCESS)
        return rc;
      seg_s = k + 1;
      if (ps >= pe || toks[ps].kind == CDD_TOKEN_DOT)
        continue;

      for (sk = ps; sk < pe; sk++) {
        static const char *const k_rest_kws[] = {"restrict", "__restrict",
                                                 "__restrict__"};
        int eq_reg = 0;
        int eq_rest = 0;
        if (toks[sk].length == 0)
          continue;
        nz_cnt++;
        rc = c_low_tok_eq(&toks[sk], "register", &eq_reg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_reg)
          is_reg = 1;
        rc = msvc_tok_in_words(&toks[sk], k_rest_kws, 3, &eq_rest);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_rest)
          is_restrict = 1;
        if (toks[sk].kind == CDD_TOKEN_LPAREN) {
          if (spd == 0) {
            size_t fk = 0;
            rc = c_low_next_nz(toks, sk + 1, pe + 1, &fk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (toks[fk].kind == CDD_TOKEN_STAR) {
              fk++;
              for (;;) {
                int is_cvr = 0;
                rc = c_low_next_nz(toks, fk, pe + 1, &fk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (toks[fk].kind == CDD_TOKEN_STAR) {
                  fk++;
                  continue;
                }
                rc = c_low_is_cvr_qual_tok(&toks[fk], &is_cvr);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_cvr)
                  break;
                fk++;
              }
              if (toks[fk].kind == CDD_TOKEN_IDENTIFIER)
                fptr_name = fk;
            } else if (plain_name != 0) {
              is_decayed_fn = 1;
            }
          }
          spd++;
        } else if (C_LOW_TOK_NEST_DELTA(toks[sk].kind) > 0) {
          spd++;
        } else if (C_LOW_TOK_NEST_DELTA(toks[sk].kind) < 0) {
          spd -= (spd > 0);
        } else if (spd == 0 && (toks[sk].kind == CDD_TOKEN_STAR ||
                                toks[sk].kind == CDD_TOKEN_KEYWORD_INT ||
                                toks[sk].kind == CDD_TOKEN_KEYWORD_STRUCT)) {
          has_type_pfx = 1;
          plain_name = 0;
        } else if (spd == 0 && !is_decayed_fn &&
                   toks[sk].kind == CDD_TOKEN_IDENTIFIER) {
          size_t nx_p = 0;
          int is_qa = 0;
          int is_ts = 0;
          int prev_agg = 0;
          rc = c_low_next_nz(toks, sk + 1, pe, &nx_p);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nx_p < pe && toks[nx_p].kind == CDD_TOKEN_LPAREN) {
            size_t mrp = nx_p;
            size_t in_s = 0;
            rc = c_low_find_matching_delim(toks, nx_p, pe, &mrp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_next_nz(toks, nx_p + 1, mrp, &in_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (in_s >= mrp || toks[in_s].kind != CDD_TOKEN_STAR) {
              if (sk == ps || (has_type_pfx && plain_name != 0) ||
                  (toks[sk].length > 3 &&
                   memcmp(toks[sk].start, "IF_", 3) == 0)) {
                sk = mrp;
                continue;
              }
              {
                size_t in_e = 0;
                rc = c_low_prev_nz(toks, mrp, &in_e);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (in_s + 1 == in_e &&
                    toks[in_s].kind == CDD_TOKEN_IDENTIFIER) {
                  int in_ts = 0;
                  cdd_cst_symbol_t *in_td = NULL;
                  char inm[96];
                  rc = msvc_tok_in_words(
                      &toks[in_s], k_type_specs,
                      sizeof(k_type_specs) / sizeof(k_type_specs[0]), &in_ts);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  CDD_SNPRINTF(inm, sizeof(inm), "%.*s", (int)toks[in_s].length,
                               (const char *)toks[in_s].start);
                  rc = msvc_lookup_exact_sym(sem_env->global_scope, inm,
                                             CDD_CST_SYMBOL_TYPEDEF, &in_td);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!in_ts && in_td == NULL) {
                    has_type_pfx = 1;
                    plain_name = in_s;
                    sk = mrp;
                    continue;
                  }
                }
              }
            }
          }
          rc = msvc_tok_in_words(
              &toks[sk], k_quals_and_attrs,
              sizeof(k_quals_and_attrs) / sizeof(k_quals_and_attrs[0]), &is_qa);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_qa) {
            size_t qi;
            for (qi = 0; qi < sem_env->num_qual_macros; qi++) {
              if (sem_env->qual_macro_empty[qi] <= 1 &&
                  toks[sk].length == strlen(sem_env->qual_macros[qi]) &&
                  memcmp(toks[sk].start, sem_env->qual_macros[qi],
                         toks[sk].length) == 0) {
                is_qa = 1;
                break;
              }
            }
          }
          if (!is_qa) {
            rc = msvc_tok_in_words(
                &toks[sk], k_type_specs,
                sizeof(k_type_specs) / sizeof(k_type_specs[0]), &is_ts);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (is_ts) {
            has_type_pfx = 1;
            plain_name = 0;
          } else if (!is_qa && sk > ps) {
            rc = msvc_tok_in_words(&toks[sk - 1], k_agg_kws, 3, &prev_agg);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!is_qa && !is_ts && !prev_agg) {
            int has_lc = 0;
            int is_dunder = (toks[sk].length >= 2 && toks[sk].start[0] == '_' &&
                             toks[sk].start[1] == '_');
            size_t ci;
            for (ci = 0; ci < toks[sk].length; ci++) {
              if (islower((unsigned char)toks[sk].start[ci])) {
                has_lc = 1;
                break;
              }
            }
            if (plain_name == 0) {
              plain_name = sk;
            } else if (!has_type_pfx || (has_lc && !is_dunder)) {
              has_type_pfx = 1;
              plain_name = sk;
            }
          }
        }
      }

      if (*out_num >= max_params)
        break;
      if (fptr_name != 0) {
        out_params[*out_num].name_tok = fptr_name;
        out_params[*out_num].is_reg = is_reg;
        out_params[*out_num].is_decayed_fn = 0;
        out_params[*out_num].is_restrict = is_restrict;
        (*out_num)++;
      } else if (plain_name != 0 && nz_cnt >= 2) {
        int is_td_only = 0;
        if (toks[plain_name].length < 96) {
          char tnm[96];
          cdd_cst_symbol_t *tsym = NULL;
          memcpy(tnm, toks[plain_name].start, toks[plain_name].length);
          tnm[toks[plain_name].length] = '\0';
          rc = msvc_lookup_exact_sym(sem_env->global_scope, tnm,
                                     CDD_CST_SYMBOL_TYPEDEF, &tsym);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (tsym != NULL) {
            is_td_only = 1;
          }
        }
        if (!is_td_only) {
          out_params[*out_num].name_tok = plain_name;
          out_params[*out_num].is_reg = is_reg;
          out_params[*out_num].is_decayed_fn = is_decayed_fn;
          out_params[*out_num].is_restrict = is_restrict;
          (*out_num)++;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
