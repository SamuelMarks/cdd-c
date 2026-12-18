/**
 * @file cdd_cst_semantic.c
 * @brief Concrete Syntax Tree (CST) semantic implementation and utilities.
 */
/* clang-format off */
#include "cdd_cst_semantic_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
/* Deterministic fault-injection counter for CST semantic helpers. */
C_CDD_EXPORT int g_cdd_sem_fail_step = 0;
#endif

/**
 * @brief Frees the visited canonical-path hash set inside `ctx`.
 *
 * @param[in,out] ctx Semantic scan state to clean up.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
sem_visited_free(struct cdd_semantic_scan_ctx_t *ctx) {
  size_t i;
  for (i = 0; i < ctx->visited_cap; i++) {
    C_CDD_FREE(ctx->visited_slots[i]);
  }
  C_CDD_FREE(ctx->visited_slots);
  ctx->visited_slots = NULL;
  ctx->visited_cap = 0;
  ctx->num_visited = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Queries or inserts `canon_path` in `ctx`'s open-addressed FNV-1a
 * canonical-path hash set.
 *
 * @param[in,out] ctx Semantic scan context owning `visited_slots`.
 * @param[in] canon_path Normalized filesystem path.
 * @param[in] do_insert Non-zero to insert `canon_path` when absent.
 * @param[out] out_present Receives 1 if `canon_path` was already visited.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t sem_visited_lookup_or_add(
    struct cdd_semantic_scan_ctx_t *ctx, const char *canon_path, int do_insert,
    int *out_present) {
  unsigned long h = 2166136261UL;
  const unsigned char *p = (const unsigned char *)canon_path;
  size_t mask;
  size_t idx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_present = 0;
  while (*p != '\0') {
    h ^= (unsigned long)(*p++);
    h *= 16777619UL;
  }

  if (ctx->visited_cap > 0) {
    mask = ctx->visited_cap - 1;
    idx = (size_t)h & mask;
    while (ctx->visited_slots[idx] != NULL) {
      if (strcmp(ctx->visited_slots[idx], canon_path) == 0) {
        *out_present = 1;
        return CDD_C_SUCCESS;
      }
      idx = (idx + 1) & mask;
    }
  }

  if (!do_insert)
    return CDD_C_SUCCESS;

  if ((ctx->num_visited + 1) * 2 > ctx->visited_cap) {
    size_t ncap = (ctx->visited_cap == 0) ? 32u : (ctx->visited_cap * 2u);
    char **nslots = (char **)C_CDD_CALLOC(ncap, sizeof(char *));
    size_t oi;
    if (!nslots)
      return CDD_C_ERROR_MEMORY;
    for (oi = 0; oi < ctx->visited_cap; oi++) {
      if (ctx->visited_slots[oi] != NULL) {
        unsigned long oh = 2166136261UL;
        const unsigned char *op = (const unsigned char *)ctx->visited_slots[oi];
        size_t nidx;
        while (*op != '\0') {
          oh ^= (unsigned long)(*op++);
          oh *= 16777619UL;
        }
        nidx = (size_t)oh & (ncap - 1);
        while (nslots[nidx] != NULL)
          nidx = (nidx + 1) & (ncap - 1);
        nslots[nidx] = ctx->visited_slots[oi];
      }
    }
    C_CDD_FREE(ctx->visited_slots);
    ctx->visited_slots = nslots;
    ctx->visited_cap = ncap;
  }

  {
    size_t slen = strlen(canon_path);
    char *copy_s = (char *)C_CDD_MALLOC(slen + 1);
    if (!copy_s)
      return CDD_C_ERROR_MEMORY;
    memcpy(copy_s, canon_path, slen + 1);
    mask = ctx->visited_cap - 1;
    idx = (size_t)h & mask;
    while (ctx->visited_slots[idx] != NULL)
      idx = (idx + 1) & mask;
    ctx->visited_slots[idx] = copy_s;
    ctx->num_visited++;
  }
  return CDD_C_SUCCESS;
}

/* Checks whether `tok` matches an indexed object-like qualifier macro. */
cdd_c_error_t cdd_sem_check_qual_macro(const cdd_cst_scope_env_t *env,
                                       const cdd_token_t *tok, int allow_empty,
                                       int *out_is_qm) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_qm = 0;
  for (i = 0; i < env->num_qual_macros; i++) {
    size_t mlen = strlen(env->qual_macros[i]);
    if (tok->length == mlen &&
        memcmp(tok->start, env->qual_macros[i], mlen) == 0 &&
        (env->qual_macro_empty[i] == 0 ||
         (allow_empty && env->qual_macro_empty[i] == 1))) {
      *out_is_qm = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Indexes an object-like `#define` directive into `env->qual_macros`
 * when its replacement body is empty (excluding `_H` header guards) or consists
 * solely of C/GNU/MSVC storage, qualifier, calling-convention, or attribute
 * tokens.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] def_tok Preprocessor `#define` token.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t
sem_index_define_token(cdd_cst_scope_env_t *env, const cdd_token_t *def_tok) {
  static const char *const k_qbody_words[] = {
      "static",        "extern",        "inline",        "__inline",
      "__inline__",    "__forceinline", "_Noreturn",     "__extension__",
      "_Thread_local", "thread_local",  "__thread",      "const",
      "__const",       "__const__",     "volatile",      "__volatile",
      "__volatile__",  "restrict",      "__restrict",    "__restrict__",
      "__stdcall",     "__cdecl",       "__fastcall",    "__thiscall",
      "__vectorcall",  "WINAPI",        "WSAAPI",        "STDCALL",
      "CDECL",         "FAST_FUNC",     "ALWAYS_INLINE", "NOINLINE",
      "INLINE",        "__pure",        "__pure2",       "__unused",
      "__dead2",       "STATIC",        "EXTERN"};
  static const char *const k_qbody_paren[] = {
      "__attribute__", "__attribute", "__declspec", "_Pragma",
      "_Alignas",      "__aligned",   "ALIGNED"};
  const char *raw = (const char *)def_tok->start;
  size_t len = def_tok->length;
  size_t p = 0;
  size_t ns;
  size_t ne;
  char mname[96];
  size_t nlen;
  int saw_tok = 0;
  int valid_qual = 1;
  int is_empty = 0;
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len < 8)
    return CDD_C_SUCCESS;
  p = 1;
  while (raw[p] == ' ' || raw[p] == '\t')
    p++;
  p += 6;
  while (p < len && (raw[p] == ' ' || raw[p] == '\t'))
    p++;
  ns = p;
  while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
    p++;
  ne = p;
  nlen = ne - ns;
  if (nlen == 0 || nlen >= sizeof(mname) || (p < len && raw[p] == '('))
    return CDD_C_SUCCESS;
  memcpy(mname, raw + ns, nlen);
  mname[nlen] = '\0';

  while (p < len && valid_qual) {
    if (raw[p] == ' ' || raw[p] == '\t' || raw[p] == '\r' || raw[p] == '\n') {
      p++;
      continue;
    }
    if (raw[p] == '\\' && p + 1 < len &&
        (raw[p + 1] == '\n' || raw[p + 1] == '\r')) {
      p += 2;
      continue;
    }
    if (p + 1 < len && raw[p] == '/' && raw[p + 1] == '*') {
      p += 2;
      while (p + 1 < len && !(raw[p] == '*' && raw[p + 1] == '/'))
        p++;
      p = (p + 1 < len) ? (p + 2) : len;
      continue;
    }
    if (p + 1 < len && raw[p] == '/' && raw[p + 1] == '/')
      break;
    if (!saw_tok && (raw[p] == '{' || raw[p] == ';')) {
      is_empty = 2;
      saw_tok = 1;
      break;
    }
    if (isalpha((unsigned char)raw[p]) || raw[p] == '_') {
      size_t ws = p;
      size_t wl;
      int matched = 0;
      while (p < len && (isalnum((unsigned char)raw[p]) || raw[p] == '_'))
        p++;
      wl = p - ws;
      for (k = 0; k < sizeof(k_qbody_paren) / sizeof(k_qbody_paren[0]); k++) {
        if (strlen(k_qbody_paren[k]) == wl &&
            memcmp(raw + ws, k_qbody_paren[k], wl) == 0) {
          while (p < len && (raw[p] == ' ' || raw[p] == '\t'))
            p++;
          if (p < len && raw[p] == '(') {
            int pd = 0;
            while (p < len) {
              if (raw[p] == '(')
                pd++;
              else if (raw[p] == ')' && --pd == 0) {
                p++;
                break;
              }
              p++;
            }
          }
          matched = 1;
          break;
        }
      }
      if (!matched) {
        for (k = 0; k < sizeof(k_qbody_words) / sizeof(k_qbody_words[0]); k++) {
          if (strlen(k_qbody_words[k]) == wl &&
              memcmp(raw + ws, k_qbody_words[k], wl) == 0) {
            matched = 1;
            break;
          }
        }
      }
      if (!matched) {
        cdd_token_t synth_t;
        int sub_qm = 0;
        cdd_c_error_t qrc;
        memset(&synth_t, 0, sizeof(synth_t));
        synth_t.kind = CDD_TOKEN_IDENTIFIER;
        synth_t.start = (const uint8_t *)(raw + ws);
        synth_t.length = wl;
        qrc = cdd_sem_check_qual_macro(env, &synth_t, 0, &sub_qm);
        if (qrc != CDD_C_SUCCESS)
          return qrc;
        matched = sub_qm;
      }
      if (!matched) {
        valid_qual = 0;
        break;
      }
      saw_tok = 1;
    } else {
      valid_qual = 0;
    }
  }

  if (!valid_qual)
    return CDD_C_SUCCESS;
  if (!saw_tok) {
    if ((nlen >= 2 && strcmp(mname + nlen - 2, "_H") == 0) ||
        (nlen >= 3 && strcmp(mname + nlen - 3, "_H_") == 0) ||
        (nlen >= 9 && strcmp(mname + nlen - 9, "_INCLUDED") == 0)) {
      return CDD_C_SUCCESS;
    }
    is_empty = 1;
  }

  for (k = 0; k < env->num_qual_macros; k++) {
    if (strcmp(env->qual_macros[k], mname) == 0) {
      if (env->qual_macro_empty[k] != is_empty)
        env->qual_macro_empty[k] = 0;
      return CDD_C_SUCCESS;
    }
  }

  if (env->num_qual_macros == env->cap_qual_macros) {
    size_t ncap =
        (env->cap_qual_macros == 0) ? 16u : (env->cap_qual_macros * 2u);
    char **narr =
        (char **)C_CDD_REALLOC(env->qual_macros, ncap * sizeof(char *));
    int *nemp;
    if (!narr)
      return CDD_C_ERROR_MEMORY;
    env->qual_macros = narr;
    nemp = (int *)C_CDD_REALLOC(env->qual_macro_empty, ncap * sizeof(int));
    if (!nemp)
      return CDD_C_ERROR_MEMORY;
    env->qual_macro_empty = nemp;
    env->cap_qual_macros = ncap;
  }

  {
    char *dup_m = (char *)C_CDD_MALLOC(nlen + 1);
    if (!dup_m)
      return CDD_C_ERROR_MEMORY;
    memcpy(dup_m, mname, nlen + 1);
    env->qual_macros[env->num_qual_macros] = dup_m;
    env->qual_macro_empty[env->num_qual_macros] = is_empty;
    env->num_qual_macros++;
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t analyze_node_ctx(cdd_cst_scope_env_t *env,
                                      cdd_cst_node_t *node,
                                      struct cdd_semantic_scan_ctx_t *ctx,
                                      int bind_ast);

/* Non-fatal scope symbol lookup helper that sets `*out_sym = NULL` if absent.
 */
cdd_c_error_t cdd_sem_try_lookup_symbol(cdd_cst_scope_env_t *env,
                                        const char *name,
                                        enum cdd_cst_symbol_kind_t kind,
                                        cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  rc = cdd_cst_scope_lookup_symbol(env, name, kind, out_sym);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_sym = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Non-fatal header file reader that leaves `*out_src = NULL` when a
 * candidate include path does not exist.
 *
 * @param[in] path Candidate filesystem path.
 * @param[out] out_src Receives heap buffer if file exists, or NULL if absent.
 * @param[out] out_sz Receives file byte length.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t sem_try_read_header(const char *path, char **out_src,
                                         size_t *out_sz) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_src = NULL;
  *out_sz = 0;
  rc = read_to_file(path, "rb", out_src, out_sz);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_src = NULL;
  return CDD_C_SUCCESS;
}

/* Adds a symbol with an associated canonical C type string. */
cdd_c_error_t cdd_sem_register_typed_symbol(cdd_cst_scope_env_t *env,
                                            const char *name,
                                            enum cdd_cst_symbol_kind_t kind,
                                            const char *type_str,
                                            cdd_cst_node_t *decl_node,
                                            cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
  cdd_cst_symbol_t *sym;
  rc = cdd_cst_scope_add_symbol(env, name, kind, decl_node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  sym = env->current_scope->symbols;
  rc = cdd_cst_symbol_set_type(sym, type_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (out_sym)
    *out_sym = sym;
  return CDD_C_SUCCESS;
}

/* Parses declarators following a base type string and registers symbols. */
cdd_c_error_t
cdd_sem_parse_declarator_list(cdd_cst_scope_env_t *env, const char *base_type,
                              int is_typedef, cdd_cst_symbol_t *tag_owner,
                              const cdd_token_t *const *toks, size_t n,
                              cdd_cst_node_t *decl_node) {
  static const char *const k_quals[] = {"const", "volatile", "restrict",
                                        "__restrict"};
  size_t pos = 0;
  cdd_c_error_t rc;

  while (pos < n) {
    size_t seg_start = pos;
    size_t seg_end = n;
    size_t eq_pos = n;
    size_t colon_pos = n;
    int depth = 0;
    size_t i;

    if (toks[pos]->kind == CDD_TOKEN_SEMICOLON)
      break;

    for (i = pos; i < n; i++) {
      enum cdd_token_kind_t k = toks[i]->kind;
      if ((k == CDD_TOKEN_LPAREN) | (k == CDD_TOKEN_LBRACKET) |
          (k == CDD_TOKEN_LBRACE))
        depth++;
      else if (((k == CDD_TOKEN_RPAREN) | (k == CDD_TOKEN_RBRACKET) |
                (k == CDD_TOKEN_RBRACE)) &&
               depth > 0)
        depth--;
      else if (depth == 0) {
        if (k == CDD_TOKEN_COMMA || k == CDD_TOKEN_SEMICOLON) {
          seg_end = i;
          break;
        }
        if (k == CDD_TOKEN_ASSIGN && eq_pos == n) {
          eq_pos = i;
        } else if (k == CDD_TOKEN_COLON && colon_pos == n && tag_owner) {
          colon_pos = i;
        }
      }
    }

    {
      size_t decl_end = seg_end;
      int ptr_count = 0;
      int last_ptr_const = 0;
      int is_func_decl = 0;
      size_t fn_lp = 0;
      int is_fn_ptr = 0;
      size_t arr_len = 0;
      int has_arr = 0;
      int is_fam_arr = 0;
      char arr_suffix[64];
      char id_name[128];
      char full_type[256];
      size_t k;

      if (eq_pos < decl_end)
        decl_end = eq_pos;
      if (colon_pos < decl_end)
        decl_end = colon_pos;

      arr_suffix[0] = '\0';
      id_name[0] = '\0';

      for (k = seg_start; k < decl_end; k++) {
        int skipped = 0;
        rc = cdd_sem_skip_attr(toks, decl_end, &k, &skipped);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (skipped) {
          k--;
          continue;
        }
        if (toks[k]->kind == CDD_TOKEN_STAR) {
          ptr_count++;
          last_ptr_const = 0;
        } else if (toks[k]->kind == CDD_TOKEN_LPAREN) {
          if (k + 2 < decl_end && toks[k + 1]->kind == CDD_TOKEN_STAR) {
            size_t fk = k + 2;
            while (fk < decl_end && toks[fk]->kind == CDD_TOKEN_STAR)
              fk++;
            while (fk + 1 < decl_end &&
                   toks[fk]->kind == CDD_TOKEN_IDENTIFIER &&
                   toks[fk + 1]->kind == CDD_TOKEN_IDENTIFIER) {
              fk++;
            }
            if (fk < decl_end && toks[fk]->kind == CDD_TOKEN_IDENTIFIER) {
              size_t nl = toks[fk]->length < 127 ? toks[fk]->length : 127;
              memcpy(id_name, toks[fk]->start, nl);
              id_name[nl] = '\0';
              is_fn_ptr = 1;
              break;
            }
          } else if (id_name[0] != '\0') {
            is_func_decl = 1;
            fn_lp = k;
            break;
          }
        } else if (toks[k]->kind == CDD_TOKEN_LBRACKET) {
          has_arr = 1;
          if (k + 2 < decl_end && toks[k + 1]->kind == CDD_TOKEN_NUMBER &&
              toks[k + 2]->kind == CDD_TOKEN_RBRACKET &&
              toks[k + 1]->length < 24) {
            char nbuf[32];
            memcpy(nbuf, toks[k + 1]->start, toks[k + 1]->length);
            nbuf[toks[k + 1]->length] = '\0';
            arr_len = (size_t)strtoul(nbuf, NULL, 0);
            if (arr_suffix[0] == '\0') {
              CDD_SNPRINTF(arr_suffix, sizeof(arr_suffix), "[%lu]",
                           (unsigned long)arr_len);
              is_fam_arr = (arr_len == 0) ? 1 : 0;
            }
          } else if (arr_suffix[0] == '\0') {
            CDD_SNPRINTF(arr_suffix, sizeof(arr_suffix), "*");
            is_fam_arr =
                (k + 1 < decl_end && toks[k + 1]->kind == CDD_TOKEN_RBRACKET)
                    ? 1
                    : 0;
          }
          while (k < decl_end && toks[k]->kind != CDD_TOKEN_RBRACKET)
            k++;
        } else if (toks[k]->kind == CDD_TOKEN_IDENTIFIER) {
          int is_qual = 0;
          int is_qm = 0;
          rc = cdd_sem_tok_in_table(
              toks[k], k_quals, sizeof(k_quals) / sizeof(k_quals[0]), &is_qual);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_qual) {
            int allow_emp = (k + 1 < decl_end &&
                             (toks[k + 1]->kind == CDD_TOKEN_IDENTIFIER ||
                              toks[k + 1]->kind == CDD_TOKEN_STAR));
            rc = cdd_sem_check_qual_macro(env, toks[k], allow_emp, &is_qm);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!is_qual && !is_qm) {
            size_t nl = toks[k]->length < 127 ? toks[k]->length : 127;
            memcpy(id_name, toks[k]->start, nl);
            id_name[nl] = '\0';
          } else if (is_qual && ptr_count > 0 && id_name[0] == '\0' &&
                     toks[k]->length == 5) {
            last_ptr_const = 1;
          }
        }
      }

      if (id_name[0] != '\0') {
        size_t fl = 0;
        int p;
        full_type[0] = '\0';
        rc = cdd_sem_buf_append_tok(full_type, sizeof(full_type), &fl,
                                    base_type, strlen(base_type));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_fn_ptr) {
          rc = cdd_sem_buf_append_tok(full_type, sizeof(full_type), &fl,
                                      "(*)()", 5);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          for (p = 0; p < ptr_count; p++) {
            rc = cdd_sem_buf_append_tok(full_type, sizeof(full_type), &fl, "*",
                                        1);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (has_arr) {
            rc = cdd_sem_buf_append_tok(full_type, sizeof(full_type), &fl,
                                        arr_suffix, strlen(arr_suffix));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }

        if (tag_owner) {
          cdd_cst_field_info_t *tfi;
          rc = cdd_cst_symbol_add_field(tag_owner, id_name, full_type, arr_len,
                                        colon_pos < seg_end ? 1 : 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tfi = tag_owner->fields;
          while (tfi->next)
            tfi = tfi->next;
          tfi->is_fam = is_fam_arr;
          if (!has_arr && !is_fn_ptr) {
            if (ptr_count > 0) {
              tfi->is_ptr_const = last_ptr_const;
            } else if (!tfi->is_bitfield &&
                       strncmp(base_type, "const ", 6) == 0) {
              tfi->is_val_const = 1;
            }
          }
        } else {
          cdd_cst_symbol_t *nsym = NULL;
          int rec_params = (is_func_decl && !is_typedef);
          enum cdd_cst_symbol_kind_t sk =
              is_typedef ? CDD_CST_SYMBOL_TYPEDEF
                         : (is_func_decl ? CDD_CST_SYMBOL_FUNCTION
                                         : CDD_CST_SYMBOL_VARIABLE);
          rc = cdd_sem_register_typed_symbol(env, id_name, sk, full_type,
                                             decl_node,
                                             rec_params ? &nsym : NULL);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rec_params) {
            size_t fn_rp = fn_lp + 1;
            int pd_f = 1;
            while (fn_rp < decl_end) {
              if (toks[fn_rp]->kind == CDD_TOKEN_LPAREN)
                pd_f++;
              else if (toks[fn_rp]->kind == CDD_TOKEN_RPAREN) {
                pd_f--;
                if (pd_f == 0)
                  break;
              }
              fn_rp++;
            }
            if (pd_f == 0 && fn_rp > fn_lp + 1) {
              rc = cdd_sem_record_fn_param_types(env, nsym, &toks[fn_lp + 1],
                                                 fn_rp - fn_lp - 1);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }

    if (seg_end >= n || toks[seg_end]->kind == CDD_TOKEN_SEMICOLON)
      break;
    pos = seg_end + 1;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Parses parameter declarations inside `( ... )` of a function
 * definition into the active function scope.
 *
 * @param[in,out] env Active scope environment (inside function scope).
 * @param[in] param_toks Tokens inside outer parentheses of function signature.
 * @param[in] n Number of parameter tokens.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t sem_parse_fn_params(cdd_cst_scope_env_t *env,
                                         const cdd_token_t *const *param_toks,
                                         size_t n) {
  size_t pos = 0;
  size_t comma = 0;
  cdd_c_error_t rc;

  if (n == 1 && param_toks[0]->length == 4 &&
      memcmp(param_toks[0]->start, "void", 4) == 0) {
    return CDD_C_SUCCESS;
  }

  for (pos = 0; pos < n; pos = comma + 1) {
    size_t comma_pos = n;
    int depth = 0;
    size_t k;
    int is_td = 0;
    char btype[128];
    size_t dstart = 0;

    for (k = pos; k < n; k++) {
      if (param_toks[k]->kind == CDD_TOKEN_LPAREN ||
          param_toks[k]->kind == CDD_TOKEN_LBRACKET)
        depth++;
      else if ((param_toks[k]->kind == CDD_TOKEN_RPAREN ||
                param_toks[k]->kind == CDD_TOKEN_RBRACKET) &&
               depth > 0)
        depth--;
      else if (depth == 0 && param_toks[k]->kind == CDD_TOKEN_COMMA) {
        comma_pos = k;
        break;
      }
    }
    comma = comma_pos;

    rc = cdd_sem_extract_decl_specs(env, &param_toks[pos], comma - pos, &is_td,
                                    btype, sizeof(btype), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (btype[0] != '\0' && pos + dstart < comma) {
      rc = cdd_sem_parse_declarator_list(env, btype, 0, NULL,
                                         &param_toks[pos + dstart],
                                         comma - (pos + dstart), NULL);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Pre-scans a `#include` directive against `ctx->include_dirs` if not
 * yet visited.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] inc_tok Preprocessor include token.
 * @param[in,out] ctx Semantic scan state.
 * @return CDD_C_SUCCESS on success (missing headers are ignored gracefully), or
 * error code on failure.
 */
static cdd_c_error_t
sem_scan_include_token(cdd_cst_scope_env_t *env, const cdd_token_t *inc_tok,
                       struct cdd_semantic_scan_ctx_t *ctx) {
  const char *raw;
  size_t len;
  size_t s = 0;
  size_t e = 0;
  int is_quoted = 0;
  char rel_hdr[256];
  size_t use_cur;
  size_t total_dirs;
  size_t d;
  cdd_c_error_t rc;

  if (ctx->depth >= CDD_SEMANTIC_MAX_INCLUDE_DEPTH) {
    return CDD_C_SUCCESS;
  }

  raw = (const char *)inc_tok->start;
  len = inc_tok->length;
  for (s = 0; s < len; s++) {
    if (raw[s] == '"' || raw[s] == '<') {
      char close_ch = (raw[s] == '"') ? '"' : '>';
      is_quoted = (raw[s] == '"');
      s++;
      for (e = s; e < len; e++) {
        if (raw[e] == close_ch)
          break;
      }
      break;
    }
  }
  if (e <= s || e - s >= sizeof(rel_hdr))
    return CDD_C_SUCCESS;

  use_cur = (is_quoted && ctx->cur_dir != NULL) ? 1u : 0u;
  total_dirs =
      use_cur + (ctx->include_dirs != NULL ? ctx->num_include_dirs : 0u);
  if (total_dirs == 0)
    return CDD_C_SUCCESS;

  memcpy(rel_hdr, raw + s, e - s);
  rel_hdr[e - s] = '\0';

  for (d = 0; d < total_dirs; d++) {
    const char *cand_dir =
        (use_cur && d == 0) ? ctx->cur_dir : ctx->include_dirs[d - use_cur];
    char *raw_joined = NULL;
    char *joined = NULL;
    char *hdr_src = NULL;
    size_t hdr_sz = 0;
    int already = 0;

    if (!cand_dir)
      continue;
    rc = fs_path_join(cand_dir, rel_hdr, &raw_joined);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_path_normalize(raw_joined, &joined);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(raw_joined);
      return rc;
    }
    C_CDD_FREE(raw_joined);

    rc = sem_visited_lookup_or_add(ctx, joined, 0, &already);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(joined);
      return rc;
    }
    if (already) {
      C_CDD_FREE(joined);
      return CDD_C_SUCCESS;
    }

    rc = sem_try_read_header(joined, &hdr_src, &hdr_sz);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(joined);
      return rc;
    }
    if (hdr_src) {
      cdd_cst_tree_t *hdr_tree = NULL;
      char *hdr_dir = NULL;
      const char *prev_cur_dir;
      int prev_ext;
      cdd_cst_scope_t *saved_scope;
      rc = sem_visited_lookup_or_add(ctx, joined, 1, &already);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(hdr_src);
        C_CDD_FREE(joined);
        return rc;
      }
      rc = get_dirname(joined, &hdr_dir);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(joined);
        C_CDD_FREE(hdr_src);
        return rc;
      }
      C_CDD_FREE(joined);
      rc = cdd_cst_parse(az_span_create_from_str(hdr_src), &hdr_tree);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(hdr_dir);
        C_CDD_FREE(hdr_src);
        return rc;
      }
      prev_cur_dir = ctx->cur_dir;
      prev_ext = ctx->is_external;
      saved_scope = env->current_scope;
      ctx->cur_dir = hdr_dir;
      ctx->depth++;
      ctx->is_external = 1;
      env->current_scope = env->global_scope;
      rc = analyze_node_ctx(env, hdr_tree->root, ctx, 0);
      if (rc != CDD_C_SUCCESS) {
        env->current_scope = saved_scope;
        ctx->is_external = prev_ext;
        ctx->depth--;
        ctx->cur_dir = prev_cur_dir;
        C_CDD_FREE(hdr_dir);
        C_CDD_FREE(hdr_src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(hdr_tree));
      }
      env->current_scope = saved_scope;
      ctx->is_external = prev_ext;
      ctx->depth--;
      ctx->cur_dir = prev_cur_dir;
      C_CDD_FREE(hdr_dir);
      C_CDD_FREE(hdr_src);
      return cdd_cst_tree_free(hdr_tree);
    }
    C_CDD_FREE(joined);
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively extracts the first identifier token name from a CST
 * subtree, setting `*out_name = NULL` if absent.
 *
 * @param[in] node Root CST node to search.
 * @param[out] out_name Pointer receiving newly allocated identifier string, or
 * NULL if absent.
 * @return CDD_C_SUCCESS on completion, or error code on OOM/fault injection.
 */
static cdd_c_error_t extract_identifier(cdd_cst_node_t *node, char **out_name) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_name = NULL;
  if (node->kind == CDD_CST_IDENTIFIER) {
    for (i = 0; i < node->num_children; i++) {
      if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
        cdd_token_t *tok = node->children[i].val.token;
        if (tok->kind == CDD_TOKEN_IDENTIFIER) {
          char *name = (char *)C_CDD_MALLOC(tok->length + 1);
          if (!name) {
            return CDD_C_ERROR_MEMORY;
          }
          memcpy(name, tok->start, tok->length);
          name[tok->length] = '\0';
          *out_name = name;
          return CDD_C_SUCCESS;
        }
      }
    }
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      rc = extract_identifier(node->children[i].val.node, out_name);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (*out_name)
        return CDD_C_SUCCESS;
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Analyzes child CST nodes of `node` directly within
 * `env->current_scope`.
 *
 * @param[in,out] env Scope environment to populate.
 * @param[in] node Parent CST container node.
 * @param[in,out] ctx Optional semantic scan state.
 * @param[in] bind_ast Non-zero to bind `scope->ast_node` pointers.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t
sem_analyze_children_in_scope(cdd_cst_scope_env_t *env, cdd_cst_node_t *node,
                              struct cdd_semantic_scan_ctx_t *ctx,
                              int bind_ast) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      cdd_cst_node_t *ch = node->children[i].val.node;
      if (ctx && (ch->kind == CDD_CST_CLASS_DECLARATION ||
                  ch->kind == CDD_CST_FUNCTION_DEFINITION)) {
        static const char *const k_agg_lead[] = {"typedef", "union", "enum"};
        const cdd_token_t *ctoks[16] = {0};
        size_t cn = 0;
        cdd_cst_node_t *cblk = NULL;
        int m_lead = 0;
        int has_assign = 0;
        rc = cdd_sem_collect_direct_tokens(ch, ctoks, 16, &cn, &cblk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        {
          size_t ti;
          int pdepth = 0;
          for (ti = 0; ti < cn; ti++) {
            if (ctoks[ti]->kind == CDD_TOKEN_LPAREN)
              pdepth++;
            else if (ctoks[ti]->kind == CDD_TOKEN_RPAREN && pdepth > 0)
              pdepth--;
            else if (pdepth == 0) {
              if (ctoks[ti]->kind == CDD_TOKEN_ASSIGN) {
                has_assign = 1;
              } else {
                int m_cur = 0;
                rc = cdd_sem_tok_in_table(
                    ctoks[ti], k_agg_lead,
                    sizeof(k_agg_lead) / sizeof(k_agg_lead[0]), &m_cur);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (ctoks[ti]->kind == CDD_TOKEN_KEYWORD_STRUCT || m_cur) {
                  m_lead = 1;
                }
              }
            }
          }
        }
        if (cblk && !has_assign &&
            (ch->kind == CDD_CST_CLASS_DECLARATION || m_lead)) {
          cdd_cst_node_t *next_sib = NULL;
          int consumed_next = 0;
          if (i + 1 < node->num_children &&
              node->children[i + 1].kind == CDD_CST_CHILD_NODE) {
            next_sib = node->children[i + 1].val.node;
          }
          rc = cdd_sem_analyze_aggregate_into(env, ch, next_sib, NULL, ctx,
                                              &consumed_next);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (consumed_next >= 0) {
            if (consumed_next > 0)
              i++;
            continue;
          }
        }
      }

      rc = analyze_node_ctx(env, ch, ctx, bind_ast);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Enters a function scope, registers parameters `utoks(lp_i..rp_i)`,
 * analyzes `blk_ch`, and leaves the function scope for a function definition
 * nested inside a preprocessor conditional block.
 *
 * @param[in,out] env Scope environment to populate.
 * @param[in] utoks Collected header tokens preceding `blk_ch`.
 * @param[in] lp_i Index of opening `(` of parameter list in `utoks`.
 * @param[in] rp_i Index of matching `)` of parameter list in `utoks`.
 * @param[in] blk_ch Function body CST block node.
 * @param[in,out] ctx Active semantic scan state.
 * @param[in] bind_ast Non-zero to bind `scope->ast_node` pointers.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static NO_DISCARD cdd_c_error_t sem_analyze_preproc_fn_body(
    cdd_cst_scope_env_t *env, const cdd_token_t *const *utoks, size_t lp_i,
    size_t rp_i, cdd_cst_node_t *blk_ch, struct cdd_semantic_scan_ctx_t *ctx,
    int bind_ast) {
  cdd_c_error_t rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_FUNCTION);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (bind_ast)
    env->current_scope->ast_node = blk_ch;
  if (rp_i > lp_i + 1) {
    rc = sem_parse_fn_params(env, &utoks[lp_i + 1], rp_i - lp_i - 1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_scope_leave(env));
    }
  }
  rc = analyze_node_ctx(env, blk_ch, ctx, bind_ast);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_scope_leave(env));
  }
  return cdd_cst_scope_leave(env);
}

/**
 * @brief Analyzes a CST node and its children to populate scopes, tags,
 * typedefs, functions, parameters, variables, and included headers.
 *
 * @param[in,out] env Scope environment to populate.
 * @param[in] node Current CST node being visited.
 * @param[in,out] ctx Optional semantic scan state (NULL for synthetic trees).
 * @param[in] bind_ast Non-zero to bind `scope->ast_node` pointers.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t analyze_node_ctx(cdd_cst_scope_env_t *env,
                                      cdd_cst_node_t *node,
                                      struct cdd_semantic_scan_ctx_t *ctx,
                                      int bind_ast) {
  cdd_c_error_t rc;
  int entered_scope = 0;

  if (!node)
    return CDD_C_SUCCESS;

  switch (node->kind) {
  case CDD_CST_BLOCK: {
    rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_BLOCK);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (bind_ast)
      env->current_scope->ast_node = node;
    entered_scope = 1;
    break;
  }
  case CDD_CST_FUNCTION_DEFINITION: {
    const cdd_token_t *ftoks[128] = {0};
    size_t fn = 0;
    cdd_cst_node_t *fblk = NULL;
    int is_real_fn = 0;
    size_t lparen_idx = 0;
    size_t rparen_idx = 0;

    if (ctx) {
      rc = cdd_sem_collect_direct_tokens(node, ftoks, 128, &fn, &fblk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (fn == 2 && ftoks[0]->length == 6 &&
          memcmp(ftoks[0]->start, "extern", 6) == 0 &&
          ftoks[1]->kind == CDD_TOKEN_STRING && fblk) {
        return sem_analyze_children_in_scope(env, fblk, ctx, bind_ast);
      }
      rc = cdd_sem_try_register_fn_tokens(
          env, ftoks, fn, ctx->is_external ? NULL : node, &is_real_fn,
          &lparen_idx, &rparen_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_real_fn && fn > 1 && ftoks[fn - 1]->kind == CDD_TOKEN_ASSIGN) {
        int is_td = 0;
        char btype[128];
        size_t dstart = 0;
        if (ftoks[0]->kind == CDD_TOKEN_COMMA &&
            ctx->last_brace_btype[0] != '\0') {
          return cdd_sem_parse_declarator_list(env, ctx->last_brace_btype, 0,
                                               NULL, &ftoks[1], fn - 1,
                                               ctx->is_external ? NULL : node);
        }
        rc = cdd_sem_extract_decl_specs(env, ftoks, fn, &is_td, btype,
                                        sizeof(btype), &dstart);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (btype[0] != '\0') {
          CDD_SNPRINTF(ctx->last_brace_btype, sizeof(ctx->last_brace_btype),
                       "%s", btype);
          return cdd_sem_parse_declarator_list(env, btype, is_td, NULL,
                                               &ftoks[dstart], fn - dstart,
                                               ctx->is_external ? NULL : node);
        }
      }
      if (!is_real_fn && fn > 3 && ftoks[0]->length == 3 &&
          memcmp(ftoks[0]->start, "for", 3) == 0 &&
          ftoks[1]->kind == CDD_TOKEN_LPAREN) {
        size_t semi = 2;
        while (semi < fn && ftoks[semi]->kind != CDD_TOKEN_SEMICOLON)
          semi++;
        if (semi > 2) {
          int is_td = 0;
          char btype[128];
          size_t dstart = 0;
          rc = cdd_sem_extract_decl_specs(env, &ftoks[2], semi - 2, &is_td,
                                          btype, sizeof(btype), &dstart);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (btype[0] != '\0' && 2 + dstart < semi) {
            rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_BLOCK);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (bind_ast)
              env->current_scope->ast_node = node;
            entered_scope = 1;
            rc = cdd_sem_parse_declarator_list(env, btype, 0, NULL,
                                               &ftoks[2 + dstart],
                                               semi - (2 + dstart), NULL);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, cdd_cst_scope_leave(env));
            }
          }
        }
      }
    }

    if (!entered_scope) {
      rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_FUNCTION);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (bind_ast)
        env->current_scope->ast_node = node;
      entered_scope = 1;
    }

    if (ctx && is_real_fn && rparen_idx > lparen_idx + 1) {
      rc = sem_parse_fn_params(env, &ftoks[lparen_idx + 1],
                               rparen_idx - lparen_idx - 1);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_scope_leave(env));
      }
    }
    break;
  }
  case CDD_CST_NAMESPACE_DECLARATION: {
    rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_NAMESPACE);
    if (rc != CDD_C_SUCCESS)
      return rc;
    entered_scope = 1;
    break;
  }
  case CDD_CST_DECLARATION: {
    char *name = NULL;
    rc = extract_identifier(node, &name);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (name) {
      rc = cdd_cst_scope_add_symbol(env, name, CDD_CST_SYMBOL_VARIABLE, node);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(name);
        return rc;
      }
      C_CDD_FREE(name);
    }
    break;
  }
  case CDD_CST_TYPE_SPECIFIER: {
    char *name = NULL;
    rc = extract_identifier(node, &name);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (name) {
      rc = cdd_cst_scope_add_symbol(env, name, CDD_CST_SYMBOL_STRUCT_TAG, node);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(name);
        return rc;
      }
      C_CDD_FREE(name);
    }
    break;
  }
  case CDD_CST_PREPROC_DIRECTIVE:
    if (ctx && node->num_children > 0 &&
        node->children[0].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *dt = node->children[0].val.token;
      if (dt->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        rc = sem_scan_include_token(env, dt, ctx);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (dt->kind == CDD_TOKEN_PREPROC_DEFINE) {
        rc = sem_index_define_token(env, dt);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    break;
  case CDD_CST_PREPROC_CONDITIONAL:
    if (ctx) {
      size_t ci = 0;
      cdd_cst_node_t *rec_decl = ctx->is_external ? NULL : node;
      while (ci < node->num_children) {
        if (node->children[ci].kind == CDD_CST_CHILD_TOKEN) {
          const cdd_token_t *ct = node->children[ci].val.token;
          if (ct->kind == CDD_TOKEN_PREPROC_INCLUDE) {
            rc = sem_scan_include_token(env, ct, ctx);
            if (rc != CDD_C_SUCCESS)
              return rc;
            ci++;
            continue;
          }
          if (ct->kind == CDD_TOKEN_PREPROC_DEFINE) {
            rc = sem_index_define_token(env, ct);
            if (rc != CDD_C_SUCCESS)
              return rc;
            ci++;
            continue;
          }
          if (ct->length == 0 ||
              (ct->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
               ct->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
              (ct->kind == CDD_TOKEN_OTHER && ct->start[0] == '#') ||
              ct->kind == CDD_TOKEN_LBRACE || ct->kind == CDD_TOKEN_RBRACE ||
              ct->kind == CDD_TOKEN_SEMICOLON) {
            ci++;
            continue;
          }
        } else {
          rc =
              analyze_node_ctx(env, node->children[ci].val.node, ctx, bind_ast);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ci++;
          continue;
        }
        {
          const cdd_token_t *utoks[128];
          size_t un = 0;
          int handled_blk = 0;
          int saw_semi = 0;
          int has_eq = 0;
          while (ci < node->num_children) {
            if (node->children[ci].kind == CDD_CST_CHILD_NODE) {
              cdd_cst_node_t *blk_ch = node->children[ci].val.node;
              if (has_eq) {
                ci++;
                continue;
              }
              if (un == 2 && utoks[0]->length == 6 &&
                  memcmp(utoks[0]->start, "extern", 6) == 0 &&
                  utoks[1]->kind == CDD_TOKEN_STRING) {
                ci++;
                rc = sem_analyze_children_in_scope(env, blk_ch, ctx, bind_ast);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                handled_blk = 1;
                break;
              }
              {
                int agg_td = 0;
                int agg_kind = 0;
                char agg_tag[121];
                rc = cdd_sem_classify_agg_header(utoks, un, &agg_td, &agg_kind,
                                                 agg_tag, sizeof(agg_tag));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (agg_kind > 0) {
                  const cdd_token_t *post_toks[64];
                  size_t n_post = 0;
                  ci++;
                  while (ci < node->num_children &&
                         node->children[ci].kind == CDD_CST_CHILD_TOKEN) {
                    const cdd_token_t *pt = node->children[ci].val.token;
                    if (pt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                        pt->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
                      break;
                    }
                    if (pt->length > 0 && n_post < 64)
                      post_toks[n_post++] = pt;
                    ci++;
                    if (pt->kind == CDD_TOKEN_SEMICOLON)
                      break;
                  }
                  rc = cdd_sem_register_aggregate_body(
                      env, agg_td, agg_kind, agg_tag, blk_ch, post_toks, n_post,
                      rec_decl, NULL, ctx);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  handled_blk = 1;
                  break;
                }
              }
              {
                int is_fn = 0;
                size_t lp_i = 0;
                size_t rp_i = 0;
                rc = cdd_sem_try_register_fn_tokens(env, utoks, un, rec_decl,
                                                    &is_fn, &lp_i, &rp_i);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ci++;
                rc = is_fn ? sem_analyze_preproc_fn_body(env, utoks, lp_i, rp_i,
                                                         blk_ch, ctx, bind_ast)
                           : analyze_node_ctx(env, blk_ch, ctx, bind_ast);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                handled_blk = 1;
                break;
              }
            } else {
              const cdd_token_t *st = node->children[ci].val.token;
              if (st->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                  st->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
                break;
              }
              if (st->kind == CDD_TOKEN_ASSIGN)
                has_eq = 1;
              if (st->length > 0 && un < 128)
                utoks[un++] = st;
              ci++;
              if (st->kind == CDD_TOKEN_SEMICOLON) {
                saw_semi = 1;
                break;
              }
            }
          }
          if (!handled_blk && saw_semi && un > 1) {
            int is_ctrl = 0;
            rc = cdd_sem_is_control_kw(utoks[0], &is_ctrl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_ctrl) {
              int is_td = 0;
              char btype[128];
              size_t dstart = 0;
              rc = cdd_sem_extract_decl_specs(env, utoks, un, &is_td, btype,
                                              sizeof(btype), &dstart);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (btype[0] != '\0') {
                rc = cdd_sem_parse_declarator_list(env, btype, is_td, NULL,
                                                   &utoks[dstart], un - dstart,
                                                   rec_decl);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
      return CDD_C_SUCCESS;
    }
    break;
  case CDD_CST_CLASS_DECLARATION:
  case CDD_CST_UNKNOWN:
    if (ctx) {
      const cdd_token_t *utoks[128];
      size_t un = 0;
      size_t ui;
      int has_eq_u = 0;
      cdd_cst_node_t *ublk = NULL;
      int is_ctrl = 0;
      memset((void *)utoks, 0, sizeof(utoks));
      ctx->last_brace_btype[0] = '\0';
      rc = cdd_sem_collect_direct_tokens(node, utoks, 128, &un, &ublk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (ui = 0; ui < un; ui++) {
        if (utoks[ui]->kind == CDD_TOKEN_ASSIGN)
          has_eq_u = 1;
      }
      if (un > 0 && (!ublk || has_eq_u)) {
        rc = cdd_sem_is_control_kw(utoks[0], &is_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ctrl) {
          int is_td = 0;
          char btype[128];
          size_t dstart = 0;
          rc = cdd_sem_extract_decl_specs(env, utoks, un, &is_td, btype,
                                          sizeof(btype), &dstart);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (btype[0] != '\0' && dstart < un) {
            rc = cdd_sem_parse_declarator_list(env, btype, is_td, NULL,
                                               &utoks[dstart], un - dstart,
                                               ctx->is_external ? NULL : node);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
    break;
  default:
    break;
  }

  rc = sem_analyze_children_in_scope(env, node, ctx, bind_ast);
  if (rc != CDD_C_SUCCESS) {
    if (entered_scope) {
      return cdd_c_keep_err(rc, cdd_cst_scope_leave(env));
    }
    return rc;
  }

  if (entered_scope) {
    return cdd_cst_scope_leave(env);
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Analyzes a synthetic parent preprocessor CST `ptree` into `env` and
 * deterministically frees `ptree` afterwards regardless of error outcome.
 *
 * @param[in,out] env Active semantic scope environment.
 * @param[in] ptree Synthetic parent preprocessor CST to analyze and free.
 * @param[in,out] ctx Semantic header-scanning context.
 * @return CDD_C_SUCCESS on success, or error code from analysis/free.
 */
static NO_DISCARD cdd_c_error_t sem_analyze_and_free_preproc_tree(
    cdd_cst_scope_env_t *env, cdd_cst_tree_t *ptree,
    struct cdd_semantic_scan_ctx_t *ctx) {
  cdd_c_error_t rc = analyze_node_ctx(env, ptree->root, ctx, 0);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(ptree));
  }
  return cdd_cst_tree_free(ptree);
}

/* Build semantic scope and symbol info from a CST with `-I` pre-scanning. */
cdd_c_error_t cdd_cst_build_semantic_info_ex(cdd_cst_tree_t *tree,
                                             const char *const *include_dirs,
                                             size_t num_include_dirs,
                                             cdd_cst_scope_env_t **out_env) {
  cdd_cst_scope_env_t *env = NULL;
  struct cdd_semantic_scan_ctx_t ctx;
  struct cdd_semantic_scan_ctx_t *ctx_ptr = NULL;
  const char **eff_inc_dirs = NULL;
  size_t num_eff_inc = 0;
  size_t max_eff_inc;
  cdd_c_error_t rc;
  size_t v;

  if (!tree || !out_env)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_cst_scope_env_init(&env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  max_eff_inc = (include_dirs != NULL ? num_include_dirs : 0u) +
                (tree->parent_preproc_dir != NULL ? 1u : 0u) +
                (tree->source_dir != NULL ? 1u : 0u);
  if (max_eff_inc > 0) {
    eff_inc_dirs =
        (const char **)C_CDD_MALLOC(max_eff_inc * sizeof(const char *));
    if (!eff_inc_dirs) {
      return cdd_c_keep_err(CDD_C_ERROR_MEMORY, cdd_cst_scope_env_free(env));
    }
    if (tree->parent_preproc_dir)
      eff_inc_dirs[num_eff_inc++] = tree->parent_preproc_dir;
    if (tree->source_dir)
      eff_inc_dirs[num_eff_inc++] = tree->source_dir;
    if (include_dirs != NULL) {
      for (v = 0; v < num_include_dirs; v++)
        eff_inc_dirs[num_eff_inc++] = include_dirs[v];
    }
  }

  memset(&ctx, 0, sizeof(ctx));
  ctx.include_dirs = num_eff_inc > 0 ? eff_inc_dirs : include_dirs;
  ctx.num_include_dirs = num_eff_inc;
  ctx.cur_dir = tree->source_dir;

  if (tree->base_tokens != NULL) {
    ctx_ptr = &ctx;
    if (tree->root)
      env->global_scope->ast_node = tree->root;
    if (tree->parent_preproc_ctx != NULL) {
      cdd_cst_tree_t *ptree = NULL;
      rc = cdd_cst_parse(az_span_create_from_str(tree->parent_preproc_ctx),
                         &ptree);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE((void *)eff_inc_dirs);
        return cdd_c_keep_err(rc, cdd_cst_scope_env_free(env));
      }
      ctx.is_external = 1;
      ctx.cur_dir = tree->parent_preproc_dir ? tree->parent_preproc_dir
                                             : tree->source_dir;
      rc = sem_analyze_and_free_preproc_tree(env, ptree, &ctx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE((void *)eff_inc_dirs);
        return cdd_c_keep_err(rc, cdd_c_keep_err(sem_visited_free(&ctx),
                                                 cdd_cst_scope_env_free(env)));
      }
      ctx.is_external = 0;
      ctx.cur_dir = tree->source_dir;
    }
  }

  rc = analyze_node_ctx(env, tree->root, ctx_ptr, tree->base_tokens != NULL);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE((void *)eff_inc_dirs);
    return cdd_c_keep_err(rc, cdd_c_keep_err(sem_visited_free(&ctx),
                                             cdd_cst_scope_env_free(env)));
  }
  C_CDD_FREE((void *)eff_inc_dirs);

  env->bound_tree = tree;
  tree->active_sem_env = env;
  *out_env = env;
  return sem_visited_free(&ctx);
}

/* Builds semantic scope and symbol information for an entire CST tree. */
cdd_c_error_t cdd_cst_build_semantic_info(cdd_cst_tree_t *tree,
                                          cdd_cst_scope_env_t **out_env) {
  return cdd_cst_build_semantic_info_ex(tree, NULL, 0, out_env);
}
