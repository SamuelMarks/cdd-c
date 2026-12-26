/**
 * @file c_lowering_vla.c
 * @brief C99 variable-length array (VLA) allocation, unwinding, sizeof(vla),
 * and flexible array member (FAM) lowering.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_vla.c`. */
#define C_LOW_FILE_SALT 0x14000
#endif

/**
 * @brief Checks if `nm` is defined by `#define nm ...` in `tree` with a body
 * containing only compile-time constant tokens (types, `sizeof`, literals, or
 * other constant `#define` macros).
 *
 * @param[in] ctx Lowering context.
 * @param[in] nm Macro identifier name to look up.
 * @param[in] depth Recursion depth guard.
 * @param[out] out_const Receives 1 if `nm` is a constant `#define` in this TU.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_const_tu_macro(struct c_lowering_ctx_t *ctx,
                                             const char *nm, int depth,
                                             int *out_const);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_const_tu_macro`. */
#define c_low_is_const_tu_macro(ctx, nm, depth, out_const)                     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_const_tu_macro((ctx), (nm), (depth), (out_const)))
#endif

/* Checks if `nm` is defined by `#define nm ...` in `tree` with a constant
   body. */
static cdd_c_error_t(c_low_is_const_tu_macro)(struct c_lowering_ctx_t *ctx,
                                              const char *nm, int depth,
                                              int *out_const) {
  size_t nlen = strlen(nm);
  size_t ti;
  cdd_c_error_t rc;
  *out_const = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (depth > 8)
    return CDD_C_SUCCESS;

  for (ti = 0; ti < ctx->tree->base_tokens->size; ti++) {
    const cdd_token_t *dt = &ctx->tree->base_tokens->tokens[ti];
    const char *s;
    size_t len, p = 0;
    int has_nm = 0;
    if (dt->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;
    s = (const char *)dt->start;
    len = dt->length;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_skip_hspace(s, p + 6, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_has_word_at(s, len, p, nm, &has_nm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_nm) {
      /* Found `#define nm ...`; record optional `(param, ...)` span */
      size_t param_s = 0;
      size_t param_e = 0;
      p += nlen;
      if (p < len && s[p] == '(') {
        param_s = ++p;
        while (p < len && s[p] != ')')
          p++;
        param_e = p;
        if (p < len)
          p++;
      }
      /* Scan replacement body tokens */
      while (p < len) {
        if (s[p] == '"' || s[p] == '\'') {
          rc = c_low_scan_quoted(s, p, len, &p);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        if (C_LOW_IS_ID_START(s[p])) {
          size_t is = p;
          char id[96];
          size_t il;
          size_t pi;
          int ok = 0;
          while (p < len && C_LOW_IS_ID_CHAR(s[p]))
            p++;
          il = p - is;
          if (il >= sizeof(id))
            return CDD_C_SUCCESS;
          memcpy(id, s + is, il);
          id[il] = '\0';
          {
            static const char *const k_cm_kw[] = {
                "sizeof", "_Alignof", "__alignof", "__alignof__",
                "int",    "unsigned", "signed",    "long",
                "short",  "char",     "double",    "float",
                "void",   "size_t",   "ptrdiff_t"};
            for (pi = 0; pi < sizeof(k_cm_kw) / sizeof(k_cm_kw[0]); pi++) {
              if (strcmp(id, k_cm_kw[pi]) == 0) {
                ok = 1;
                break;
              }
            }
          }
          for (pi = param_s; !ok && pi < param_e; pi++) {
            int has_prm = 0;
            rc = c_low_has_word_at(s + param_s, param_e - param_s, pi - param_s,
                                   id, &has_prm);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (has_prm)
              ok = 1;
          }
          if (!ok) {
            int has_low = 0;
            for (pi = 0; pi < il; pi++) {
              if (islower((unsigned char)id[pi]))
                has_low = 1;
            }
            if (!has_low)
              ok = 1;
          }
          if (!ok) {
            cdd_cst_symbol_t *sym = NULL;
            rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, id,
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sym != NULL)
              ok = 1;
            if (!ok) {
              rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, id,
                                          CDD_CST_SYMBOL_TYPEDEF, &sym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sym != NULL)
                ok = 1;
            }
          }
          if (!ok) {
            rc = c_low_is_const_tu_macro(ctx, id, depth + 1, &ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!ok)
            return CDD_C_SUCCESS;
          continue;
        }
        p++;
      }
      *out_const = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `tok` is a standard C primitive/stdint type keyword or
 * qualifier (never a runtime VLA variable name).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ty Set to 1 if `tok` is a builtin type/qualifier keyword.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t(c_low_is_builtin_type_or_qual)(const cdd_token_t *tok,
                                                        int *out_is_ty) {
  static const char *const k_ty_kw[] = {
      "void",     "char",     "short",     "int",      "long",
      "float",    "double",   "signed",    "unsigned", "_Bool",
      "bool",     "const",    "volatile",  "restrict", "__restrict",
      "size_t",   "ssize_t",  "ptrdiff_t", "intptr_t", "uintptr_t",
      "int8_t",   "int16_t",  "int32_t",   "int64_t",  "uint8_t",
      "uint16_t", "uint32_t", "uint64_t",  "_Complex", "complex",
      "_Atomic",  "struct",   "union",     "enum",     "__int128"};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ty = 0;
  for (i = 0; i < sizeof(k_ty_kw) / sizeof(k_ty_kw[0]); i++) {
    int eq = 0;
    rc = c_low_tok_eq(tok, k_ty_kw[i], &eq);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq) {
      *out_is_ty = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `toks[s..e_excl)` contains a runtime variable reference
 * (making an array bound a C99 VLA rather than an integer constant expression).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_vla Set to 1 if runtime VLA bound.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t(c_low_is_vla_bound)(struct c_lowering_ctx_t *ctx,
                                             const cdd_token_t *toks, size_t s,
                                             size_t e_excl, int *out_is_vla) {
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_vla = 0;
  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (tk->kind == CDD_TOKEN_IDENTIFIER) {
      static const char *const k_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                             "__alignof__", "offsetof"};
      size_t oi;
      int is_sz_op = 0;
      for (oi = 0; oi < sizeof(k_sz_ops) / sizeof(k_sz_ops[0]); oi++) {
        size_t ol = strlen(k_sz_ops[oi]);
        if (tk->length == ol && memcmp(tk->start, k_sz_ops[oi], ol) == 0) {
          is_sz_op = 1;
          break;
        }
      }
      if (is_sz_op) {
        size_t nx = 0;
        rc = c_low_next_nz(toks, k + 1, e_excl, &nx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nx < e_excl && toks[nx].kind == CDD_TOKEN_LPAREN) {
          rc = c_low_find_matching_delim(toks, nx, e_excl, &k);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          k = nx;
        }
        continue;
      }
    }
    {
      int is_bty = 0;
      rc = c_low_is_builtin_type_or_qual(tk, &is_bty);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_bty)
        continue;
    }
    if (tk->kind == CDD_TOKEN_IDENTIFIER && tk->length < 120) {
      char nm[128];
      cdd_cst_symbol_t *esym = NULL;
      size_t ci;
      int has_lower = 0;
      int is_cmac = 0;
      if (tk->length == 10 && memcmp(tk->start, "__min_size", 10) == 0) {
        *out_is_vla = 1;
        return CDD_C_SUCCESS;
      }
      for (ci = 0; ci < tk->length; ci++) {
        if (islower((unsigned char)tk->start[ci])) {
          has_lower = 1;
          break;
        }
      }
      if (!has_lower)
        continue;
      memcpy(nm, tk->start, tk->length);
      nm[tk->length] = '\0';
      rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                  CDD_CST_SYMBOL_ENUM_CONSTANT, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (esym != NULL)
        continue;
      rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                  CDD_CST_SYMBOL_TYPEDEF, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (esym != NULL)
        continue;
      rc = c_low_is_const_tu_macro(ctx, nm, 0, &is_cmac);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_cmac)
        continue;
      *out_is_vla = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

#if defined(_M_I86) || defined(__DOS__) || defined(MSDOS)
/** @brief Maximum concurrently active local VLAs tracked per function (MS-DOS).
 */
#define CDD_MAX_ACTIVE_VLAS 8
#else
/** @brief Maximum concurrently active local VLAs tracked per function. */
#define CDD_MAX_ACTIVE_VLAS 32
#endif

/*
 * @brief Lowers local C99 Variable Length Arrays (arbitrary size expressions,
 * multi-dimensional VLAs, scoped `sizeof(vla)`, and `alloca`/`malloc`/`hybrid`
 * modes with scope/return/break/continue cleanup).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_vlas(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct {
    char name[96];
    char elems_expr[256];
    char dim_exprs[4][128];
    int dims;
    int depth;
    int mode; /* 0 alloca, 1 malloc, 2 hybrid */
  } active_vlas[CDD_MAX_ACTIVE_VLAS];
  size_t blk_lb_stack[32];
  size_t num_vlas = 0;
  struct {
    int depth;
    int is_switch;
  } ctrl_stack[32];
  size_t num_ctrl = 0;
  int pending_ctrl = -1;
  int pending_pd = 0;
  int cur_depth = 0;
  int blk_is_cond[32];
  int blk_is_agg[32];
  int blk_pp_stack[32];
  int just_returned = 0;
  int pp_save_d[16];
  int pp_d = 0;
  char fn_ret[128];
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int eff_mode = 0;

  memset(blk_is_cond, 0, sizeof(blk_is_cond));
  memset(blk_is_agg, 0, sizeof(blk_is_agg));
  memset(blk_pp_stack, 0, sizeof(blk_pp_stack));
  fn_ret[0] = '\0';
  if (ctx->config) {
    if (ctx->config->vla_mode == CDD_VLA_MODE_HYBRID)
      eff_mode = 2;
    else if (ctx->config->vla_mode == CDD_VLA_MODE_MALLOC ||
             ctx->config->fallback_vla_to_malloc)
      eff_mode = 1;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_save_d[pp_d & 15] = cur_depth;
      pp_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      if (pp_d > 0 && cur_depth > pp_save_d[(pp_d - 1) & 15])
        cur_depth = pp_save_d[(pp_d - 1) & 15];
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_RBRACE)
      just_returned = 0;

    if (pending_ctrl >= 0) {
      if (t->kind == CDD_TOKEN_LPAREN)
        pending_pd++;
      else if (t->kind == CDD_TOKEN_RPAREN && pending_pd > 0)
        pending_pd--;
      else if (pending_pd == 0 && t->kind == CDD_TOKEN_SEMICOLON)
        pending_ctrl = -1;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      if (cur_depth == 0 && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN) {
        int pd = 0;
        size_t back = i;
        fn_ret[0] = '\0';
        while (back > 0) {
          back--;
          if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_RPAREN)
            pd++;
          else if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_LPAREN) {
            pd--;
            if (pd == 0) {
              if (back > 0 &&
                  tree->base_tokens->tokens[back - 1].kind ==
                      CDD_TOKEN_IDENTIFIER &&
                  tree->base_tokens->tokens[back - 1].length < 120) {
                char fn_nm[128];
                cdd_cst_symbol_t *fsym = NULL;
                memcpy(fn_nm, tree->base_tokens->tokens[back - 1].start,
                       tree->base_tokens->tokens[back - 1].length);
                fn_nm[tree->base_tokens->tokens[back - 1].length] = '\0';
                rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, fn_nm,
                                            CDD_CST_SYMBOL_FUNCTION, &fsym);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (fsym) {
                  CDD_SNPRINTF(fn_ret, sizeof(fn_ret), "%s", fsym->type_str);
                }
              }
              break;
            }
          }
        }
      }
      blk_is_cond[(size_t)cur_depth & 31U] =
          (cur_depth > 0 &&
           (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_KEYWORD_ELSE))
              ? 1
              : 0;
      blk_is_agg[(size_t)cur_depth & 31U] =
          ((cur_depth > 0 && blk_is_agg[(size_t)(cur_depth - 1) & 31U]) ||
           (i > 0 && (tree->base_tokens->tokens[i - 1].kind ==
                          CDD_TOKEN_KEYWORD_STRUCT ||
                      (tree->base_tokens->tokens[i - 1].length == 5 &&
                       memcmp(tree->base_tokens->tokens[i - 1].start, "union",
                              5) == 0))) ||
           (i >= 2 && (tree->base_tokens->tokens[i - 2].kind ==
                           CDD_TOKEN_KEYWORD_STRUCT ||
                       (tree->base_tokens->tokens[i - 2].length == 5 &&
                        memcmp(tree->base_tokens->tokens[i - 2].start, "union",
                               5) == 0))))
              ? 1
              : 0;
      blk_lb_stack[(size_t)cur_depth & 31U] = i;
      blk_pp_stack[(size_t)cur_depth & 31U] = pp_d;
      cur_depth++;
      if (pending_ctrl >= 0 && pending_pd == 0 && num_ctrl < 32) {
        ctrl_stack[num_ctrl].depth = cur_depth;
        ctrl_stack[num_ctrl].is_switch = pending_ctrl;
        num_ctrl++;
        pending_ctrl = -1;
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 3 && memcmp(t->start, "for", 3) == 0) ||
         (t->length == 5 && memcmp(t->start, "while", 5) == 0) ||
         (t->length == 2 && memcmp(t->start, "do", 2) == 0))) {
      pending_ctrl = 0;
      pending_pd = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "switch", 6) == 0) {
      pending_ctrl = 1;
      pending_pd = 0;
      continue;
    }

    /* Scoped `sizeof(vla)` or `sizeof vla` rewriting */
    if (num_vlas > 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "sizeof", 6) == 0 && i + 1 < tree->base_tokens->size) {
      size_t id_i = i + 1;
      size_t end_i = i + 1;
      if (tree->base_tokens->tokens[id_i].kind == CDD_TOKEN_LPAREN &&
          i + 3 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        id_i = i + 2;
        end_i = i + 3;
      }
      if (tree->base_tokens->tokens[id_i].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *vt = &tree->base_tokens->tokens[id_i];
        size_t vi;
        for (vi = num_vlas; vi-- > 0;) {
          if (strlen(active_vlas[vi].name) == vt->length &&
              memcmp(active_vlas[vi].name, vt->start, vt->length) == 0) {
            char sz_repl[384];
            CDD_SNPRINTF(sz_repl, sizeof(sz_repl),
                         "((%.255s) * sizeof(*%.95s))",
                         active_vlas[vi].elems_expr, active_vlas[vi].name);
            rc = c_low_replace_span(tree, i, end_i, sz_repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = end_i;
            break;
          }
        }
        continue;
      }
    }

    /* Flatten multi-dimensional VLA subscripts `vla[i0][i1]` -> `vla[...]` */
    if (num_vlas > 0 && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACKET) {
      size_t vi;
      for (vi = num_vlas; vi-- > 0;) {
        if (active_vlas[vi].dims >= 2 &&
            strlen(active_vlas[vi].name) == t->length &&
            memcmp(active_vlas[vi].name, t->start, t->length) == 0) {
          size_t sk = i + 1;
          int d = 0;
          char flat_idx[384];
          size_t end_sub = i;
          flat_idx[0] = '\0';
          while (d < active_vlas[vi].dims && sk < tree->base_tokens->size &&
                 tree->base_tokens->tokens[sk].kind == CDD_TOKEN_LBRACKET) {
            size_t rbk = sk + 1;
            int bdk = 1;
            char idx_s[128];
            while (rbk < tree->base_tokens->size) {
              if (tree->base_tokens->tokens[rbk].kind == CDD_TOKEN_LBRACKET)
                bdk++;
              else if (tree->base_tokens->tokens[rbk].kind ==
                       CDD_TOKEN_RBRACKET) {
                bdk--;
                if (bdk == 0)
                  break;
              }
              rbk++;
            }
            rc = c_low_slice_text(tree->base_tokens->tokens, sk + 1, rbk, idx_s,
                                  sizeof(idx_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (d == 0) {
              CDD_SNPRINTF(flat_idx, sizeof(flat_idx), "(%.127s)", idx_s);
            } else {
              char prev_idx[384];
              memcpy(prev_idx, flat_idx, sizeof(flat_idx));
              CDD_SNPRINTF(flat_idx, sizeof(flat_idx),
                           "((%.180s) * (%.95s) + (%.80s))", prev_idx,
                           active_vlas[vi].dim_exprs[d & 3], idx_s);
            }
            end_sub = rbk;
            sk = rbk + 1;
            d++;
          }
          if (d == active_vlas[vi].dims) {
            char sub_repl[512];
            CDD_SNPRINTF(sub_repl, sizeof(sub_repl), "%.95s[%.383s]",
                         active_vlas[vi].name, flat_idx);
            rc = c_low_replace_span(tree, i, end_sub, sub_repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = end_sub;
          }
          break;
        }
      }
    }

    /* Unwind heap/hybrid VLAs at `}` scope exit */
    if (t->kind == CDD_TOKEN_RBRACE) {
      char free_buf[1024];
      size_t fpos = 0;
      free_buf[0] = '\0';
      while (num_ctrl > 0 && ctrl_stack[num_ctrl - 1].depth == cur_depth)
        num_ctrl--;
      while (num_vlas > 0 && active_vlas[num_vlas - 1].depth == cur_depth) {
        num_vlas--;
        if (active_vlas[num_vlas].mode == 1) {
          fpos +=
              (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                   "free(%s); ", active_vlas[num_vlas].name);
        } else if (active_vlas[num_vlas].mode == 2) {
          fpos += (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                       "if (__cdd_vla_hp_%s) free(%s); ",
                                       active_vlas[num_vlas].name,
                                       active_vlas[num_vlas].name);
        }
      }
      if (!just_returned && fpos > 0) {
        rc = c_low_prepend_tok(tree, t, free_buf);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (cur_depth > 0) {
        cur_depth--;
        if (blk_is_cond[(size_t)cur_depth & 31U])
          just_returned = 0;
      }
      continue;
    }

    /* Unwind heap/hybrid VLAs on `return` */
    if (t->kind == CDD_TOKEN_KEYWORD_RETURN && num_vlas > 0) {
      char free_buf[1024];
      size_t fpos = 0;
      size_t vi;
      free_buf[0] = '\0';
      for (vi = num_vlas; vi-- > 0;) {
        if (active_vlas[vi].mode == 1) {
          fpos += (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                       "free(%s); ", active_vlas[vi].name);
        } else if (active_vlas[vi].mode == 2) {
          fpos +=
              (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                   "if (__cdd_vla_hp_%s) free(%s); ",
                                   active_vlas[vi].name, active_vlas[vi].name);
        }
      }
      if (fpos > 0) {
        size_t k = i + 1;
        while (k < tree->base_tokens->size &&
               tree->base_tokens->tokens[k].kind != CDD_TOKEN_SEMICOLON)
          k++;
        if (k < tree->base_tokens->size) {
          int is_void_r = (k == i + 1 || strcmp(fn_ret, "void") == 0);
          if (is_void_r) {
            char rb[1152];
            CDD_SNPRINTF(rb, sizeof(rb), "{ %sreturn", free_buf);
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_prepend_tok(tree, t, rb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_append_tok(tree, &tree->base_tokens->tokens[k], " }");
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            char rb[256];
            char sb[1152];
            const char *rt = fn_ret[0] != '\0' ? fn_ret : "int";
            CDD_SNPRINTF(rb, sizeof(rb), "{ %s __cdd_vret = (", rt);
            CDD_SNPRINTF(sb, sizeof(sb), "); %sreturn __cdd_vret; }", free_buf);
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_prepend_tok(tree, t, rb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                         CDD_TOKEN_SEMICOLON, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_append_tok(tree, &tree->base_tokens->tokens[k], sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          just_returned = 1;
          i = k;
          continue;
        }
      }
    }

    /* Unwind heap/hybrid VLAs on `break` / `continue` across loop/switch */
    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 5 && memcmp(t->start, "break", 5) == 0) ||
         (t->length == 8 && memcmp(t->start, "continue", 8) == 0)) &&
        num_vlas > 0 && num_ctrl > 0 && i + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_SEMICOLON) {
      int is_cont = (t->length == 8);
      int target_d = 0;
      size_t ci;
      for (ci = num_ctrl; ci-- > 0;) {
        if (!is_cont || !ctrl_stack[ci].is_switch) {
          target_d = ctrl_stack[ci].depth;
          break;
        }
      }
      if (target_d > 0) {
        char free_buf[1024];
        size_t fpos = 0;
        size_t vi;
        free_buf[0] = '\0';
        for (vi = num_vlas; vi-- > 0;) {
          if (active_vlas[vi].depth < target_d)
            break;
          if (active_vlas[vi].mode == 1) {
            fpos +=
                (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                     "free(%s); ", active_vlas[vi].name);
          } else if (active_vlas[vi].mode == 2) {
            fpos += (size_t)CDD_SNPRINTF(
                free_buf + fpos, sizeof(free_buf) - fpos,
                "if (__cdd_vla_hp_%s) free(%s); ", active_vlas[vi].name,
                active_vlas[vi].name);
          }
        }
        if (fpos > 0) {
          char cb[1152];
          CDD_SNPRINTF(cb, sizeof(cb), "{ %s%s; }", free_buf,
                       is_cont ? "continue" : "break");
          rc = c_low_replace_span(tree, i, i + 1, cb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i++;
          continue;
        }
      }
    }

    /* Local VLA declaration: `<Type> <ident>[<dim0>][<dim1>]...;` */
    if (cur_depth > 0 && !blk_is_agg[(size_t)(cur_depth - 1) & 31U] &&
        t->kind == CDD_TOKEN_LBRACKET && i >= 2) {
      int prev_is_id = 0;
      rc = c_low_is_ident_tok(&tree->base_tokens->tokens[i - 1], &prev_is_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_is_id) {
        /* Verify `<ident>` is preceded by a type specifier (declaration, not
           array subscript `arr[idx];`!) */
        cdd_token_t *id_tok = &tree->base_tokens->tokens[i - 1];
        cdd_token_t *prev_spec = &tree->base_tokens->tokens[i - 2];
        int is_decl_ctx = 0;
        if (prev_spec->kind == CDD_TOKEN_KEYWORD_INT ||
            prev_spec->kind == CDD_TOKEN_STAR ||
            prev_spec->kind == CDD_TOKEN_IDENTIFIER) {
          if (!(prev_spec->length == 6 &&
                memcmp(prev_spec->start, "sizeof", 6) == 0)) {
            /* Scan back to statement start (`;`, `{`, `}`) to verify no `=`,
               `(`, `static`, `extern`, or `typedef` before `id_tok` */
            size_t ds = i - 1;
            is_decl_ctx = 1;
            for (;; ds--) {
              const cdd_token_t *dtk = &tree->base_tokens->tokens[ds - 1];
              enum cdd_token_kind_t dk = dtk->kind;
              int is_st_or_td = 0;
              int is_dtk_pp = 0;
              int is_dtk_td = 0;
              if (dk == CDD_TOKEN_SEMICOLON || dk == CDD_TOKEN_LBRACE ||
                  dk == CDD_TOKEN_RBRACE)
                break;
              rc = c_low_is_pp_tok(dtk, &is_dtk_pp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_dtk_pp)
                break;
              rc = c_low_is_storage_spec_tok(ctx, dtk, &is_st_or_td);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_st_or_td && dk != CDD_TOKEN_ASSIGN &&
                  dk != CDD_TOKEN_LPAREN && dk != CDD_TOKEN_PLUS &&
                  dk != CDD_TOKEN_MINUS) {
                rc = c_low_tok_eq(dtk, "typedef", &is_dtk_td);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (is_st_or_td || dk == CDD_TOKEN_ASSIGN ||
                  dk == CDD_TOKEN_LPAREN || dk == CDD_TOKEN_PLUS ||
                  dk == CDD_TOKEN_MINUS || is_dtk_td) {
                is_decl_ctx = 0;
                break;
              }
            }
            if (is_decl_ctx) {
              size_t k = i;
              int any_vla_dim = 0;
              int dims = 0;
              int dim_vla_flags[4];
              char cur_dims[4][128];
              char total_expr[256];
              size_t tpos = 0;
              memset(dim_vla_flags, 0, sizeof(dim_vla_flags));
              memset(cur_dims, 0, sizeof(cur_dims));
              total_expr[0] = '\0';

              while (k < tree->base_tokens->size &&
                     tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACKET) {
                size_t rb = k + 1;
                int bd = 1;
                int dim_vla = 0;
                char dim_s[128];
                while (rb < tree->base_tokens->size) {
                  if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_LBRACKET)
                    bd++;
                  else if (tree->base_tokens->tokens[rb].kind ==
                           CDD_TOKEN_RBRACKET) {
                    bd--;
                    if (bd == 0)
                      break;
                  }
                  rb++;
                }
                if (rb >= tree->base_tokens->size || rb == k + 1) {
                  dims = 0;
                  break;
                }
                if (num_vlas > 0) {
                  size_t vsk;
                  for (vsk = k + 1; vsk < rb; vsk++) {
                    const cdd_token_t *stk = &tree->base_tokens->tokens[vsk];
                    if (stk->kind == CDD_TOKEN_IDENTIFIER && stk->length == 6 &&
                        memcmp(stk->start, "sizeof", 6) == 0) {
                      size_t id_vs = vsk + 1;
                      size_t end_vs = vsk + 1;
                      if (tree->base_tokens->tokens[id_vs].kind ==
                              CDD_TOKEN_LPAREN &&
                          vsk + 3 < rb &&
                          tree->base_tokens->tokens[vsk + 3].kind ==
                              CDD_TOKEN_RPAREN) {
                        id_vs = vsk + 2;
                        end_vs = vsk + 3;
                      }
                      if (tree->base_tokens->tokens[id_vs].kind ==
                          CDD_TOKEN_IDENTIFIER) {
                        const cdd_token_t *vtok =
                            &tree->base_tokens->tokens[id_vs];
                        size_t vvi;
                        for (vvi = num_vlas; vvi-- > 0;) {
                          if (strlen(active_vlas[vvi].name) == vtok->length &&
                              memcmp(active_vlas[vvi].name, vtok->start,
                                     vtok->length) == 0) {
                            char vsz_repl[384];
                            CDD_SNPRINTF(vsz_repl, sizeof(vsz_repl),
                                         "((%.255s) * sizeof(*%.95s))",
                                         active_vlas[vvi].elems_expr,
                                         active_vlas[vvi].name);
                            rc =
                                c_low_replace_span(tree, vsk, end_vs, vsz_repl);
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            dim_vla = 1;
                            vsk = end_vs;
                            break;
                          }
                        }
                      }
                    }
                  }
                }
                if (!dim_vla) {
                  rc = c_low_is_vla_bound(ctx, tree->base_tokens->tokens, k + 1,
                                          rb, &dim_vla);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (dim_vla)
                  any_vla_dim = 1;
                if (dims < 4)
                  dim_vla_flags[dims] = dim_vla;
                rc = c_low_slice_text(tree->base_tokens->tokens, k + 1, rb,
                                      dim_s, sizeof(dim_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                memcpy(cur_dims[dims & 3], dim_s, sizeof(dim_s));
                tpos += (size_t)CDD_SNPRINTF(
                    total_expr + tpos, sizeof(total_expr) - tpos,
                    dims > 0 ? " * (%.127s)" : "(%.127s)", dim_s);
                dims++;
                k = rb + 1;
              }

              if (dims > 0 && any_vla_dim && k < tree->base_tokens->size &&
                  tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON &&
                  id_tok->length < 95) {
                char vname[96];
                char ty_s[128];
                char repl[2048];
                int is_ptr_to_const_row =
                    (ctx->config &&
                     (ctx->config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) !=
                         0 &&
                     dims == 2 && dim_vla_flags[0] && !dim_vla_flags[1]);
                const char *alloca_fn = ctx->is_msvc ? "_alloca" : "alloca";
                int hoist_vla =
                    (ctx->is_legacy_c89 &&
                     pp_d <= blk_pp_stack[(size_t)(cur_depth - 1) & 31U]);
                if (eff_mode != 1 && !ctx->is_msvc &&
                    (!ctx->config || ctx->config->target_profile !=
                                         CDD_TARGET_PROFILE_WATCOM)) {
                  ctx->used_alloca_shim = 1;
                }
                memcpy(vname, id_tok->start, id_tok->length);
                vname[id_tok->length] = '\0';
                rc = c_low_slice_text(tree->base_tokens->tokens, ds, i - 1,
                                      ty_s, sizeof(ty_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;

                if (num_vlas < CDD_MAX_ACTIVE_VLAS) {
                  CDD_SNPRINTF(active_vlas[num_vlas].name,
                               sizeof(active_vlas[0].name), "%s", vname);
                  if (is_ptr_to_const_row) {
                    CDD_SNPRINTF(active_vlas[num_vlas].elems_expr,
                                 sizeof(active_vlas[0].elems_expr), "(%s)",
                                 cur_dims[0]);
                    active_vlas[num_vlas].dims = 1;
                  } else {
                    CDD_SNPRINTF(active_vlas[num_vlas].elems_expr,
                                 sizeof(active_vlas[0].elems_expr), "%s",
                                 total_expr);
                    active_vlas[num_vlas].dims = dims;
                  }
                  memcpy(active_vlas[num_vlas].dim_exprs, cur_dims,
                         sizeof(cur_dims));
                  active_vlas[num_vlas].depth = cur_depth;
                  active_vlas[num_vlas].mode = eff_mode;
                  num_vlas++;
                }

                if (is_ptr_to_const_row) {
                  if (hoist_vla) {
                    char top_v[768];
                    size_t lb_idx = blk_lb_stack[(size_t)(cur_depth - 1) & 31U];
                    if (eff_mode == 2) {
                      CDD_SNPRINTF(top_v, sizeof(top_v),
                                   " size_t __cdd_vla_sz_%s; int "
                                   "__cdd_vla_hp_%s; %s (*%s)[%s];",
                                   vname, vname, ty_s, vname, cur_dims[1]);
                      CDD_SNPRINTF(
                          repl, sizeof(repl),
                          "__cdd_vla_sz_%s = ((%s)) * sizeof(*%s); "
                          "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s = "
                          "(%s (*)[%s])(__cdd_vla_hp_%s ? "
                          "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                          vname, cur_dims[0], vname, vname, vname, vname, ty_s,
                          cur_dims[1], vname, vname, alloca_fn, vname);
                    } else {
                      CDD_SNPRINTF(top_v, sizeof(top_v), " %s (*%s)[%s];", ty_s,
                                   vname, cur_dims[1]);
                      CDD_SNPRINTF(repl, sizeof(repl),
                                   "%s = (%s (*)[%s])%s(((%s)) * sizeof(*%s))",
                                   vname, ty_s, cur_dims[1],
                                   eff_mode == 1 ? "malloc" : alloca_fn,
                                   cur_dims[0], vname);
                    }
                    rc = c_low_insert_after_lbrace(
                        tree, &tree->base_tokens->tokens[lb_idx], top_v);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else if (eff_mode == 2) {
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "size_t __cdd_vla_sz_%s = ((%s)) * sizeof(%s[%s]); int "
                        "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s "
                        "(*%s)[%s] = (%s (*)[%s])(__cdd_vla_hp_%s ? "
                        "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                        vname, cur_dims[0], ty_s, cur_dims[1], vname, vname,
                        ty_s, vname, cur_dims[1], ty_s, cur_dims[1], vname,
                        vname, alloca_fn, vname);
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else {
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "%s (*%s)[%s] = (%s (*)[%s])%s(((%s)) * sizeof(*%s))",
                        ty_s, vname, cur_dims[1], ty_s, cur_dims[1],
                        eff_mode == 1 ? "malloc" : alloca_fn, cur_dims[0],
                        vname);
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  i = k;
                  continue;
                }

                if (hoist_vla) {
                  char top_v[768];
                  size_t lb_idx = blk_lb_stack[(size_t)(cur_depth - 1) & 31U];
                  if (eff_mode == 2) {
                    CDD_SNPRINTF(
                        top_v, sizeof(top_v),
                        " size_t __cdd_vla_sz_%s; int __cdd_vla_hp_%s; "
                        "%s *%s;",
                        vname, vname, ty_s, vname);
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "__cdd_vla_sz_%s = (%s) * sizeof(%s); __cdd_vla_hp_%s "
                        "= "
                        "(__cdd_vla_sz_%s > 4096); %s = (%s *)(__cdd_vla_hp_%s "
                        "? "
                        "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                        vname, total_expr, ty_s, vname, vname, vname, ty_s,
                        vname, vname, alloca_fn, vname);
                  } else {
                    CDD_SNPRINTF(top_v, sizeof(top_v), " %s *%s;", ty_s, vname);
                    CDD_SNPRINTF(repl, sizeof(repl),
                                 "%s = (%s *)%s((%s) * sizeof(*%s))", vname,
                                 ty_s, eff_mode == 1 ? "malloc" : alloca_fn,
                                 total_expr, vname);
                  }
                  rc = c_low_insert_after_lbrace(
                      tree, &tree->base_tokens->tokens[lb_idx], top_v);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else if (eff_mode == 2) {
                  CDD_SNPRINTF(
                      repl, sizeof(repl),
                      "size_t __cdd_vla_sz_%s = (%s) * sizeof(%s); int "
                      "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s *%s = "
                      "(%s *)(__cdd_vla_hp_%s ? malloc(__cdd_vla_sz_%s) : "
                      "%s(__cdd_vla_sz_%s))",
                      vname, total_expr, ty_s, vname, vname, ty_s, vname, ty_s,
                      vname, vname, alloca_fn, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else if (eff_mode == 1) {
                  CDD_SNPRINTF(repl, sizeof(repl),
                               "%s *%s = (%s *)malloc((%s) * sizeof(*%s))",
                               ty_s, vname, ty_s, total_expr, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else {
                  CDD_SNPRINTF(repl, sizeof(repl),
                               "%s *%s = (%s *)%s((%s) * sizeof(*%s))", ty_s,
                               vname, ty_s, alloca_fn, total_expr, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                i = k;
                continue;
              }
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers trailing struct flexible array member declarations (`T f[];`
 * and GNU `T f[0];`) to `T f[1];` on strict C89 profiles (`C4200`), and lowers
 * GNU `T f[0];` to standard C99/C11 `T f[];` on `MSVC_MODERN`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_lower_fam_member_decls(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int agg_stack[32];
  cdd_c_error_t rc;

  if (!ctx->is_legacy_c89 && !ctx->is_msvc)
    return CDD_C_SUCCESS;
  memset(agg_stack, 0, sizeof(agg_stack));

  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      rc = c_low_lbrace_is_agg(toks, i, 0, NULL, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      agg_stack[brace_d & 31] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN) {
      paren_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN) {
      paren_d -= (paren_d > 0);
      continue;
    }
    if (brace_d > 0 && agg_stack[(brace_d - 1) & 31] && paren_d == 0 &&
        t->kind == CDD_TOKEN_LBRACKET) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ctx->is_legacy_c89 && nx < n && toks[nx].kind == CDD_TOKEN_RBRACKET) {
        size_t af = 0;
        rc = c_low_next_nz(toks, nx + 1, n, &af);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (af < n && toks[af].kind == CDD_TOKEN_SEMICOLON) {
          rc = c_low_prepend_tok(tree, &toks[nx], "1");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (nx < n && toks[nx].kind == CDD_TOKEN_NUMBER) {
        size_t rb = 0;
        rc = c_low_next_nz(toks, nx + 1, n, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rb < n && toks[rb].kind == CDD_TOKEN_RBRACKET) {
          size_t af = 0;
          rc = c_low_next_nz(toks, rb + 1, n, &af);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (af < n && toks[af].kind == CDD_TOKEN_SEMICOLON) {
            int fl = 0, pr = 0, zr = 0, ok = 0;
            rc = c_low_parse_num_lit_ieee((const char *)toks[nx].start,
                                          toks[nx].length, &fl, &pr, &zr, &ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok & (int)(!fl) & zr) {
              const char *zr_rep = ctx->is_legacy_c89 ? "1" : "";
              rc = replace_token_with_text(tree, &toks[nx],
                                           ctx->is_legacy_c89 ? CDD_TOKEN_NUMBER
                                                              : CDD_TOKEN_OTHER,
                                           zr_rep, strlen(zr_rep));
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks recursively whether `scope` contains any `struct`/`union` tag
 * symbol with an active flexible array member (`is_fam != 0`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] scope Scope tree node to inspect.
 * @param[out] out_any Set to 1 if any FAM-bearing struct/union exists.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_scope_has_fam(const struct c_lowering_ctx_t *ctx,
                    const cdd_cst_scope_t *scope, int *out_any);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_scope_has_fam`. */
#define c_low_scope_has_fam(ctx, scope, out_any)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_scope_has_fam((ctx), (scope), (out_any)))
#endif

/* Checks recursively whether `scope` contains any `struct`/`union` tag symbol
   with an active flexible array member. */
static NO_DISCARD
cdd_c_error_t(c_low_scope_has_fam)(const struct c_lowering_ctx_t *ctx,
                                   const cdd_cst_scope_t *scope, int *out_any) {
  const cdd_cst_symbol_t *sym;
  size_t ci;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_any = 0;
  for (sym = scope->symbols; sym; sym = sym->next) {
    if (((int)(sym->kind == CDD_CST_SYMBOL_STRUCT_TAG) |
         (int)(sym->kind == CDD_CST_SYMBOL_UNION_TAG)) &&
        !(ctx->is_legacy_c89 && sym->decl_node != NULL)) {
      const cdd_cst_field_info_t *fi;
      for (fi = sym->fields; fi; fi = fi->next) {
        if (fi->is_fam) {
          *out_any = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  for (ci = 0; ci < scope->num_children; ci++) {
    rc = c_low_scope_has_fam(ctx, scope->children[ci], out_any);
    if (rc != CDD_C_SUCCESS || *out_any)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves whether variable type `raw_type` is a by-value aggregate
 * bearing a flexible array member, extracting the FAM element type into
 * `elem_buf`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] raw_type Variable canonical C type string.
 * @param[out] elem_buf Destination buffer (`>= 256` bytes) for FAM element
 * type.
 * @param[out] out_has_fam Set to 1 if `raw_type` is a by-value FAM struct.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_type_fam_elem(const struct c_lowering_ctx_t *ctx, const char *raw_type,
                    char *elem_buf, int *out_has_fam) {
  cdd_cst_symbol_t *agg_sym = NULL;
  int is_union = 0;
  const cdd_cst_field_info_t *fi;
  cdd_c_error_t rc;

  *out_has_fam = 0;
  elem_buf[0] = '\0';
  rc = c_low_lookup_agg_sym(ctx, raw_type, &agg_sym, &is_union);
  if (rc != CDD_C_SUCCESS || agg_sym == NULL ||
      (ctx->is_legacy_c89 && agg_sym->decl_node != NULL)) {
    return rc;
  }
  for (fi = agg_sym->fields; fi; fi = fi->next) {
    if (fi->is_fam) {
      size_t el = strlen(fi->type_str);
      el -= (memcmp(fi->type_str + el - 3, "[0]", 3) == 0) ? 3u : 1u;
      while (fi->type_str[el - 1] == ' ')
        el--;
      memcpy(elem_buf, fi->type_str, el);
      elem_buf[el] = '\0';
      *out_has_fam = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Structurally wraps by-value stack instantiations of FAM-bearing
 * structs (`hnswNode query;`) in an aligned union/padded storage wrapper on
 * MSVC to eliminate `/W4` `warning C4815` without `#pragma warning`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in,out] io_mutated Set to 1 if any stack FAM declaration was wrapped.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_msvc_stack_fam(struct c_lowering_ctx_t *ctx,
                                                int *io_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  int any_fam = 0;
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int saw_eq = 0;
  int init_bd = 0;
  int agg_stack[32];
  size_t blk_lb[32];
  size_t stmt_s = 0;
  cdd_c_error_t rc;

  rc = c_low_scope_has_fam(ctx, ctx->sem_env->global_scope, &any_fam);
  if (rc != CDD_C_SUCCESS || !any_fam)
    return rc;

  memset(agg_stack, 0, sizeof(agg_stack));
  memset(blk_lb, 0, sizeof(blk_lb));

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    enum cdd_token_kind_t tk = t->kind;
    if (t->length == 0)
      continue;
    if (tk == CDD_TOKEN_ASSIGN && paren_d == 0 && init_bd == 0) {
      saw_eq = 1;
      continue;
    }
    if (tk == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      if (saw_eq) {
        init_bd++;
        continue;
      }
      rc = c_low_lbrace_is_agg(toks, i, 1, NULL, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      agg_stack[brace_d & 31] = is_agg;
      blk_lb[brace_d & 31] = i;
      brace_d++;
      stmt_s = i + 1;
      continue;
    }
    if (tk == CDD_TOKEN_RBRACE) {
      if (init_bd > 0) {
        init_bd--;
        continue;
      }
      brace_d -= (brace_d > 0);
      stmt_s = i + 1;
      continue;
    }
    if (tk == CDD_TOKEN_LPAREN) {
      paren_d++;
      continue;
    }
    if (tk == CDD_TOKEN_RPAREN) {
      paren_d -= (paren_d > 0);
      continue;
    }
    if (paren_d == 0 && init_bd == 0 && tk == CDD_TOKEN_COLON) {
      stmt_s = i + 1;
      continue;
    }
    if (tk == CDD_TOKEN_SEMICOLON && paren_d == 0 && init_bd == 0) {
      size_t cur_st = stmt_s;
      stmt_s = i + 1;
      saw_eq = 0;
      if (brace_d > 0 && !agg_stack[(brace_d - 1) & 31]) {
        size_t ds = 0, eq_i = i, k, vk = 0;
        int pd = 0, bad_d = 0;
        rc = c_low_next_code_tok(toks, cur_st, i, &ds);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (k = ds; k < i; k++) {
          const cdd_token_t *kt = &toks[k];
          enum cdd_token_kind_t kk = kt->kind;
          if (kt->length == 0)
            continue;
          pd += C_LOW_TOK_NEST_DELTA(kk);
          if (pd == 0 && eq_i == i) {
            if (kk == CDD_TOKEN_ASSIGN) {
              eq_i = k;
            } else if (((int)(kk == CDD_TOKEN_COMMA) |
                        (int)(kk == CDD_TOKEN_STAR) |
                        (int)(kk == CDD_TOKEN_LBRACKET) |
                        (int)(kk == CDD_TOKEN_RPAREN) |
                        (int)(kk == CDD_TOKEN_KEYWORD_RETURN)) ||
                       (kt->length == 6 &&
                        ((int)(memcmp(kt->start, "static", 6) == 0) |
                         (int)(memcmp(kt->start, "extern", 6) == 0))) ||
                       (kt->length == 7 &&
                        memcmp(kt->start, "typedef", 7) == 0)) {
              bad_d = 1;
              break;
            }
          }
        }
        if (!bad_d && eq_i > ds) {
          rc = c_low_prev_nz(toks, eq_i, &vk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (vk > ds + 1 && toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER &&
              toks[vk - 1].length < 95) {
            size_t var_i = vk - 1;
            size_t var_len = toks[var_i].length;
            char var_nm[96];
            char elem_ty[256];
            int has_fam = 0;
            const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
            cdd_cst_symbol_t *vsym = NULL;
            memcpy(var_nm, toks[var_i].start, var_len);
            var_nm[var_len] = '\0';
            rc = c_low_scope_at_tok(ctx, sc, var_i, &sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_opt_scope_lookup(sc, var_nm, CDD_CST_SYMBOL_VARIABLE,
                                        &vsym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vsym != NULL) {
              rc = c_low_type_fam_elem(ctx, vsym->type_str, elem_ty, &has_fam);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (has_fam) {
              const char *clean_ty = vsym->type_str;
              char wrap_nm[128];
              char ref_expr[160];
              struct c_low_strbuf_t sb;
              size_t blk_rb = n, rk;
              if (strncmp(clean_ty, "const ", 6) == 0)
                clean_ty += 6;
              CDD_SNPRINTF(wrap_nm, sizeof(wrap_nm), "__cdd_fam_%s", var_nm);
              CDD_SNPRINTF(ref_expr, sizeof(ref_expr), "(%s.node)", wrap_nm);
              memset(&sb, 0, sizeof(sb));
              rc = c_low_sb_append_n(
                  &sb, 8, "union { ", clean_ty,
                  " node; unsigned char __cdd_fam_pad[sizeof(", clean_ty,
                  ") + sizeof(", elem_ty, ")]; } ", wrap_nm);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              if (eq_i < i) {
                size_t init_s = 0;
                char *init_txt = NULL;
                int is_b;
                rc = c_low_next_nz(toks, eq_i + 1, i, &init_s);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_slice_text_dup(toks, init_s, i, &init_txt);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                is_b = (toks[init_s].kind == CDD_TOKEN_LBRACE);
                rc = c_low_sb_append_n(&sb, 5, is_b ? " = { " : "; ",
                                       is_b ? "" : ref_expr, is_b ? "" : " = ",
                                       init_txt, is_b ? " };" : ";");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(init_txt);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                C_CDD_FREE(init_txt);
              } else {
                rc = c_low_sb_append(&sb, ";");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
              }
              rc = c_low_replace_span(tree, ds, i, sb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_free(&sb);
              if (rc != CDD_C_SUCCESS)
                return rc;

              rc = c_low_find_matching_rbrace(toks, blk_lb[(brace_d - 1) & 31],
                                              n, &blk_rb);
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (rk = i + 1; rk < blk_rb; rk++) {
                if (toks[rk].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[rk].length == var_len &&
                    memcmp(toks[rk].start, var_nm, var_len) == 0) {
                  size_t pk_r = 0, nx_r = 0;
                  int skip_r;
                  const cdd_cst_scope_t *rsc = sc;
                  cdd_cst_symbol_t *rsym = NULL;
                  const cdd_token_t *pt_r;
                  rc = c_low_prev_nz(toks, rk, &pk_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_next_nz(toks, rk + 1, blk_rb, &nx_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  pt_r = &toks[pk_r - 1];
                  skip_r =
                      ((int)(pt_r->kind == CDD_TOKEN_DOT) |
                       (int)(pt_r->kind == CDD_TOKEN_ARROW) |
                       (int)(pt_r->kind == CDD_TOKEN_KEYWORD_STRUCT) |
                       (int)(pt_r->length == 4 &&
                             memcmp(pt_r->start, "goto", 4) == 0)) ||
                      (nx_r < blk_rb && toks[nx_r].kind == CDD_TOKEN_COLON &&
                       ((int)(pt_r->kind == CDD_TOKEN_SEMICOLON) |
                        (int)(pt_r->kind == CDD_TOKEN_LBRACE) |
                        (int)(pt_r->kind == CDD_TOKEN_RBRACE)));
                  if (!skip_r) {
                    rc = c_low_scope_at_tok(ctx, rsc, rk, &rsc);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_opt_scope_lookup(rsc, var_nm,
                                                CDD_CST_SYMBOL_VARIABLE, &rsym);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (rsym == vsym) {
                      const char *pr = NULL;
                      rc = cdd_pool_string_safe(tree, ref_expr, &pr);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      rc = replace_token_with_text(tree, &toks[rk],
                                                   CDD_TOKEN_IDENTIFIER, pr,
                                                   strlen(pr));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                }
              }
              *io_mutated = 1;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
