/**
 * @file c_lowering_legacy_helpers.c
 * @brief Shared token, scope, type-starter, and constant-expression helpers for
 * legacy lowering.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_legacy_helpers.c`. */
#define C_LOW_FILE_SALT 0x21000
#endif

/* See c_lowering_legacy_internal.h for `c_low_sym_has_fields` documentation. */
NO_DISCARD cdd_c_error_t(c_low_sym_has_fields)(const cdd_cst_symbol_t *sym,
                                               int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = (sym != NULL && sym->fields != NULL) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_step_past_comma` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_step_past_comma)(const cdd_token_t *toks,
                                                size_t ee, size_t limit,
                                                size_t *out_next) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_next = (ee < limit && toks[ee].kind == CDD_TOKEN_COMMA) ? (ee + 1) : ee;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_init_sep_or_pp` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_is_init_sep_or_pp)(const cdd_token_t *tok,
                                                  int *out_is_sep) {
  int is_pp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 0 || tok->kind == CDD_TOKEN_COMMA) {
    *out_is_sep = 1;
    return CDD_C_SUCCESS;
  }
  rc = c_low_is_pp_tok(tok, &is_pp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_is_sep = is_pp ? 1 : 0;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_whole_call_item`
 * documentation. */
NO_DISCARD cdd_c_error_t(c_low_is_whole_call_item)(const cdd_token_t *toks,
                                                   size_t vs, size_t ve,
                                                   int *out_is_call) {
  int is_id = 0;
  size_t md = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_call = 0;
  if (vs + 2 >= ve)
    return CDD_C_SUCCESS;
  rc = c_low_is_ident_tok(&toks[vs], &is_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_id || toks[vs + 1].kind != CDD_TOKEN_LPAREN ||
      toks[ve - 1].kind != CDD_TOKEN_RPAREN) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_find_matching_delim(toks, vs + 1, ve, &md);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_is_call = (md == ve - 1) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_find_top_assign` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_find_top_assign)(const cdd_token_t *toks,
                                                size_t start, size_t ve,
                                                size_t *out_eq) {
  size_t eq_k = start;
  int dpd = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (eq_k < ve) {
    int dlt = C_LOW_TOK_NEST_DELTA(toks[eq_k].kind);
    if (dlt != 0)
      dpd += dlt;
    else if (dpd == 0 && toks[eq_k].kind == CDD_TOKEN_ASSIGN)
      break;
    eq_k++;
  }
  *out_eq = eq_k;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_tag_kw` documentation. */
NO_DISCARD cdd_c_error_t(c_low_is_tag_kw)(const cdd_token_t *tok,
                                          int *out_is_tag) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_tag = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}

/*
 * @brief Inserts `ins` immediately after the opening `{` character of `tok`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Opening `{` token.
 * @param[in] ins Text to insert right after `{`.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_insert_after_lbrace(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                        const char *ins) {
  size_t ilen = strlen(ins);
  size_t tail = tok->length - 1;
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(1 + ilen + tail + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  buf[0] = '{';
  memcpy(buf + 1, ins, ilen);
  if (tail > 0)
    memcpy(buf + 1 + ilen, tok->start + 1, tail);
  buf[1 + ilen + tail] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled, 1 + ilen + tail);
}

/* See c_lowering_legacy_internal.h for `c_low_node_tok_bounds` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_node_tok_bounds)(const cdd_cst_tree_t *tree,
                                                const cdd_cst_node_t *node,
                                                size_t *io_first,
                                                size_t *io_last,
                                                int *io_found) {
  size_t i;
  const cdd_token_t *base;
  size_t n_base;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  base = tree->base_tokens->tokens;
  n_base = tree->base_tokens->size;
  if (!node)
    return CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[i].val.token;
      if (tk >= base && tk < base + n_base) {
        size_t idx = (size_t)(tk - base);
        if (!*io_found) {
          *io_first = idx;
          *io_found = 1;
        }
        *io_last = idx;
      }
    } else {
      cdd_c_error_t rc = c_low_node_tok_bounds(tree, node->children[i].val.node,
                                               io_first, io_last, io_found);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the innermost lexical scope in `ctx->sem_env` spanning
 * `tok_idx`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] scope Candidate scope node (start at `global_scope`).
 * @param[in] tok_idx Target token index in `ctx->tree->base_tokens`.
 * @param[out] out_scope Receives innermost `cdd_cst_scope_t *` containing
 * `tok_idx`.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t(c_low_scope_at_tok)(const struct c_lowering_ctx_t *ctx,
                                  const cdd_cst_scope_t *scope, size_t tok_idx,
                                  const cdd_cst_scope_t **out_scope) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_scope = scope;
  for (i = 0; i < scope->num_children; i++) {
    const cdd_cst_scope_t *ch = scope->children[i];
    size_t f_idx = 0, l_idx = 0;
    int found = 0;
    cdd_c_error_t rc =
        c_low_node_tok_bounds(ctx->tree, ch->ast_node, &f_idx, &l_idx, &found);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (found && tok_idx >= f_idx && tok_idx <= l_idx) {
      return c_low_scope_at_tok(ctx, ch, tok_idx, out_scope);
    }
  }
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_tok_is_agg_kw` documentation. */
NO_DISCARD cdd_c_error_t(c_low_tok_is_agg_kw)(const cdd_token_t *tok,
                                              int *out_is_agg) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_agg = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_const_qual_tok` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_is_const_qual_tok)(const cdd_token_t *tok,
                                                  int *out_is_c) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_c = ((tok->length == 5 && memcmp(tok->start, "const", 5) == 0) ||
               (tok->length == 7 && memcmp(tok->start, "__const", 7) == 0) ||
               (tok->length == 9 && memcmp(tok->start, "__const__", 9) == 0))
                  ? 1
                  : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if an object-like `#define` macro replacement body expands
 * purely to valid C type specifiers (e.g. `size_t`, `unsigned char *`,
 * `const struct Foo *`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] body Trimmed macro replacement body.
 * @param[in] depth Current macro alias recursion depth (`0..3`).
 * @param[out] out_is_ty Set to 1 if `body` is a valid C type specifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_macro_body_is_type(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const char *body, int depth, int *out_is_ty);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_macro_body_is_type`. */
#define c_low_macro_body_is_type(ctx, sc, body, depth, out_is_ty)              \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_macro_body_is_type((ctx), (sc), (body), (depth), (out_is_ty)))
#endif

/* Checks if an object-like `#define` macro replacement body expands purely to
   valid C type specifiers. */
static NO_DISCARD cdd_c_error_t(c_low_macro_body_is_type)(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const char *body, int depth, int *out_is_ty) {
  size_t len = strlen(body);
  size_t p = 0;
  int saw_word = 0;
  int after_tag = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ty = 0;
  if (depth > 3 || len == 0)
    return CDD_C_SUCCESS;
  while (p < len) {
    if (body[p] == ' ' || body[p] == '\t') {
      p++;
      continue;
    }
    if (body[p] == '*') {
      if (!saw_word || after_tag)
        return CDD_C_SUCCESS;
      p++;
      continue;
    }
    if (C_LOW_IS_ID_START(body[p])) {
      size_t ws = p++;
      size_t wl;
      while (p < len && C_LOW_IS_ID_CHAR(body[p]))
        p++;
      wl = p - ws;
      if (after_tag) {
        after_tag = 0;
        saw_word = 1;
        continue;
      }
      if ((wl == 6 && memcmp(body + ws, "struct", 6) == 0) ||
          (wl == 5 && memcmp(body + ws, "union", 5) == 0) ||
          (wl == 4 && memcmp(body + ws, "enum", 4) == 0)) {
        after_tag = 1;
        continue;
      }
      {
        cdd_token_t synth;
        int sub_ty = 0;
        memset(&synth, 0, sizeof(synth));
        synth.kind = (wl == 3 && memcmp(body + ws, "int", 3) == 0)
                         ? CDD_TOKEN_KEYWORD_INT
                         : CDD_TOKEN_IDENTIFIER;
        synth.start = (const uint8_t *)(body + ws);
        synth.length = wl;
        if (wl < 120) {
          char sub_nm[128];
          cdd_cst_symbol_t *ts = NULL;
          memcpy(sub_nm, body + ws, wl);
          sub_nm[wl] = '\0';
          rc = c_low_opt_scope_lookup(sc, sub_nm, CDD_CST_SYMBOL_TYPEDEF, &ts);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (ts != NULL)
            sub_ty = 1;
        }
        if (!sub_ty) {
          struct c_lowering_ctx_t sub_ctx = *ctx;
          sub_ctx.active_local_macros = NULL;
          sub_ctx.active_tu_macros = NULL;
          rc = c_low_tok_is_type_starter(&sub_ctx, &synth, &sub_ty);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!sub_ty) {
          const struct c_low_tu_macro_t *mm = NULL;
          if (ctx->active_local_macros != NULL) {
            rc = c_low_find_macro(ctx->active_local_macros, body + ws, wl, &mm);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!mm) {
            rc = c_low_find_macro(ctx->active_tu_macros, body + ws, wl, &mm);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (mm && !mm->is_func) {
            rc =
                c_low_macro_body_is_type(ctx, sc, mm->body, depth + 1, &sub_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (!sub_ty)
          return CDD_C_SUCCESS;
        saw_word = 1;
      }
      continue;
    }
    return CDD_C_SUCCESS;
  }
  *out_is_ty = (saw_word && !after_tag) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_tok_is_type_starter`
 * documentation. */
NO_DISCARD
cdd_c_error_t(c_low_tok_is_type_starter)(const struct c_lowering_ctx_t *ctx,
                                         const cdd_token_t *tok,
                                         int *out_is_type) {
  static const char *const k_starters[] = {"void",
                                           "char",
                                           "short",
                                           "int",
                                           "long",
                                           "float",
                                           "double",
                                           "signed",
                                           "unsigned",
                                           "_Bool",
                                           "bool",
                                           "const",
                                           "__const",
                                           "__const__",
                                           "volatile",
                                           "__volatile",
                                           "__volatile__",
                                           "register",
                                           "auto",
                                           "size_t",
                                           "ssize_t",
                                           "ptrdiff_t",
                                           "intptr_t",
                                           "uintptr_t",
                                           "int8_t",
                                           "int16_t",
                                           "int32_t",
                                           "int64_t",
                                           "uint8_t",
                                           "uint16_t",
                                           "uint32_t",
                                           "uint64_t",
                                           "_Fcomplex",
                                           "_Dcomplex",
                                           "_Lcomplex",
                                           "cdd_int128_t",
                                           "cdd_uint128_t",
                                           "union",
                                           "enum",
                                           "_Alignas",
                                           "FILE",
                                           "fpos_t",
                                           "va_list",
                                           "time_t",
                                           "clock_t",
                                           "div_t",
                                           "ldiv_t",
                                           "jmp_buf",
                                           "sig_atomic_t",
                                           "wchar_t",
                                           "wint_t",
                                           "mbstate_t",
                                           "wctype_t",
                                           "wctrans_t",
                                           "max_align_t",
                                           "char8_t",
                                           "char16_t",
                                           "char32_t",
                                           "intmax_t",
                                           "uintmax_t",
                                           "lldiv_t",
                                           "imaxdiv_t",
                                           "int_least8_t",
                                           "int_least16_t",
                                           "int_least32_t",
                                           "int_least64_t",
                                           "uint_least8_t",
                                           "uint_least16_t",
                                           "uint_least32_t",
                                           "uint_least64_t",
                                           "int_fast8_t",
                                           "int_fast16_t",
                                           "int_fast32_t",
                                           "int_fast64_t",
                                           "uint_fast8_t",
                                           "uint_fast16_t",
                                           "uint_fast32_t",
                                           "uint_fast64_t",
                                           "DIR",
                                           "mode_t",
                                           "off_t",
                                           "off64_t",
                                           "pid_t",
                                           "uid_t",
                                           "gid_t",
                                           "id_t",
                                           "dev_t",
                                           "ino_t",
                                           "nlink_t",
                                           "blksize_t",
                                           "blkcnt_t",
                                           "fsblkcnt_t",
                                           "fsfilcnt_t",
                                           "useconds_t",
                                           "suseconds_t",
                                           "clockid_t",
                                           "timer_t",
                                           "key_t",
                                           "sigjmp_buf",
                                           "sigset_t",
                                           "locale_t",
                                           "nl_item",
                                           "fd_set",
                                           "socklen_t",
                                           "sa_family_t",
                                           "in_port_t",
                                           "in_addr_t",
                                           "pthread_t",
                                           "pthread_mutex_t",
                                           "pthread_cond_t",
                                           "pthread_key_t",
                                           "pthread_once_t",
                                           "pthread_rwlock_t",
                                           "sem_t",
                                           "regex_t",
                                           "regmatch_t",
                                           "regoff_t"};
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_type = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_INT ||
      tok->kind == CDD_TOKEN_KEYWORD_STRUCT ||
      tok->kind == CDD_TOKEN_KEYWORD___INT128) {
    *out_is_type = 1;
    return CDD_C_SUCCESS;
  }
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  if (tok->length >= 10 && memcmp(tok->start, "__declspec", 10) == 0) {
    *out_is_type = 1;
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < sizeof(k_starters) / sizeof(k_starters[0]); k++) {
    size_t kl = strlen(k_starters[k]);
    if (tok->length == kl && memcmp(tok->start, k_starters[k], kl) == 0) {
      *out_is_type = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tok->length < 120) {
    char nm[128];
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
    cdd_cst_symbol_t *tsym = NULL;
    if (ctx->active_tok_idx > 0) {
      rc = c_low_scope_at_tok(ctx, sc, ctx->active_tok_idx, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    memcpy(nm, tok->start, tok->length);
    nm[tok->length] = '\0';
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_TYPEDEF, &tsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tsym != NULL) {
      *out_is_type = 1;
      return CDD_C_SUCCESS;
    }
    {
      const struct c_low_tu_macro_t *mm = NULL;
      if (ctx->active_local_macros != NULL) {
        rc = c_low_find_macro(ctx->active_local_macros,
                              (const char *)tok->start, tok->length, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!mm && ctx->active_tu_macros != NULL) {
        rc = c_low_find_macro(ctx->active_tu_macros, (const char *)tok->start,
                              tok->length, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (mm && !mm->is_func) {
        rc = c_low_macro_body_is_type(ctx, sc, mm->body, 0, out_is_type);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_syntactic_decl_head`
 * documentation. */
NO_DISCARD
cdd_c_error_t(c_low_is_syntactic_decl_head)(const struct c_lowering_ctx_t *ctx,
                                            const cdd_token_t *toks, size_t pos,
                                            size_t limit, int *out_is_decl) {
  static const char *const k_non_ty_kw[] = {
      "if",         "else",     "while",         "do",          "for",
      "switch",     "case",     "default",       "return",      "goto",
      "break",      "continue", "sizeof",        "typeof",      "__typeof",
      "__typeof__", "_Alignof", "__alignof",     "__alignof__", "asm",
      "__asm",      "__asm__",  "__extension__", "_Pragma"};
  const cdd_token_t *id1 = &toks[pos];
  int is_id1 = 0;
  size_t k;
  size_t nx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  rc = c_low_is_ident_tok(id1, &is_id1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_id1 || id1->length >= 120)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_non_ty_kw) / sizeof(k_non_ty_kw[0]); k++) {
    size_t kl = strlen(k_non_ty_kw[k]);
    if (id1->length == kl && memcmp(id1->start, k_non_ty_kw[k], kl) == 0)
      return CDD_C_SUCCESS;
  }
  {
    const struct c_low_tu_macro_t *mm = NULL;
    if (ctx->active_local_macros != NULL) {
      rc = c_low_find_macro(ctx->active_local_macros, (const char *)id1->start,
                            id1->length, &mm);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!mm) {
      rc = c_low_find_macro(ctx->active_tu_macros, (const char *)id1->start,
                            id1->length, &mm);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (mm != NULL)
      return CDD_C_SUCCESS;
    {
      char mnm[128];
      size_t di;
      memcpy(mnm, id1->start, id1->length);
      mnm[id1->length] = '\0';
      for (di = 0; di < pos; di++) {
        if (toks[di].kind == CDD_TOKEN_PREPROC_DEFINE) {
          const char *ds = (const char *)toks[di].start;
          size_t dl = toks[di].length;
          size_t dp = 0;
          int hw = 0;
          rc = c_low_skip_hspace(ds, 1, dl, &dp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_skip_hspace(ds, dp + 6, dl, &dp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_has_word_at(ds, dl, dp, mnm, &hw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hw)
            return CDD_C_SUCCESS;
        }
      }
    }
  }

  rc = c_low_next_nz(toks, pos + 1, limit, &nx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (1) {
    int is_cvr = 0;
    rc = c_low_is_cvr_qual_tok(&toks[nx], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_cvr)
      break;
    rc = c_low_next_nz(toks, nx + 1, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (toks[nx].kind == CDD_TOKEN_STAR) {
    char nm[128];
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
    cdd_cst_symbol_t *vsym = NULL;
    int id2_ok = 0;
    size_t after_id2 = 0;
    rc = c_low_scope_at_tok(ctx, sc, pos, &sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memcpy(nm, id1->start, id1->length);
    nm[id1->length] = '\0';
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_VARIABLE, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_FUNCTION, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;

    rc = c_low_next_nz(toks, nx + 1, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (1) {
      int is_cvr = 0;
      if (toks[nx].kind == CDD_TOKEN_STAR) {
        rc = c_low_next_nz(toks, nx + 1, limit, &nx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      rc = c_low_is_cvr_qual_tok(&toks[nx], &is_cvr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_cvr)
        break;
      rc = c_low_next_nz(toks, nx + 1, limit, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = c_low_is_ident_tok(&toks[nx], &id2_ok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!id2_ok)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, nx + 1, limit, &after_id2);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[after_id2].kind == CDD_TOKEN_ASSIGN ||
        toks[after_id2].kind == CDD_TOKEN_COMMA ||
        toks[after_id2].kind == CDD_TOKEN_SEMICOLON ||
        toks[after_id2].kind == CDD_TOKEN_LBRACKET) {
      *out_is_decl = 1;
    }
    return CDD_C_SUCCESS;
  }

  {
    int id2_ok = 0;
    size_t after_id2 = 0;
    rc = c_low_is_ident_tok(&toks[nx], &id2_ok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!id2_ok)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, nx + 1, limit, &after_id2);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[after_id2].kind == CDD_TOKEN_ASSIGN ||
        toks[after_id2].kind == CDD_TOKEN_LBRACKET ||
        toks[after_id2].kind == CDD_TOKEN_COMMA ||
        toks[after_id2].kind == CDD_TOKEN_SEMICOLON) {
      *out_is_decl = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_const_init_expr`
 * documentation. */
NO_DISCARD
cdd_c_error_t(c_low_is_const_init_expr)(const struct c_lowering_ctx_t *ctx,
                                        const cdd_token_t *toks, size_t s,
                                        size_t e_excl, int *out_is_const) {
  size_t k;
  int dead_if_d = 0;
  const cdd_cst_scope_t *cur_sc = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_const = 1;
  rc = c_low_scope_at_tok(ctx, ctx->sem_env->global_scope, s, &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    int is_pp = 0;
    int is_id = 0;
    if (tk->length == 0)
      continue;
    rc = c_low_is_pp_tok(tk, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      if (dead_if_d > 0) {
        if (tk->kind == CDD_TOKEN_PREPROC_IFDEF ||
            tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          dead_if_d++;
        } else if (tk->kind == CDD_TOKEN_PREPROC_ENDIF) {
          dead_if_d--;
        } else if (dead_if_d == 1 && (tk->kind == CDD_TOKEN_PREPROC_ELSE ||
                                      tk->kind == CDD_TOKEN_PREPROC_ELIF)) {
          dead_if_d = 0;
        }
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF) {
        const char *ps = (const char *)tk->start;
        size_t pl = tk->length;
        size_t pp = 0;
        int hw = 0;
        rc = c_low_skip_hspace(ps, 1, pl, &pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_has_word_at(ps, pl, pp, "if", &hw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (hw) {
          rc = c_low_skip_hspace(ps, pp + 2, pl, &pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_has_word_at(ps, pl, pp, "0", &hw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hw)
            dead_if_d = 1;
        }
      }
      continue;
    }
    if (dead_if_d > 0)
      continue;

    rc = c_low_is_ident_tok(tk, &is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_id) {
      static const char *const k_ci_sz[] = {"sizeof", "_Alignof", "__alignof",
                                            "offsetof"};
      size_t prev_nz = 0;
      size_t next_nz = 0;
      size_t oi;
      int is_sz_op = 0;
      int eq_null = 0;

      rc = c_low_prev_nz(toks, k, &prev_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, k + 1, e_excl, &next_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (prev_nz > s && (toks[prev_nz - 1].kind == CDD_TOKEN_DOT ||
                          toks[prev_nz - 1].kind == CDD_TOKEN_ARROW))
        continue;
      for (oi = 0; oi < sizeof(k_ci_sz) / sizeof(k_ci_sz[0]); oi++) {
        int eq_sz = 0;
        rc = c_low_tok_eq(tk, k_ci_sz[oi], &eq_sz);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_sz) {
          is_sz_op = 1;
          break;
        }
      }
      if (is_sz_op) {
        if (toks[next_nz].kind == CDD_TOKEN_LPAREN) {
          rc = c_low_find_matching_delim(toks, next_nz, e_excl, &k);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        continue;
      }
      rc = c_low_tok_eq(tk, "NULL", &eq_null);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_null)
        continue;
      /* Builtin C cast keywords inside `(unsigned long)1` */
      {
        int is_bt = 0;
        rc = c_low_tok_is_type_starter(ctx, tk, &is_bt);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_bt)
          continue;
      }
      if (tk->length < 120) {
        char nm[128];
        cdd_cst_symbol_t *es = NULL;
        cdd_cst_symbol_t *vs = NULL;
        cdd_cst_symbol_t *fs = NULL;
        memcpy(nm, tk->start, tk->length);
        nm[tk->length] = '\0';
        rc = c_low_opt_scope_lookup(cur_sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT,
                                    &es);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (es != NULL)
          continue;
        /* Check if `nm` is a variable in local or global scope */
        rc = c_low_opt_scope_lookup(cur_sc, nm, CDD_CST_SYMBOL_VARIABLE, &vs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (vs != NULL) {
          cdd_cst_symbol_t *gvs = NULL;
          rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                      CDD_CST_SYMBOL_VARIABLE, &gvs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          /* Address of global object `&g` or global array decay `g_arr` is a
             valid C89 link-time address constant */
          if (gvs == vs && ((prev_nz > s && toks[prev_nz - 1].length == 1 &&
                             toks[prev_nz - 1].start[0] == '&') ||
                            (strchr(vs->type_str, '[') != NULL &&
                             toks[next_nz].kind != CDD_TOKEN_LBRACKET))) {
            continue;
          }
          *out_is_const = 0;
          return CDD_C_SUCCESS;
        }
        /* Function name used as function-pointer constant (not called) */
        rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                    CDD_CST_SYMBOL_FUNCTION, &fs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fs != NULL && toks[next_nz].kind != CDD_TOKEN_LPAREN) {
          continue;
        }
        /* Non-call uppercase macro identifier (from header or `#define`) */
        if (toks[next_nz].kind != CDD_TOKEN_LPAREN) {
          size_t ui;
          int has_upper = 0, has_lower = 0;
          for (ui = 0; ui < tk->length; ui++) {
            if (isupper((unsigned char)tk->start[ui]))
              has_upper = 1;
            else if (islower((unsigned char)tk->start[ui]))
              has_lower = 1;
          }
          if (has_upper && !has_lower)
            continue;
        }
      }
      *out_is_const = 0;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Mutable cursor state for `c_low_eval_const_int_expr`.
 */
struct c_low_ci_state_t {
  const struct c_lowering_ctx_t *ctx;      /**< Lowering context */
  const struct c_low_macro_tab_t *mac_tab; /**< TU `#define` table */
  const cdd_cst_scope_t *scope;            /**< Active lexical scope */
  const cdd_token_t *toks;                 /**< Token array */
  size_t pos;                              /**< Current token cursor */
  size_t end;                              /**< Exclusive end index */
  int depth;                               /**< Macro recursion depth */
  int ok;                                  /**< 1 while constant-valid */
};

static NO_DISCARD cdd_c_error_t c_low_eval_ci_prec(struct c_low_ci_state_t *st,
                                                   int min_prec, long *out_val);

/**
 * @brief Classifies a binary or ternary operator at `st->pos` in a constant
 * integer expression, returning its precedence (`2..12`, or `0` if none) and
 * token width (`1` or `2`).
 *
 * @param[in] st Constant-expression parser state.
 * @param[out] out_prec Operator precedence (`0` if not a binary/ternary op).
 * @param[out] out_op Operator code character (`?`, `O`, `A`, `|`, `^`, `&`,
 * `E`, `N`, `l`, `g`, `<`, `>`, `L`, `R`, `+`, `-`, `*`, `/`, `%`).
 * @param[out] out_width Number of tokens consumed by the operator (`1` or `2`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_ci_peek_binop(const struct c_low_ci_state_t *st, int *out_prec,
                    char *out_op, size_t *out_width) {
  const cdd_token_t *t = &st->toks[st->pos];
  int adj = (st->pos + 1 < st->end &&
             t->offset + t->length == st->toks[st->pos + 1].offset)
                ? 1
                : 0;
  enum cdd_token_kind_t k = t->kind;
  char c = (char)t->start[0];
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_prec = 0;
  *out_op = '\0';
  *out_width = 1;
  if (k == CDD_TOKEN_STAR) {
    *out_prec = 12;
    *out_op = '*';
  } else if (k == CDD_TOKEN_SLASH) {
    *out_prec = 12;
    *out_op = '/';
  } else if (k == CDD_TOKEN_OTHER && c == '%') {
    *out_prec = 12;
    *out_op = '%';
  } else if (k == CDD_TOKEN_PLUS) {
    *out_prec = 11;
    *out_op = '+';
  } else if (k == CDD_TOKEN_MINUS) {
    *out_prec = 11;
    *out_op = '-';
  } else if (k == CDD_TOKEN_LT) {
    *out_prec = 9;
    *out_op = '<';
    if (adj) {
      if (st->toks[st->pos + 1].kind == CDD_TOKEN_LT) {
        *out_prec = 10;
        *out_op = 'L';
        *out_width = 2;
      } else if (st->toks[st->pos + 1].kind == CDD_TOKEN_ASSIGN) {
        *out_op = 'l';
        *out_width = 2;
      }
    }
  } else if (k == CDD_TOKEN_GT) {
    *out_prec = 9;
    *out_op = '>';
    if (adj) {
      if (st->toks[st->pos + 1].kind == CDD_TOKEN_GT) {
        *out_prec = 10;
        *out_op = 'R';
        *out_width = 2;
      } else if (st->toks[st->pos + 1].kind == CDD_TOKEN_ASSIGN) {
        *out_op = 'g';
        *out_width = 2;
      }
    }
  } else if (k == CDD_TOKEN_EQ) {
    *out_prec = 8;
    *out_op = 'E';
  } else if (k == CDD_TOKEN_NEQ) {
    *out_prec = 8;
    *out_op = 'N';
  } else if (c == '&') {
    if (adj && st->toks[st->pos + 1].start[0] == '&') {
      *out_prec = 4;
      *out_op = 'A';
      *out_width = 2;
    } else {
      *out_prec = 7;
      *out_op = '&';
    }
  } else if (c == '^') {
    *out_prec = 6;
    *out_op = '^';
  } else if (c == '|') {
    if (adj && st->toks[st->pos + 1].start[0] == '|') {
      *out_prec = 3;
      *out_op = 'O';
      *out_width = 2;
    } else {
      *out_prec = 5;
      *out_op = '|';
    }
  } else if (c == '?') {
    *out_prec = 2;
    *out_op = '?';
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_ci_peek_binop`. */
#define c_low_ci_peek_binop(st, out_prec, out_op, out_width)                   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_ci_peek_binop((st), (out_prec), (out_op), (out_width)))
#endif

/**
 * @brief Advances `st->pos` past an unevaluated short-circuited subexpression
 * (`1 || rhs`, `0 && rhs`, or ternary dead arm).
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[in] min_prec Minimum binary operator precedence consumed by the arm.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_ci_skip_dead(struct c_low_ci_state_t *st,
                                                   int min_prec) {
  int pd = 0;
  int qd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (st->pos < st->end) {
    const cdd_token_t *t;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS || st->pos >= st->end)
      return rc;
    t = &st->toks[st->pos];
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      st->pos++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd == 0)
        break;
      pd--;
      st->pos++;
      continue;
    }
    if (pd == 0) {
      if (t->start[0] == '?') {
        if (min_prec > 2)
          break;
        qd++;
        st->pos++;
        continue;
      }
      if (t->kind == CDD_TOKEN_COLON) {
        if (qd > 0) {
          qd--;
          st->pos++;
          continue;
        }
        break;
      }
      if (qd == 0) {
        int prec = 0;
        char op = '\0';
        size_t w = 1;
        rc = c_low_ci_peek_binop(st, &prec, &op, &w);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (prec > 0) {
          if (prec < min_prec)
            break;
          st->pos += w;
          continue;
        }
      }
    }
    st->pos++;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_ci_skip_dead`. */
#define c_low_ci_skip_dead(st, min_prec)                                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_ci_skip_dead((st), (min_prec)))
#endif

/**
 * @brief Precedence-climbing evaluator for constant integer expressions.
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[in] min_prec Minimum binary operator precedence (`1..13`).
 * @param[out] out_val Evaluated expression value.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_eval_ci_prec(struct c_low_ci_state_t *st,
                                                   int min_prec, long *out_val);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_eval_ci_prec`. */
#define c_low_eval_ci_prec(st, min_prec, out_val)                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_eval_ci_prec((st), (min_prec), (out_val)))
#endif

/**
 * @brief Evaluates a unary or primary integer constant operand at `st->pos`.
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[out] out_val Evaluated operand value.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_eval_ci_primary(struct c_low_ci_state_t *st, long *out_val) {
  const cdd_token_t *t;
  cdd_c_error_t rc;
  *out_val = 0;
  rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st->pos >= st->end) {
    st->ok = 0;
    return CDD_C_SUCCESS;
  }
  t = &st->toks[st->pos];
  if (t->kind == CDD_TOKEN_PLUS || t->kind == CDD_TOKEN_MINUS ||
      t->kind == CDD_TOKEN_TILDE || t->start[0] == '!') {
    enum cdd_token_kind_t uk = t->kind;
    char uc = (char)t->start[0];
    long sub = 0;
    st->pos++;
    rc = c_low_eval_ci_prec(st, 13, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (uk == CDD_TOKEN_MINUS)
      *out_val = -sub;
    else if (uk == CDD_TOKEN_TILDE)
      *out_val = ~sub;
    else if (uc == '!')
      *out_val = !sub;
    else
      *out_val = sub;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_LPAREN) {
    long sub = 0;
    st->pos++;
    rc = c_low_eval_ci_prec(st, 1, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_RPAREN) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    st->pos++;
    *out_val = sub;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_NUMBER) {
    char nbuf[64];
    char *endp = NULL;
    size_t k = 0;
    size_t tlen = t->length;
    size_t tmax = sizeof(nbuf) - 1u;
    size_t cp_l = (size_t)(tlen < tmax) * tlen + (size_t)(tlen >= tmax) * tmax;
    unsigned long uv = 0;
    if (memchr(t->start, '.', t->length) != NULL) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    memcpy(nbuf, t->start, cp_l);
    nbuf[cp_l] = '\0';
    if (cp_l > 2 && nbuf[0] == '0' && (nbuf[1] == 'b' || nbuf[1] == 'B')) {
      for (k = 2; k < cp_l && (nbuf[k] == '0' || nbuf[k] == '1'); k++) {
        uv = (uv << 1) | (unsigned long)(nbuf[k] - '0');
      }
    } else {
      uv = strtoul(nbuf, &endp, 0);
    }
    st->pos++;
    *out_val = (long)uv;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_CHAR) {
    const unsigned char *cs = t->start;
    size_t p = 1u;
    long cv = 0;
    if (cs[p] != '\\') {
      cv = (long)cs[p];
    } else {
      p++;
      if (cs[p] == 'n')
        cv = 10;
      else if (cs[p] == 'r')
        cv = 13;
      else if (cs[p] == 't')
        cv = 9;
      else if (cs[p] == 'x') {
        p++;
        while (isxdigit((int)cs[p])) {
          int d = isdigit((int)cs[p]) ? (int)(cs[p] - '0')
                                      : (int)(tolower((int)cs[p]) - 'a' + 10);
          cv = (cv << 4) | (long)d;
          p++;
        }
      } else if (cs[p] >= '0' && cs[p] <= '7') {
        int oc = 0;
        while (oc < 3 && cs[p] >= '0' && cs[p] <= '7') {
          cv = (cv << 3) | (long)(cs[p] - '0');
          p++;
          oc++;
        }
      } else {
        cv = (long)cs[p];
      }
    }
    st->pos++;
    *out_val = cv;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_IDENTIFIER) {
    char nm[128];
    size_t tlen = t->length;
    size_t tmax = sizeof(nm) - 1u;
    size_t nl = (size_t)(tlen < tmax) * tlen + (size_t)(tlen >= tmax) * tmax;
    cdd_cst_symbol_t *es = NULL;
    const struct c_low_tu_macro_t *mac = NULL;
    const cdd_cst_scope_t *lsc =
        st->scope ? st->scope : st->ctx->sem_env->global_scope;
    size_t nx_p = 0;
    memcpy(nm, t->start, nl);
    nm[nl] = '\0';
    st->pos++;
    if (strcmp(nm, "true") == 0) {
      *out_val = 1;
      return CDD_C_SUCCESS;
    }
    if (strcmp(nm, "false") == 0) {
      *out_val = 0;
      return CDD_C_SUCCESS;
    }
    rc = c_low_next_nz(st->toks, st->pos, st->end, &nx_p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx_p < st->end && st->toks[nx_p].kind == CDD_TOKEN_LPAREN) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    rc = c_low_opt_scope_lookup(lsc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &es);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (es != NULL) {
      *out_val = es->enum_value;
      return CDD_C_SUCCESS;
    }
    if (st->mac_tab) {
      rc = c_low_find_macro(st->mac_tab, nm, nl, &mac);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (mac && !mac->is_func && mac->body[0] != '\0' && st->depth < 6) {
      cdd_token_list_t *mlist = NULL;
      long mv = 0;
      int mok = 0;
      rc = cdd_lexer_tokenize(az_span_create_from_str(mac->body), &mlist);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_eval_const_int_expr(st->ctx, st->mac_tab, st->scope,
                                     mlist->tokens, 0, mlist->size,
                                     st->depth + 1, &mv, &mok);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_lexer_free_token_list(mlist));
      }
      if (mok) {
        *out_val = mv;
        return cdd_lexer_free_token_list(mlist);
      }
      st->ok = 0;
      return cdd_lexer_free_token_list(mlist);
    }
  }
  st->ok = 0;
  return CDD_C_SUCCESS;
}

/* Precedence-climbing evaluator for constant integer expressions. */
static NO_DISCARD cdd_c_error_t(c_low_eval_ci_prec)(struct c_low_ci_state_t *st,
                                                    int min_prec,
                                                    long *out_val) {
  long lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_eval_ci_primary(st, &lhs);
  if (rc != CDD_C_SUCCESS || !st->ok) {
    *out_val = 0;
    return rc;
  }
  while (st->ok) {
    int prec = 0;
    char op = '\0';
    size_t w = 1;
    long rhs = 0;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos >= st->end)
      break;
    rc = c_low_ci_peek_binop(st, &prec, &op, &w);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prec == 0 || prec < min_prec)
      break;
    st->pos += w;
    if (op == '?') {
      if (lhs != 0) {
        rc = c_low_eval_ci_prec(st, 1, &lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!st->ok)
          break;
        rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_COLON) {
          st->ok = 0;
          break;
        }
        st->pos++;
        rc = c_low_ci_skip_dead(st, 2);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = c_low_ci_skip_dead(st, 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_COLON) {
          st->ok = 0;
          break;
        }
        st->pos++;
        rc = c_low_eval_ci_prec(st, 2, &lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }
    if (op == 'O' && lhs != 0) {
      lhs = 1;
      rc = c_low_ci_skip_dead(st, prec + 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (op == 'A' && lhs == 0) {
      lhs = 0;
      rc = c_low_ci_skip_dead(st, prec + 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    rc = c_low_eval_ci_prec(st, prec + 1, &rhs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!st->ok)
      break;
    switch (op) {
    case '*':
      lhs = lhs * rhs;
      break;
    case '/':
      if (rhs == 0)
        st->ok = 0;
      else
        lhs = lhs / rhs;
      break;
    case '%':
      if (rhs == 0)
        st->ok = 0;
      else
        lhs = lhs % rhs;
      break;
    case '+':
      lhs = lhs + rhs;
      break;
    case '-':
      lhs = lhs - rhs;
      break;
    case 'L':
      lhs = (rhs >= 0 && rhs < 63) ? (long)((unsigned long)lhs << rhs) : 0;
      break;
    case 'R':
      lhs = (rhs >= 0 && rhs < 63) ? (lhs >> rhs) : 0;
      break;
    case '<':
      lhs = (lhs < rhs) ? 1 : 0;
      break;
    case 'l':
      lhs = (lhs <= rhs) ? 1 : 0;
      break;
    case '>':
      lhs = (lhs > rhs) ? 1 : 0;
      break;
    case 'g':
      lhs = (lhs >= rhs) ? 1 : 0;
      break;
    case 'E':
      lhs = (lhs == rhs) ? 1 : 0;
      break;
    case 'N':
      lhs = (lhs != rhs) ? 1 : 0;
      break;
    case '&':
      lhs = lhs & rhs;
      break;
    case '^':
      lhs = lhs ^ rhs;
      break;
    case '|':
      lhs = lhs | rhs;
      break;
    case 'A':
      lhs = (rhs != 0) ? 1 : 0;
      break;
    default:
      lhs = (rhs != 0) ? 1 : 0;
      break;
    }
  }
  *out_val = lhs;
  return CDD_C_SUCCESS;
}

/*
 * @brief Evaluates an integer constant expression slice `toks[s..e_excl)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] scope Optional lexical scope.
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] depth Macro recursion depth.
 * @param[out] out_val Evaluated signed integer value.
 * @param[out] out_ok Set to 1 if evaluated to a constant integer.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t(c_low_eval_const_int_expr)(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_scope_t *scope, const cdd_token_t *toks, size_t s,
    size_t e_excl, int depth, long *out_val, int *out_ok) {
  struct c_low_ci_state_t st;
  long val = 0;
  size_t rem = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = 0;
  *out_ok = 0;
  st.ctx = ctx;
  st.mac_tab = mac_tab;
  st.scope = scope;
  st.toks = toks;
  st.pos = s;
  st.end = e_excl;
  st.depth = depth;
  st.ok = 1;
  rc = c_low_eval_ci_prec(&st, 1, &val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, st.pos, e_excl, &rem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st.ok && rem == e_excl) {
    *out_val = val;
    *out_ok = 1;
  }
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_find_range_ellipsis`
 * documentation. */
NO_DISCARD cdd_c_error_t(c_low_find_range_ellipsis)(const cdd_token_t *toks,
                                                    size_t lo, size_t hi,
                                                    size_t *out_dot3,
                                                    int *out_is_rng) {
  size_t d = lo;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_rng = 0;
  while (d + 2 < hi) {
    int nd = (toks[d].kind == CDD_TOKEN_DOT) +
             (toks[d + 1].kind == CDD_TOKEN_DOT) +
             (toks[d + 2].kind == CDD_TOKEN_DOT);
    if (nd == 3) {
      *out_dot3 = d;
      *out_is_rng = 1;
      return CDD_C_SUCCESS;
    }
    d++;
  }
  *out_dot3 = hi;
  return CDD_C_SUCCESS;
}
