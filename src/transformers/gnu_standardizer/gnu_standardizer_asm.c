/**
 * @file gnu_standardizer_asm.c
 * @brief GCC inline assembly (`__asm__`, `__asm`, `asm`) lowering pass for MSVC
 * and strict ISO C89 targets.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
#include <ctype.h>
/* clang-format on */

/**
 * @brief Rewrites `asm [volatile] ("" : ... : "memory")` memory barrier idioms
 * inside `#define` directives to `_ReadWriteBarrier()` on MSVC and `((void)0)`
 * on non-MSVC targets.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok `CDD_TOKEN_PREPROC_DEFINE` token to inspect.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_rewrite_define_asm_barrier(cdd_cst_tree_t *tree, cdd_token_t *tok,
                               int is_msvc,
                               struct gnu_standardizer_ctx_t *gctx) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  size_t body_s;
  char *out = NULL;
  size_t out_cap;
  size_t w = 0;
  int changed = 0;
  const char *repl = is_msvc ? "_ReadWriteBarrier()" : "((void)0)";
  size_t rlen = strlen(repl);
  const char *pooled = NULL;
  cdd_c_error_t rc;

  if (len < 16 || s[0] != '#')
    return CDD_C_SUCCESS;
  p = 1;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p + 6 < len && memcmp(s + p, "define", 6) == 0)
    p += 6;
  rc = gnu_skip_def_ws(s, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && (isalnum((unsigned char)s[p]) || s[p] == '_'))
    p++;
  if (p < len && s[p] == '(') {
    p++;
    while (p < len && s[p] != ')')
      p++;
    if (p < len)
      p++;
  }
  body_s = p;
  if (body_s >= len)
    return CDD_C_SUCCESS;

  out_cap = len * 2 + 128;
  rc = gnu_malloc(out_cap, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(out, s, body_s);
  w = body_s;

  while (p < len) {
    size_t asm_end = 0;
    int prev_id =
        (p > body_s && (isalnum((unsigned char)s[p - 1]) || s[p - 1] == '_'));
    if (!prev_id) {
      if (p + 3 <= len && memcmp(s + p, "asm", 3) == 0 &&
          (p + 3 == len ||
           !(isalnum((unsigned char)s[p + 3]) || s[p + 3] == '_'))) {
        asm_end = p + 3;
      } else if (p + 5 <= len && memcmp(s + p, "__asm", 5) == 0 &&
                 (p + 5 == len ||
                  !(isalnum((unsigned char)s[p + 5]) || s[p + 5] == '_'))) {
        asm_end = p + 5;
      } else if (p + 7 <= len && memcmp(s + p, "__asm__", 7) == 0 &&
                 (p + 7 == len ||
                  !(isalnum((unsigned char)s[p + 7]) || s[p + 7] == '_'))) {
        asm_end = p + 7;
      }
    }
    if (asm_end > 0) {
      size_t q = asm_end;
      size_t vol_len = 0;
      rc = gnu_skip_def_ws(s, len, &q);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out);
        return rc;
      }
      if (q + 8 <= len && memcmp(s + q, "volatile", 8) == 0 &&
          !(isalnum((unsigned char)s[q + 8]) || s[q + 8] == '_')) {
        vol_len = 8;
      } else if (q + 10 <= len && memcmp(s + q, "__volatile", 10) == 0 &&
                 !(isalnum((unsigned char)s[q + 10]) || s[q + 10] == '_')) {
        vol_len = 10;
      } else if (q + 12 <= len && memcmp(s + q, "__volatile__", 12) == 0 &&
                 !(isalnum((unsigned char)s[q + 12]) || s[q + 12] == '_')) {
        vol_len = 12;
      }
      if (vol_len > 0) {
        q += vol_len;
        rc = gnu_skip_def_ws(s, len, &q);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
      }
      if (q < len && s[q] == '(') {
        size_t t = q + 1;
        rc = gnu_skip_def_ws(s, len, &t);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (t + 2 < len && s[t] == '"' && s[t + 1] == '"') {
          size_t k = t + 2;
          int saw_colon_or_mem = 0;
          int ok_bar = 1;
          while (k < len && s[k] != ')') {
            rc = gnu_skip_def_ws(s, len, &k);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(out);
              return rc;
            }
            if (k >= len || s[k] == ')')
              break;
            if (s[k] == ':' || s[k] == ',') {
              if (s[k] == ':')
                saw_colon_or_mem = 1;
              k++;
            } else if (k + 8 <= len && memcmp(s + k, "\"memory\"", 8) == 0) {
              saw_colon_or_mem = 1;
              k += 8;
            } else {
              ok_bar = 0;
              break;
            }
          }
          if (ok_bar && saw_colon_or_mem && k < len) {
            memcpy(out + w, repl, rlen);
            w += rlen;
            p = k + 1;
            changed = 1;
            continue;
          }
        }
      }
    }
    out[w++] = s[p++];
  }
  out[w] = '\0';

  if (!changed) {
    C_CDD_FREE(out);
    return CDD_C_SUCCESS;
  }
  if (is_msvc) {
    gctx->builtin_shim_mask |= GNU_SHIM_ASM_BARRIER;
  }
  rc = cdd_pool_string_safe(tree, out, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(out);
    return rc;
  }
  C_CDD_FREE(out);
  return replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                 w);
}

/*
 * @brief Lowers GCC inline assembly (`__asm__`, `__asm`, `asm`) idioms in a CST
 * tree (`memory` barrier, `pause`, `cpuid`, `rdtsc`, `bswap`) and guards
 * unrecognized blocks for MSVC/ISO C89.
 */
cdd_c_error_t gnu_standardize_asm_ctx(cdd_cst_tree_t *tree,
                                      struct gnu_standardizer_ctx_t *gctx) {
  size_t i;
  int is_msvc = 0;
  int is_iso_c89 = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!tree || !tree->base_tokens)
    return CDD_C_SUCCESS;
  if (gctx && gctx->config) {
    rc = gnu_is_msvc_target(gctx->config, &is_msvc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_is_strict_iso_c89(gctx->config, &is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    if (tok->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = gnu_rewrite_define_asm_barrier(tree, tok, is_msvc, gctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (tok->kind == CDD_TOKEN_IDENTIFIER &&
        ((tok->length == 3 && memcmp(tok->start, "asm", 3) == 0) ||
         (tok->length == 5 && memcmp(tok->start, "__asm", 5) == 0) ||
         (tok->length == 7 && memcmp(tok->start, "__asm__", 7) == 0))) {
      size_t lp = i + 1;
      size_t rp = 0;
      size_t commas[8];
      size_t nc = 0;
      int found = 0;
      while (lp < tree->base_tokens->size &&
             (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_KEYWORD_GOTO ||
              (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_IDENTIFIER &&
               ((tree->base_tokens->tokens[lp].length == 8 &&
                 memcmp(tree->base_tokens->tokens[lp].start, "volatile", 8) ==
                     0) ||
                (tree->base_tokens->tokens[lp].length == 12 &&
                 memcmp(tree->base_tokens->tokens[lp].start, "__volatile__",
                        12) == 0))))) {
        lp++;
      }
      if (lp >= tree->base_tokens->size ||
          tree->base_tokens->tokens[lp].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = gnu_parse_call_args(tree->base_tokens->tokens,
                               tree->base_tokens->size, lp, &rp, commas, &nc,
                               &found);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!found || rp <= lp + 1)
        continue;

      {
        char tmpl[256];
        int has_mem_clobber = 0;
        size_t colons[4];
        size_t num_colons = 0;
        size_t k;
        int d = 0;
        size_t end_tok = rp;
        tmpl[0] = '\0';

        if (tree->base_tokens->tokens[lp + 1].kind == CDD_TOKEN_STRING &&
            tree->base_tokens->tokens[lp + 1].length >= 2) {
          size_t sl = tree->base_tokens->tokens[lp + 1].length - 2;
          if (sl >= sizeof(tmpl))
            sl = sizeof(tmpl) - 1;
          memcpy(tmpl, tree->base_tokens->tokens[lp + 1].start + 1, sl);
          tmpl[sl] = '\0';
        }

        for (k = lp + 1; k < rp; k++) {
          cdd_token_t *tk = &tree->base_tokens->tokens[k];
          if (tk->kind == CDD_TOKEN_LPAREN)
            d++;
          else if (tk->kind == CDD_TOKEN_RPAREN && d > 0)
            d--;
          else if (d == 0 && tk->kind == CDD_TOKEN_COLON && num_colons < 4)
            colons[num_colons++] = k;
          if (tk->kind == CDD_TOKEN_STRING && tk->length == 8 &&
              memcmp(tk->start, "\"memory\"", 8) == 0) {
            has_mem_clobber = 1;
          }
        }

        if (tmpl[0] == '\0' && (has_mem_clobber || num_colons >= 1)) {
          if (is_msvc)
            gctx->builtin_shim_mask |= GNU_SHIM_ASM_BARRIER;
          rc = gnu_replace_token_range(
              tree, i, rp, is_msvc ? "_ReadWriteBarrier()" : "((void)0)");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
          continue;
        }
        if (strcmp(tmpl, "pause") == 0 || strcmp(tmpl, "rep; nop") == 0 ||
            strcmp(tmpl, "rep;nop") == 0 || strcmp(tmpl, "yield") == 0) {
          if (is_msvc)
            gctx->builtin_shim_mask |= GNU_SHIM_ASM_PAUSE;
          rc = gnu_replace_token_range(tree, i, rp,
                                       is_msvc ? "_mm_pause()" : "((void)0)");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
          continue;
        }
        if (strncmp(tmpl, "rdtsc", 5) == 0 && is_msvc) {
          char out0[64];
          char out1[64];
          char repl[320];
          out0[0] = '\0';
          out1[0] = '\0';
          if (num_colons >= 1) {
            size_t o_end = (num_colons >= 2) ? colons[1] : rp;
            size_t p_idx = 0;
            for (k = colons[0] + 1; k + 2 < o_end; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t close_p = k + 1;
                while (close_p < o_end &&
                       tree->base_tokens->tokens[close_p].kind !=
                           CDD_TOKEN_RPAREN)
                  close_p++;
                if (close_p > k + 1) {
                  if (p_idx == 0) {
                    rc = gnu_slice_text(tree->base_tokens->tokens, k + 1,
                                        close_p, out0, sizeof(out0));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else if (p_idx == 1) {
                    rc = gnu_slice_text(tree->base_tokens->tokens, k + 1,
                                        close_p, out1, sizeof(out1));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  p_idx++;
                  k = close_p;
                }
              }
            }
          }
          gctx->builtin_shim_mask |= GNU_SHIM_ASM_RDTSC;
          if (out0[0] != '\0' && out1[0] != '\0') {
            if (rp + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
              end_tok = rp + 1;
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ unsigned __int64 __cdd_tsc = __rdtsc(); (%s) = "
                "(unsigned int)__cdd_tsc; (%s) = (unsigned int)(__cdd_tsc >> "
                "32); }",
                out0, out1);
            rc = gnu_replace_token_range(tree, i, end_tok, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = gnu_replace_token_range(tree, i, rp, "__rdtsc()");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = end_tok;
          continue;
        }
        if (strstr(tmpl, "cpuid") != NULL && is_msvc) {
          char outs[4][64];
          char leaf[64];
          char repl[512];
          size_t oi = 0;
          memset(outs, 0, sizeof(outs));
          CDD_SNPRINTF(leaf, sizeof(leaf), "0");
          if (num_colons >= 1) {
            size_t o_end = (num_colons >= 2) ? colons[1] : rp;
            for (k = colons[0] + 1; k + 2 < o_end && oi < 4; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t cp = k + 1;
                while (cp < o_end &&
                       tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                  cp++;
                if (cp > k + 1) {
                  rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                      outs[oi++], sizeof(outs[0]));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  k = cp;
                }
              }
            }
          }
          if (num_colons >= 2) {
            size_t in_end = (num_colons >= 3) ? colons[2] : rp;
            for (k = colons[1] + 1; k + 2 < in_end; k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
                size_t cp = k + 1;
                while (cp < in_end &&
                       tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                  cp++;
                if (cp > k + 1) {
                  rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                      leaf, sizeof(leaf));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  break;
                }
              }
            }
          }
          gctx->builtin_shim_mask |= GNU_SHIM_ASM_CPUID;
          if (rp + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
            end_tok = rp + 1;
          if (oi == 4) {
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ int __cdd_cpui[4]; __cpuid(__cdd_cpui, (int)(%s)); (%s) = "
                "__cdd_cpui[0]; (%s) = __cdd_cpui[1]; (%s) = __cdd_cpui[2]; "
                "(%s) = __cdd_cpui[3]; }",
                leaf, outs[0], outs[1], outs[2], outs[3]);
          } else {
            CDD_SNPRINTF(
                repl, sizeof(repl),
                "{ int __cdd_cpui[4]; __cpuid(__cdd_cpui, (int)(%s)); }", leaf);
          }
          rc = gnu_replace_token_range(tree, i, end_tok, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = end_tok;
          continue;
        }
        if (strncmp(tmpl, "bswap", 5) == 0 && num_colons >= 1) {
          char op_var[64];
          int is_64 = (tmpl[5] == 'q');
          op_var[0] = '\0';
          for (k = colons[0] + 1; k + 2 < rp; k++) {
            if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LPAREN) {
              size_t cp = k + 1;
              while (cp < rp &&
                     tree->base_tokens->tokens[cp].kind != CDD_TOKEN_RPAREN)
                cp++;
              if (cp > k + 1) {
                rc = gnu_slice_text(tree->base_tokens->tokens, k + 1, cp,
                                    op_var, sizeof(op_var));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                break;
              }
            }
          }
          if (op_var[0] != '\0') {
            char repl[192];
            if (gctx) {
              gctx->builtin_shim_mask |=
                  is_64 ? GNU_SHIM_BSWAP64 : GNU_SHIM_BSWAP32;
            }
            CDD_SNPRINTF(repl, sizeof(repl), "(%s) = %s(%s)", op_var,
                         is_64 ? "__cdd_builtin_bswap64"
                               : "__cdd_builtin_bswap32",
                         op_var);
            rc = gnu_replace_token_range(tree, i, rp, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = rp;
            continue;
          }
        }

        /* Unrecognized inline assembly: guard on MSVC / strict ISO C89 */
        if (is_msvc || is_iso_c89) {
          char pre_buf[64];
          const char *p_pre = NULL;
          if (rp + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON)
            end_tok = rp + 1;
          CDD_SNPRINTF(pre_buf, sizeof(pre_buf), "\n%s\n%.*s",
                       is_msvc ? "#if !defined(_MSC_VER)"
                               : "#if defined(__GNUC__)",
                       (int)tok->length, (const char *)tok->start);
          rc = cdd_pool_string_safe(tree, pre_buf, &p_pre);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, tok->kind, p_pre,
                                       strlen(p_pre));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (end_tok == rp + 1) {
            rc = replace_token_with_text(tree,
                                         &tree->base_tokens->tokens[end_tok],
                                         CDD_TOKEN_SEMICOLON, ";\n#endif\n", 9);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[rp],
                                         CDD_TOKEN_RPAREN, ")\n#endif\n", 9);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = end_tok;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
