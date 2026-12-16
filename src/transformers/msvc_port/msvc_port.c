/**
 * @file msvc_port.c
 * @brief Implementation of MSVC port transformer.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "c_cdd/memory.h"
#include "c_cdd_export.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_builder.h"
#include "classes/parse/cdd_cst_factory.h"
#include "classes/parse/cdd_cst_mutate.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "classes/parse/cdd_cst_scope.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "c_cdd/safe_crt.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Counts top-level comma-separated arguments in a call starting at child
 * `lparen_idx` of `node`, and optionally records the first comma and closing
 * `)` indices.
 *
 * @param[in] node CST node owning call tokens.
 * @param[in] lparen_idx Index of `(` child in `node->children`.
 * @param[out] out_arity Number of call arguments (0, 1, 2, ...).
 * @param[out] out_comma0 Child index of first top-level comma (if arity >= 2).
 * @param[out] out_rparen Child index of matching `)`.
 * @param[out] out_ok Set to 1 if matching `)` was found in `node`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_inspect_call_arity(const cdd_cst_node_t *node,
                                             size_t lparen_idx, int *out_arity,
                                             size_t *out_comma0,
                                             size_t *out_rparen, int *out_ok) {
  size_t k;
  int depth = 0;
  int commas = 0;
  int non_empty = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_arity = 0;
  *out_comma0 = 0;
  *out_rparen = 0;
  *out_ok = 0;
  if (lparen_idx >= node->num_children ||
      node->children[lparen_idx].kind != CDD_CST_CHILD_TOKEN ||
      node->children[lparen_idx].val.token->kind != CDD_TOKEN_LPAREN) {
    return CDD_C_SUCCESS;
  }
  for (k = lparen_idx; k < node->num_children; k++) {
    if (node->children[k].kind != CDD_CST_CHILD_TOKEN) {
      non_empty = 1;
      continue;
    }
    {
      const cdd_token_t *tk = node->children[k].val.token;
      if (tk->kind == CDD_TOKEN_LPAREN) {
        depth++;
        if (depth > 1)
          non_empty = 1;
      } else if (tk->kind == CDD_TOKEN_RPAREN) {
        depth--;
        if (depth == 0) {
          *out_rparen = k;
          *out_arity = non_empty ? (commas + 1) : 0;
          *out_ok = 1;
          return CDD_C_SUCCESS;
        }
      } else {
        if (tk->length > 0)
          non_empty = 1;
        if (depth == 1 && tk->kind == CDD_TOKEN_COMMA) {
          if (commas == 0)
            *out_comma0 = k;
          commas++;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_inspect_call_arity`. */
#define msvc_inspect_call_arity(node, lparen_idx, out_arity, out_comma0,       \
                                out_rparen, out_ok)                            \
  CDD_STEP_CALL(0x30000 ^ __LINE__,                                            \
                msvc_inspect_call_arity((node), (lparen_idx), (out_arity),     \
                                        (out_comma0), (out_rparen), (out_ok)))
#endif

/**
 * @brief Matches `s[0..len)` against the 20 POSIX identifiers mapped to UCRT
 * `_<name>` equivalents under `raw_msvc`.
 *
 * @param[in] s Identifier character slice.
 * @param[in] len Slice length in bytes.
 * @param[out] out_idx Receives index `0..19` on match, or `-1` otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t msvc_match_raw_posix_sym(const char *s,
                                                         size_t len,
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_match_raw_posix_sym`. */
#define msvc_match_raw_posix_sym(s, len, out_idx)                              \
  CDD_STEP_CALL(0x30000 ^ __LINE__,                                            \
                msvc_match_raw_posix_sym((s), (len), (out_idx)))
#endif

/**
 * @brief Replaces POSIX identifiers with MSVC counterparts.
 *
 * @param[in,out] tree The CST tree.
 * @param[in,out] node The current node to process.
 * @param[in] config Optional transformation configuration.
 * @param[in] has_local_getmode Non-zero if TU defines a `static` `getmode`.
 * @param[in] has_var_hexdump Non-zero if TU defines a variable `hexdump`.
 * @param[in] has_var_s_addr Non-zero if TU defines a non-member `s_addr`.
 * @param[in] tu_macro_posix_mask Bitmask of POSIX names `#define`d in TU.
 * @param[in,out] prev_token Pointer to previous token seen in traversal.
 * @param[in,out] prev_prev_token Pointer to token before previous token.
 * @param[out] needs_basetsd Set to 1 if BaseTsd.h (SSIZE_T) is needed.
 * @param[out] needs_expect Set to 1 if __builtin_expect macro polyfill is
 * needed.
 * @return CDD_C_SUCCESS on success or error code.
 */
static cdd_c_error_t replace_msvc_identifiers(
    cdd_cst_tree_t *tree, cdd_cst_node_t *node,
    const cdd_transform_config_t *config, int has_local_getmode,
    int has_var_hexdump, int has_var_s_addr, uint32_t tu_macro_posix_mask,
    cdd_token_t **prev_token, cdd_token_t **prev_prev_token, int *needs_basetsd,
    int *needs_expect) {
  size_t i;
  int with_awm =
      (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0);
  int do_bsd_id =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT)) != 0);
  int is_watcom =
      (config && config->target_profile == CDD_TARGET_PROFILE_WATCOM);
  int raw_msvc = (!with_awm && !is_watcom);
  cdd_c_error_t rc = CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *t = node->children[i].val.token;
      if (t->kind == CDD_TOKEN_IDENTIFIER) {
        int should_skip = 0;
        int is_member_or_macro = 0;
        if (*prev_token) {
          enum cdd_token_kind_t pk = (*prev_token)->kind;
          if (pk == CDD_TOKEN_DOT || pk == CDD_TOKEN_ARROW ||
              pk == CDD_TOKEN_PREPROC_DEFINE) {
            is_member_or_macro = 1;
          }
          if (is_member_or_macro || pk == CDD_TOKEN_KEYWORD_STRUCT) {
            should_skip = 1;
          }
          /* skip variable declarations by heuristic: if previous is a type
             keyword, or previous is * and prev_prev is a type keyword */
          if (((pk >= CDD_TOKEN_KEYWORD_INT) &
               (pk <= CDD_TOKEN_KEYWORD__ACCUM)) |
              (pk == CDD_TOKEN_IDENTIFIER)) {
            should_skip = 1;
          }
          if (pk == CDD_TOKEN_STAR && *prev_prev_token) {
            enum cdd_token_kind_t ppk = (*prev_prev_token)->kind;
            if (((ppk >= CDD_TOKEN_KEYWORD_INT) &
                 (ppk <= CDD_TOKEN_KEYWORD__ACCUM)) |
                (ppk == CDD_TOKEN_IDENTIFIER) | (ppk == CDD_TOKEN_LPAREN)) {
              should_skip = 1;
            }
          }
        }

        if (with_awm && t->length == 5 && memcmp(t->start, "_sptr", 5) == 0) {
          cdd_token_t *sptr_tok = NULL;
          rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "__awm_sptr",
                                    &sptr_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          sptr_tok->leading_trivia = t->leading_trivia;
          sptr_tok->trailing_trivia = t->trailing_trivia;
          t->leading_trivia = NULL;
          t->trailing_trivia = NULL;
          rc = cdd_cst_replace_token_child(node, i, sptr_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          should_skip = 1;
        } else if (with_awm && !is_member_or_macro && t->length == 8 &&
                   memcmp(t->start, "flushall", 8) == 0) {
          cdd_token_t *fl_tok = NULL;
          rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                    "awm_user_flushall", &fl_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          fl_tok->leading_trivia = t->leading_trivia;
          fl_tok->trailing_trivia = t->trailing_trivia;
          t->leading_trivia = NULL;
          t->trailing_trivia = NULL;
          rc = cdd_cst_replace_token_child(node, i, fl_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          should_skip = 1;
        } else if (do_bsd_id && has_local_getmode && !is_member_or_macro &&
                   t->length == 7 && memcmp(t->start, "getmode", 7) == 0) {
          cdd_token_t *gm_tok = NULL;
          rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                    "__awm_tu_getmode", &gm_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          gm_tok->leading_trivia = t->leading_trivia;
          gm_tok->trailing_trivia = t->trailing_trivia;
          t->leading_trivia = NULL;
          t->trailing_trivia = NULL;
          rc = cdd_cst_replace_token_child(node, i, gm_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          should_skip = 1;
        } else if (with_awm && has_var_hexdump && !is_member_or_macro &&
                   t->length == 7 && memcmp(t->start, "hexdump", 7) == 0) {
          cdd_token_t *hd_tok = NULL;
          rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                    "__awm_tu_hexdump", &hd_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          hd_tok->leading_trivia = t->leading_trivia;
          hd_tok->trailing_trivia = t->trailing_trivia;
          t->leading_trivia = NULL;
          t->trailing_trivia = NULL;
          rc = cdd_cst_replace_token_child(node, i, hd_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          should_skip = 1;
        } else if (with_awm && has_var_s_addr && !is_member_or_macro &&
                   t->length == 6 && memcmp(t->start, "s_addr", 6) == 0) {
          cdd_token_t *sa_tok = NULL;
          rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                    "__awm_tu_s_addr", &sa_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          sa_tok->leading_trivia = t->leading_trivia;
          sa_tok->trailing_trivia = t->trailing_trivia;
          t->leading_trivia = NULL;
          t->trailing_trivia = NULL;
          rc = cdd_cst_replace_token_child(node, i, sa_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          should_skip = 1;
        }

        /* 2-arg `open(path, flags_with_O_CREAT)` -> `open(path, flags, 0666)`
         */
        if (with_awm && !is_member_or_macro &&
            ((t->length == 4 && memcmp(t->start, "open", 4) == 0) ||
             (t->length == 10 && memcmp(t->start, "posix_open", 10) == 0))) {
          int o_arity = 0;
          size_t o_c0 = 0;
          size_t o_rp = 0;
          int o_ok = 0;
          rc = msvc_inspect_call_arity(node, i + 1, &o_arity, &o_c0, &o_rp,
                                       &o_ok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (o_ok && o_arity == 2) {
            size_t fk;
            int has_ocreat = 0;
            for (fk = o_c0 + 1; fk < o_rp; fk++) {
              if (node->children[fk].kind == CDD_CST_CHILD_TOKEN) {
                const cdd_token_t *ftk = node->children[fk].val.token;
                if ((ftk->length == 7 &&
                     memcmp(ftk->start, "O_CREAT", 7) == 0) ||
                    (ftk->length == 8 &&
                     memcmp(ftk->start, "_O_CREAT", 8) == 0)) {
                  has_ocreat = 1;
                  break;
                }
              }
            }
            if (has_ocreat) {
              cdd_token_t *old_rp = node->children[o_rp].val.token;
              cdd_token_t *new_rp = NULL;
              rc = cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ", 0666)",
                                        &new_rp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              new_rp->leading_trivia = old_rp->leading_trivia;
              new_rp->trailing_trivia = old_rp->trailing_trivia;
              old_rp->leading_trivia = NULL;
              old_rp->trailing_trivia = NULL;
              rc = cdd_cst_replace_token_child(node, o_rp, new_rp);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }

        if (!should_skip && raw_msvc && tu_macro_posix_mask != 0) {
          int pidx = -1;
          rc = msvc_match_raw_posix_sym((const char *)t->start, t->length,
                                        &pidx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pidx >= 0 &&
              (tu_macro_posix_mask & ((uint32_t)1u << (unsigned int)pidx)) != 0)
            should_skip = 1;
        }

        if (!should_skip) {
          cdd_token_t *new_tok = NULL;
          if (raw_msvc && t->length == 10 &&
              memcmp(t->start, "strcasecmp", 10) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_stricmp",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 11 &&
                     memcmp(t->start, "strncasecmp", 11) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_strnicmp",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "strdup", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_strdup",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (t->length == 7 && memcmp(t->start, "ssize_t", 7) == 0) {
            if (raw_msvc) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "SSIZE_T",
                                        &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              *needs_basetsd = 1;
            }
          } else if (t->length == 16 &&
                     memcmp(t->start, "__builtin_expect", 16) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                      "cdd_builtin_expect", &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            *needs_expect = 1;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "off_t", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_off_t",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "pid_t", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "int",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "mode_t", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "int",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 4 &&
                     memcmp(t->start, "open", 4) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_open",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "close", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_close",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 4 &&
                     memcmp(t->start, "read", 4) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_read",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "write", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_write",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "fileno", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_fileno",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "unlink", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_unlink",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "mkdir", 5) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_mkdir",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 2) {
              size_t wk;
              for (wk = comma0; wk < rp; wk++) {
                if (node->children[wk].kind == CDD_CST_CHILD_TOKEN) {
                  cdd_token_t *wt = NULL;
                  rc = cdd_cst_create_token(tree, CDD_TOKEN_OTHER, "", &wt);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = cdd_cst_replace_token_child(node, wk, wt);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
            }
          } else if (t->length == 7 && memcmp(t->start, "setmode", 7) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 1) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                        "bsd_setmode", &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else if (ok_a && arity == 2 && raw_msvc) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_setmode",
                                        &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (!has_local_getmode && t->length == 7 &&
                     memcmp(t->start, "getmode", 7) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 2) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                        "bsd_getmode", &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "rmdir", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_rmdir",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "getcwd", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_getcwd",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 8 &&
                     memcmp(t->start, "snprintf", 8) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_snprintf",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 8 &&
                     memcmp(t->start, "strtok_r", 8) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "strtok_s",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "isnan", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_isnan",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (new_tok) {
            new_tok->leading_trivia = t->leading_trivia;
            new_tok->trailing_trivia = t->trailing_trivia;
            t->leading_trivia = NULL;
            t->trailing_trivia = NULL;
            rc = cdd_cst_replace_token_child(node, i, new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      *prev_prev_token = *prev_token;
      *prev_token = t;
    } else {
      rc = replace_msvc_identifiers(
          tree, node->children[i].val.node, config, has_local_getmode,
          has_var_hexdump, has_var_s_addr, tu_macro_posix_mask, prev_token,
          prev_prev_token, needs_basetsd, needs_expect);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is a BSD `sockaddr` length member (`sa_len`,
 * `sin_len`, `sin6_len`, `ss_len`, `sun_len`).
 *
 * @param[in] tok Identifier token following `.` or `->`.
 * @param[out] out_is_sa_len Set to 1 if BSD sockaddr length field.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_bsd_sa_len_field(const cdd_token_t *tok,
                                              int *out_is_sa_len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_sa_len = 0;
  if ((tok->length == 6 && memcmp(tok->start, "sa_len", 6) == 0) ||
      (tok->length == 7 && memcmp(tok->start, "sin_len", 7) == 0) ||
      (tok->length == 8 && memcmp(tok->start, "sin6_len", 8) == 0) ||
      (tok->length == 6 && memcmp(tok->start, "ss_len", 6) == 0) ||
      (tok->length == 7 && memcmp(tok->start, "sun_len", 7) == 0)) {
    *out_is_sa_len = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inclusive token range and linkage metadata of a top-level C function
 * definition.
 */
struct msvc_fn_range_t {
  size_t start_tok;   /**< Inclusive start token index of function header */
  size_t body_lb_tok; /**< Token index of opening `{` of function body */
  size_t end_tok;     /**< Inclusive end token index of closing brace */
  int is_static;      /**< 1 if TU-local `static` function definition */
  char name[64];      /**< Function identifier (empty if >= 64 chars) */
};

/**
 * @brief Pointer-tainted local, parameter, or file-scope `long` variable entry
 * scoped by `(fn_id, blk_start, blk_end)`.
 */
struct msvc_tainted_var_t {
  char name[64];    /**< Variable or parameter identifier */
  size_t fn_id;     /**< 1-based enclosing function ID, or 0 for file scope */
  size_t blk_start; /**< Inclusive start token index of declaring scope */
  size_t blk_end;   /**< Inclusive end token index of declaring scope */
  int is_ptr_slot;  /**< 1 for `long *` pointer-slot cursor, 0 for `long` */
};

/**
 * @brief Simultaneously widened `[unsigned] long *` parameter of a TU-local
 * `static` function (applied to forward `static` prototypes as well).
 */
struct msvc_static_ptr_param_t {
  char fn_name[64]; /**< TU-local `static` function identifier */
  size_t param_idx; /**< 0-based parameter index widened to `[u]intptr_t *` */
  int is_unsigned;  /**< 1 for `uintptr_t *`, 0 for `intptr_t *` */
};

/**
 * @brief Preprocessor-conditional-aware brace depth state (`#if`/`#else`
 * balanced).
 */
struct msvc_pp_bd_t {
  int bd;        /**< Active `{ ... }` nesting depth */
  int stack[32]; /**< Saved `bd` at `#if` / `#ifdef` / `#ifndef` entry */
  size_t sp;     /**< Active preprocessor conditional nesting depth */
};

/**
 * @brief Resolved declaring lexical scope and `long` type metadata of a C
 * variable reference or declaration.
 */
struct msvc_var_scope_t {
  int found_scope;      /**< 1 if resolved to valid scope, 0 if unindexed */
  int has_decl;         /**< 1 if an explicit declaration was located in TU */
  size_t fn_id;         /**< 1-based function ID, or 0 for file scope */
  size_t blk_start;     /**< Inclusive start token of declaring scope */
  size_t blk_end;       /**< Inclusive end token of declaring scope */
  int is_single_long;   /**< 1 if declared single `long` (not `long long`) */
  int is_unsigned_long; /**< 1 if declared `unsigned long` */
  int is_ptr_slot;      /**< 1 if declared `[unsigned] long *var` */
  int is_param;         /**< 1 if function parameter declaration */
};

/**
 * @brief Pointer-tainted `struct` or `union` member entry.
 */
struct msvc_tainted_fld_t {
  char name[48];   /**< Struct or union member identifier */
  int is_ptr_slot; /**< 1 for `long *` member, 0 for scalar `long` member */
};

/**
 * @brief Toybox `GLOBALS(...)` member metadata entry.
 */
struct msvc_tt_field_t {
  char name[48];     /**< Field identifier inside `GLOBALS(...)` */
  int is_ptr;        /**< 1 if pointer or array field */
  int is_size_t;     /**< 1 if declared `size_t` */
  int is_iptr_or_sz; /**< 1 if 64-bit pointer/size integer on LLP64 */
};

/**
 * @brief Checks if `tok` is a valid C identifier token (including C++ keywords
 * such as `new` or `delete` used as identifiers in C code).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_id Set to 1 if C identifier token.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_c_ident_tok(const cdd_token_t *tok,
                                         int *out_is_id) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_id = (tok->kind == CDD_TOKEN_IDENTIFIER ||
                (tok->kind >= CDD_TOKEN_KEYWORD_CLASS &&
                 tok->kind <= CDD_TOKEN_KEYWORD_NOEXCEPT))
                   ? 1
                   : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_c_ident_tok`. */
#define msvc_is_c_ident_tok(tok, out_is_id)                                    \
  CDD_STEP_CALL(0x30000 ^ __LINE__, msvc_is_c_ident_tok((tok), (out_is_id)))
#endif

/**
 * @brief Advances preprocessor-balanced brace depth state `st` across token
 * `tk`, saving brace depth on `#if*` and restoring on `#elif`/`#else`.
 *
 * @param[in,out] st Preprocessor-aware brace depth tracker.
 * @param[in] tk Current token.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_pp_brace_step(struct msvc_pp_bd_t *st,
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_pp_brace_step`. */
#define msvc_pp_brace_step(st, tk)                                             \
  CDD_STEP_CALL(0x30000 ^ __LINE__, msvc_pp_brace_step((st), (tk)))
#endif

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
  CDD_STEP_CALL(0x30000 ^ __LINE__,                                            \
                msvc_classify_long_neighbor((tok), (out_cls)))
#endif

/**
 * @brief Parses the full ISO C `long` type-specifier span containing
 * `toks[idx]`
 * (`unsigned long`, `long unsigned`, `signed long`, `long signed`, `long int`,
 * `unsigned long int`, `long`, etc.) and detects `long long` / `unsigned long
 * long` across comments, newlines, wiped tokens, and qualifiers.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of tokens in `toks`.
 * @param[in] idx Index of a `"long"` token (`idx < total`).
 * @param[out] out_spec_s Inclusive start index of replaceable `long`
 * specifiers.
 * @param[out] out_spec_e Inclusive end index of replaceable `long` specifiers.
 * @param[out] out_is_unsigned Set to 1 if `unsigned` is part of the specifiers.
 * @param[out] out_is_ll Set to 1 if 64-bit `long long` (`>= 2` `long` tokens).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_long_type_span(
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `toks[idx]` (`long`) is part of `long long` / `unsigned long
 * long` (including across comments, newlines, wiped tokens, and qualifiers).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of tokens in `toks`.
 * @param[in] idx Index of `long` token.
 * @param[out] out_is_ll Set to 1 if part of `long long`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_long_long_tok(const cdd_token_t *toks,
                                                      size_t total, size_t idx,
                                                      int *out_is_ll) {
  size_t s = 0;
  size_t e = 0;
  int is_u = 0;
  return msvc_parse_long_type_span(toks, total, idx, &s, &e, &is_u, out_is_ll);
}

/**
 * @brief Resolves the 1-based function ID enclosing `tok_idx`, or 0 at file
 * scope.
 *
 * @param[in] fn_ranges Recorded top-level function ranges.
 * @param[in] num_fns Number of recorded function ranges.
 * @param[in] tok_idx Target base token index.
 * @param[out] out_fn_id Receives 1-based function ID, or 0 if file-scope.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_get_fn_id_at(const struct msvc_fn_range_t *fn_ranges,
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_get_fn_id_at`. */
#define msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, out_fn_id)              \
  CDD_STEP_CALL(0x30000 ^ __LINE__, msvc_get_fn_id_at((fn_ranges), (num_fns),  \
                                                      (tok_idx), (out_fn_id)))
#endif

/**
 * @brief Checks if `tok` exactly matches any literal string in `words[0..cnt)`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] words Array of C strings to compare against.
 * @param[in] cnt Number of entries in `words`.
 * @param[out] out_match Set to 1 if matched, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_tok_in_words(const cdd_token_t *tok,
                                       const char *const *words, size_t cnt,
                                       int *out_match) {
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_tok_in_words`. */
#define msvc_tok_in_words(tok, words, cnt, out_match)                          \
  CDD_STEP_CALL(0x30000 ^ __LINE__,                                            \
                msvc_tok_in_words((tok), (words), (cnt), (out_match)))
#endif

/**
 * @brief Ensures a dynamically grown heap vector has capacity for at least one
 * more element (`count + 1`), doubling capacity geometrically from 8.
 *
 * @param[in,out] io_buf Pointer to the heap buffer pointer (may point to NULL).
 * @param[in] count Current active element count.
 * @param[in,out] io_cap Current allocated element capacity.
 * @param[in] elem_sz Size of each element in bytes.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY / fault-injected error.
 */
static NO_DISCARD cdd_c_error_t msvc_vec_ensure_cap(void **io_buf, size_t count,
                                                    size_t *io_cap,
                                                    size_t elem_sz) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Records a pointer-tainted variable in `*io_vars` (deduplicated by
 * `(name, fn_id, blk_start, blk_end, is_ptr_slot)`).
 *
 * @param[in,out] io_vars Dynamically grown tainted variable table pointer.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] vt Identifier token of tainted variable.
 * @param[in] fn_id 1-based enclosing function ID (or 0 for file scope).
 * @param[in] blk_start Inclusive start token index of declaring scope.
 * @param[in] blk_end Inclusive end token index of declaring scope.
 * @param[in] is_ptr_slot 1 if `long *` pointer-slot variable, 0 if `long`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_add_tainted_var(struct msvc_tainted_var_t **io_vars, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *vt, size_t fn_id,
                     size_t blk_start, size_t blk_end, int is_ptr_slot) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_tainted_var_t *tainted_vars = *io_vars;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < *io_count; k++) {
    if (tainted_vars[k].fn_id == fn_id &&
        tainted_vars[k].blk_start == blk_start &&
        tainted_vars[k].is_ptr_slot == is_ptr_slot &&
        strlen(tainted_vars[k].name) == vt->length &&
        memcmp(tainted_vars[k].name, vt->start, vt->length) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  rc = msvc_vec_ensure_cap((void **)io_vars, *io_count, io_cap,
                           sizeof(**io_vars));
  if (rc != CDD_C_SUCCESS)
    return rc;
  tainted_vars = *io_vars;
  memcpy(tainted_vars[*io_count].name, vt->start, vt->length);
  tainted_vars[*io_count].name[vt->length] = '\0';
  tainted_vars[*io_count].fn_id = fn_id;
  tainted_vars[*io_count].blk_start = blk_start;
  tainted_vars[*io_count].blk_end = blk_end;
  tainted_vars[*io_count].is_ptr_slot = is_ptr_slot;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Records a simultaneously widened `[unsigned] long *` parameter on a
 * TU-local `static` function so forward `static` prototypes are also widened.
 *
 * @param[in,out] io_list Dynamically grown static parameter table pointer.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] fn_name Null-terminated TU-local `static` function name.
 * @param[in] param_idx 0-based parameter index.
 * @param[in] is_unsigned 1 for `uintptr_t *`, 0 for `intptr_t *`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_add_static_ptr_param(
    struct msvc_static_ptr_param_t **io_list, size_t *io_count, size_t *io_cap,
    const char *fn_name, size_t param_idx, int is_unsigned) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_static_ptr_param_t *arr = *io_list;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < *io_count; k++) {
    if (arr[k].param_idx == param_idx && strcmp(arr[k].fn_name, fn_name) == 0)
      return CDD_C_SUCCESS;
  }
  rc = msvc_vec_ensure_cap((void **)io_list, *io_count, io_cap,
                           sizeof(**io_list));
  if (rc != CDD_C_SUCCESS)
    return rc;
  arr = *io_list;
  CDD_SNPRINTF(arr[*io_count].fn_name, sizeof(arr[*io_count].fn_name), "%s",
               fn_name);
  arr[*io_count].param_idx = param_idx;
  arr[*io_count].is_unsigned = is_unsigned;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Records a pointer-tainted `struct` or `union` member in `*io_flds`.
 *
 * @param[in,out] io_flds Dynamically grown tainted struct field table pointer.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] ft Member identifier token.
 * @param[in] is_ptr_slot 1 if `long *` member, 0 if scalar `long` member.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_add_tainted_fld(struct msvc_tainted_fld_t **io_flds, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *ft, int is_ptr_slot) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_tainted_fld_t *tainted_flds = *io_flds;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (ft->length >= 48)
    return CDD_C_SUCCESS;
  for (k = 0; k < *io_count; k++) {
    if (tainted_flds[k].is_ptr_slot == is_ptr_slot &&
        strlen(tainted_flds[k].name) == ft->length &&
        memcmp(tainted_flds[k].name, ft->start, ft->length) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  rc = msvc_vec_ensure_cap((void **)io_flds, *io_count, io_cap,
                           sizeof(**io_flds));
  if (rc != CDD_C_SUCCESS)
    return rc;
  tainted_flds = *io_flds;
  memcpy(tainted_flds[*io_count].name, ft->start, ft->length);
  tainted_flds[*io_count].name[ft->length] = '\0';
  tainted_flds[*io_count].is_ptr_slot = is_ptr_slot;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates the exact start token index of the postfix `<lhs>` expression
 * immediately preceding `.` or `->` at `dot_idx`, never crossing control-flow
 * conditions (`if (...) p->close(p)`) or unary prefix casts (`(void)o->close`).
 *
 * @param[in] toks Base token array.
 * @param[in] dot_idx Index of `.` or `->` token (`dot_idx > 0`).
 * @param[out] out_ls Start token index of `<lhs>` (or `dot_idx` if none).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_find_member_lhs_start(const cdd_token_t *toks,
                                                size_t dot_idx,
                                                size_t *out_ls) {
  static const char *const k_non_callees[] = {"while", "for", "switch",
                                              "sizeof"};
  size_t ls = dot_idx;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (ls > 0) {
    enum cdd_token_kind_t cur_k = toks[ls].kind;
    const cdd_token_t *pt = &toks[ls - 1];
    enum cdd_token_kind_t pk = pt->kind;
    int cur_is_id = 0;
    int prev_is_id = 0;

    rc = msvc_is_c_ident_tok(&toks[ls], &cur_is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur_is_id) {
      if (pk == CDD_TOKEN_DOT || pk == CDD_TOKEN_ARROW) {
        ls--;
        continue;
      }
      break;
    }

    rc = msvc_is_c_ident_tok(pt, &prev_is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (cur_k == CDD_TOKEN_LPAREN) {
      int is_kw = 0;
      if (prev_is_id) {
        rc = msvc_tok_in_words(pt, k_non_callees,
                               sizeof(k_non_callees) / sizeof(k_non_callees[0]),
                               &is_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_kw) {
          ls--;
          continue;
        }
      }
      break;
    }

    if (prev_is_id) {
      ls--;
    } else if (pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_RBRACKET) {
      enum cdd_token_kind_t close_k = pk;
      enum cdd_token_kind_t open_k =
          (pk == CDD_TOKEN_RPAREN) ? CDD_TOKEN_LPAREN : CDD_TOKEN_LBRACKET;
      int d = 1;
      size_t scan = ls - 1;
      while (scan > 0 && d > 0) {
        scan--;
        if (toks[scan].kind == close_k)
          d++;
        else if (toks[scan].kind == open_k)
          d--;
      }
      if (d != 0)
        break;
      ls = scan;
    } else {
      break;
    }
  }
  *out_ls = ls;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` (`restrict` or `__restrict`) is passed as a bare
 * identifier argument inside a function-like macro invocation
 * `IDENT(restrict)`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Token index of `restrict` or `__restrict`.
 * @param[out] out_is_arg Set to 1 if bare macro identifier argument.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_macro_ident_arg(const cdd_token_t *toks,
                                             size_t total, size_t idx,
                                             int *out_is_arg) {
  static const char *const k_non_mac[] = {"sizeof", "_Alignof", "alignof"};
  size_t scan;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_arg = 0;
  if (idx < 2 || idx + 1 >= total)
    return CDD_C_SUCCESS;
  if (!(toks[idx - 1].kind == CDD_TOKEN_LPAREN ||
        toks[idx - 1].kind == CDD_TOKEN_COMMA))
    return CDD_C_SUCCESS;
  if (!(toks[idx + 1].kind == CDD_TOKEN_RPAREN ||
        toks[idx + 1].kind == CDD_TOKEN_COMMA))
    return CDD_C_SUCCESS;

  scan = idx - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_LPAREN) {
      if (pd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER) {
          int is_op_kw = 0;
          rc = msvc_tok_in_words(&toks[scan - 1], k_non_mac,
                                 sizeof(k_non_mac) / sizeof(k_non_mac[0]),
                                 &is_op_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_op_kw)
            *out_is_arg = 1;
        }
        return CDD_C_SUCCESS;
      }
      pd--;
    } else if (sk == CDD_TOKEN_RPAREN) {
      pd++;
    } else if (pd == 0 && (sk == CDD_TOKEN_SEMICOLON ||
                           sk == CDD_TOKEN_LBRACE || sk == CDD_TOKEN_RBRACE)) {
      return CDD_C_SUCCESS;
    }
    if (scan == 0)
      break;
    scan--;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Protects `restrict` inside token-pasting macro calls `IDENT(restrict)`
 * (and repairs `IDENT(__restrict)` / `IDENT()` from earlier lowering passes)
 * while lowering qualifier `restrict` -> `__restrict` (MSVC) or `""` (ISO C89).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
msvc_port_handle_restrict(cdd_cst_tree_t *tree,
                          const cdd_transform_config_t *config) {
  int is_msvc_t = 0;
  int is_c89_t = 0;
  char paste_mac[48];
  size_t i;
  cdd_c_error_t rc;

  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  paste_mac[0] = '\0';
  if (config) {
    if (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
        config->msvc_ver > 0) {
      is_msvc_t = 1;
    } else if (config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
               config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
               config->target_c89) {
      is_c89_t = 1;
    }
  }

  /* Detect `#define <MAC>(x) ... ## ...` paired with `*_restrict` so if an
     earlier C89 pass stripped `restrict` inside `<MAC>(restrict)` -> `<MAC>()`,
     it is cleanly restored. */
  {
    int has_restrict_sym = 0;
    for (i = 0; i < tree->base_tokens->size; i++) {
      const cdd_token_t *pt = &tree->base_tokens->tokens[i];
      if (pt->kind == CDD_TOKEN_PREPROC_DEFINE && pt->length < 256) {
        char db[260];
        memcpy(db, pt->start, pt->length);
        db[pt->length] = '\0';
        if (strstr(db, "_restrict") != NULL) {
          has_restrict_sym = 1;
        }
        if (strstr(db, "##") != NULL) {
          size_t k = 1;
          size_t ns;
          while (db[k] == ' ' || db[k] == '\t')
            k++;
          k += 6;
          while (db[k] == ' ' || db[k] == '\t')
            k++;
          ns = k;
          while (isalnum((unsigned char)db[k]) || db[k] == '_')
            k++;
          if (db[k] == '(' && (k - ns) < sizeof(paste_mac)) {
            memcpy(paste_mac, db + ns, k - ns);
            paste_mac[k - ns] = '\0';
          }
        }
      }
    }
    if (!has_restrict_sym)
      paste_mac[0] = '\0';
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    if (t->length == 8 && memcmp(t->start, "restrict", 8) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__restrict", 10);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (is_c89_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_arg) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "restrict",
                                     8);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (is_c89_t) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (t->length == 12 && memcmp(t->start, "__restrict__", 12) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__restrict", 10);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (is_c89_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (paste_mac[0] != '\0' && t->length == strlen(paste_mac) &&
               memcmp(t->start, paste_mac, t->length) == 0 &&
               i + 2 < tree->base_tokens->size &&
               tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
               tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_RPAREN) {
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                   CDD_TOKEN_RPAREN, "restrict)", 9);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` names a CRT routine that Safe CRT lowers using an
 * auxiliary scratch-buffer `{ ... }` compound block (`strerror`, `strtok`,
 * `getenv`, etc.).
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_match Set to 1 if block-wrapping Safe CRT target.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_block_safe_crt_fn(const cdd_token_t *tok,
                                               int *out_match) {
  static const char *const k_sc_fns[] = {
      "strerror", "_strerror", "_wcserror", "__wcserror", "strtok",  "wcstok",
      "_mbstok",  "_ecvt",     "_fcvt",     "getenv",     "_wgetenv"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  return msvc_tok_in_words(tok, k_sc_fns,
                           sizeof(k_sc_fns) / sizeof(k_sc_fns[0]), out_match);
}

/**
 * @brief Wraps unbraced `if`/`else`/`while`/`for`/`do` single-statement
 * branches containing block-wrapped Safe CRT calls (`strerror`, etc.) in
 * `{ ... }` without a trailing `;` after `}`, preventing MSVC `C2181: illegal
 * else without matching if`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[out] out_braced Set to 1 if any unbraced branch was wrapped.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_brace_unbraced_safe_crt_branches(cdd_cst_tree_t *tree,
                                                           int *out_braced) {
  static const char *const k_cond_kws[] = {"while", "for"};
  static const char *const k_ctrl_kws[] = {"for", "while", "switch", "do"};
  size_t i;
  size_t total;
  cdd_token_t *toks;
  cdd_c_error_t rc;

  *out_braced = 0;
  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  for (i = 0; i < total; i++) {
    const cdd_token_t *t = &toks[i];
    int is_cond_hdr = 0;
    int is_bare_hdr = 0;
    size_t hdr_tok = 0;
    size_t check_s = 0;
    size_t body_s = 0;

    if (t->kind == CDD_TOKEN_KEYWORD_IF) {
      is_cond_hdr = 1;
    } else if (t->kind == CDD_TOKEN_KEYWORD_ELSE) {
      is_bare_hdr = 1;
    } else if (t->kind == CDD_TOKEN_IDENTIFIER) {
      rc = msvc_tok_in_words(t, k_cond_kws, 2, &is_cond_hdr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_cond_hdr && t->length == 2 && memcmp(t->start, "do", 2) == 0)
        is_bare_hdr = 1;
    }

    if (is_cond_hdr && i + 1 < total && toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rp = i + 2;
      int pd = 1;
      while (rp < total) {
        if (toks[rp].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (toks[rp].kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0)
            break;
        }
        rp++;
      }
      if (pd == 0 && rp + 1 < total) {
        hdr_tok = rp;
        check_s = i + 1;
        body_s = rp + 1;
      }
    } else if (is_bare_hdr && i + 1 < total) {
      hdr_tok = i;
      check_s = i + 1;
      body_s = i + 1;
    }

    if (body_s > 0) {
      const cdd_token_t *bt = &toks[body_s];
      int is_nested_ctrl = 0;
      if (bt->kind == CDD_TOKEN_IDENTIFIER) {
        rc = msvc_tok_in_words(bt, k_ctrl_kws, 4, &is_nested_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!is_nested_ctrl && bt->kind != CDD_TOKEN_LBRACE &&
          bt->kind != CDD_TOKEN_SEMICOLON && bt->kind != CDD_TOKEN_RBRACE &&
          bt->kind != CDD_TOKEN_KEYWORD_IF &&
          bt->kind != CDD_TOKEN_KEYWORD_ELSE &&
          !(bt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
            bt->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
        size_t k = body_s;
        size_t semi_idx = 0;
        int spd = 0;
        int found_semi = 0;
        while (k < total) {
          enum cdd_token_kind_t kk = toks[k].kind;
          if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
            spd++;
          } else if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
            if (spd == 0)
              break;
            spd--;
          } else if (kk == CDD_TOKEN_LBRACE || kk == CDD_TOKEN_RBRACE ||
                     (kk >= CDD_TOKEN_PREPROC_INCLUDE &&
                      kk <= CDD_TOKEN_PREPROC_PRAGMA)) {
            break;
          } else if (spd == 0 && kk == CDD_TOKEN_SEMICOLON) {
            semi_idx = k;
            found_semi = 1;
            break;
          }
          k++;
        }
        if (found_semi) {
          size_t m;
          int has_sc = 0;
          for (m = check_s; m < semi_idx; m++) {
            if (toks[m + 1].kind == CDD_TOKEN_LPAREN &&
                toks[m - 1].kind != CDD_TOKEN_DOT &&
                toks[m - 1].kind != CDD_TOKEN_ARROW) {
              rc = msvc_is_block_safe_crt_fn(&toks[m], &has_sc);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (has_sc)
                break;
            }
          }
          if (has_sc) {
            char hbuf[48];
            char sbuf_b[32];
            const char *ph = NULL;
            const char *ps = NULL;
            CDD_SNPRINTF(hbuf, sizeof(hbuf), "%.*s {",
                         (int)toks[hdr_tok].length,
                         (const char *)toks[hdr_tok].start);
            CDD_SNPRINTF(sbuf_b, sizeof(sbuf_b), "%.*s }",
                         (int)toks[semi_idx].length,
                         (const char *)toks[semi_idx].start);
            rc = cdd_pool_string_safe(tree, hbuf, &ph);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &toks[hdr_tok],
                                         toks[hdr_tok].kind, ph, strlen(ph));
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_pool_string_safe(tree, sbuf_b, &ps);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &toks[semi_idx],
                                         toks[semi_idx].kind, ps, strlen(ps));
            if (rc != CDD_C_SUCCESS)
              return rc;
            *out_braced = 1;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a standard C basic type or qualifier keyword.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_kw Set to 1 if C type/qualifier keyword (`int`, `void`,
 * `char`, `short`, `long`, `float`, `double`, `signed`, `unsigned`, `_Bool`,
 * `bool`, `const`, `volatile`).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_c_type_kw(const cdd_token_t *tok, int *out_is_kw) {
  static const char *const k_ty_kws[] = {
      "void",   "char",     "short", "int",  "long",  "float",   "double",
      "signed", "unsigned", "_Bool", "bool", "const", "volatile"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Determines whether `toks[idx]` is a C declaration of that identifier
 * (enumerator, variable, field, parameter, function, or typedef) rather than a
 * value/call reference or type-specifier usage.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Index of candidate identifier token.
 * @param[in] in_enum_body Non-zero when inside `enum { ... }`.
 * @param[in] enum_bd Brace depth immediately outside `enum`.
 * @param[in] top_bd Current brace depth.
 * @param[in] top_pd Current paren depth.
 * @param[in] in_decl_stmt Non-zero if current statement started with a type
 * declaration.
 * @param[out] out_is_decl Set to 1 if `toks[idx]` declares that identifier.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_user_c_decl(const cdd_token_t *toks, size_t total,
                                         size_t idx, int in_enum_body,
                                         int enum_bd, int top_bd, int top_pd,
                                         int in_decl_stmt, int *out_is_decl) {
  static const char *const k_agg_kws[] = {"enum", "union"};
  static const char *const k_cvr_kws[] = {"const", "volatile", "restrict",
                                          "__restrict"};
  static const char *const k_non_ty_kws[] = {"sizeof",  "case",   "do",
                                             "while",   "for",    "switch",
                                             "typedef", "extern", "static"};
  static const char *const k_decl_pfx[] = {"union",  "enum",   "const",
                                           "static", "extern", "typedef"};
  enum cdd_token_kind_t nk;
  size_t p;
  int saw_star = 0;
  int is_ty_kw = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  if (idx == 0 || idx + 1 >= total)
    return CDD_C_SUCCESS;
  if (toks[idx - 1].kind == CDD_TOKEN_DOT ||
      toks[idx - 1].kind == CDD_TOKEN_ARROW) {
    return CDD_C_SUCCESS;
  }

  /* 1. Enumerator inside `enum { A = 1, B, ... }` */
  if (in_enum_body && top_bd == enum_bd + 1) {
    if (top_pd == 0 && (toks[idx - 1].kind == CDD_TOKEN_LBRACE ||
                        toks[idx - 1].kind == CDD_TOKEN_COMMA)) {
      *out_is_decl = 1;
    }
    return CDD_C_SUCCESS;
  }

  /* 2. Tag declaration/reference `enum IDENT` / `struct IDENT` / `union IDENT`
   */
  {
    int is_agg = (toks[idx - 1].kind == CDD_TOKEN_KEYWORD_STRUCT);
    if (!is_agg) {
      rc = msvc_tok_in_words(&toks[idx - 1], k_agg_kws, 2, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_agg) {
      *out_is_decl = 1;
      return CDD_C_SUCCESS;
    }
  }

  /* 3. Lookahead: a declared identifier must be followed by `;`, `=`, `,`, `[`,
        `)`, `(`, or `:` (never by `*` or another declarator name). */
  nk = toks[idx + 1].kind;
  if (!(nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_ASSIGN ||
        nk == CDD_TOKEN_COMMA || nk == CDD_TOKEN_LBRACKET ||
        nk == CDD_TOKEN_RPAREN || nk == CDD_TOKEN_LPAREN ||
        nk == CDD_TOKEN_COLON)) {
    return CDD_C_SUCCESS;
  }

  /* Walk backwards across pointer `*` and cvr qualifiers (and `(*IDENT)`). */
  p = idx;
  if (nk == CDD_TOKEN_RPAREN && p >= 2 && toks[p - 1].kind == CDD_TOKEN_STAR &&
      toks[p - 2].kind == CDD_TOKEN_LPAREN) {
    saw_star = 1;
    p -= 2;
  } else if (nk == CDD_TOKEN_RPAREN && toks[p - 1].kind == CDD_TOKEN_LPAREN) {
    p -= 1;
  }
  while (p > 0) {
    const cdd_token_t *bt = &toks[p - 1];
    int is_cvr = 0;
    if (bt->kind == CDD_TOKEN_STAR) {
      saw_star = 1;
      p--;
      continue;
    }
    if (bt->kind == CDD_TOKEN_IDENTIFIER) {
      rc = msvc_tok_in_words(bt, k_cvr_kws, 4, &is_cvr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_cvr) {
        p--;
        continue;
      }
    }
    break;
  }
  if (p == 0)
    return CDD_C_SUCCESS;

  /* Multi-declarator `int IN = 1, OUT = 2, OPTIONAL = 3;` */
  if (toks[p - 1].kind == CDD_TOKEN_COMMA && top_pd == 0 && in_decl_stmt &&
      nk != CDD_TOKEN_LPAREN) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by C type keyword (`int CHAR;`, `void LoadString(void)`, etc.) */
  rc = msvc_is_c_type_kw(&toks[p - 1], &is_ty_kw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ty_kw) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by `struct/union/enum { ... } IDENT` */
  if (toks[p - 1].kind == CDD_TOKEN_RBRACE && nk != CDD_TOKEN_LPAREN) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by `TypeName IDENT` (or `struct Tag *IDENT`) */
  if (toks[p - 1].kind == CDD_TOKEN_IDENTIFIER) {
    int is_non_ty = 0;
    rc = msvc_tok_in_words(&toks[p - 1], k_non_ty_kws,
                           sizeof(k_non_ty_kws) / sizeof(k_non_ty_kws[0]),
                           &is_non_ty);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_non_ty) {
      if (!saw_star) {
        *out_is_decl = 1;
      } else {
        int ok_pfx = (p == 1);
        if (!ok_pfx) {
          enum cdd_token_kind_t pk2 = toks[p - 2].kind;
          ok_pfx = (pk2 == CDD_TOKEN_SEMICOLON || pk2 == CDD_TOKEN_LBRACE ||
                    pk2 == CDD_TOKEN_RBRACE || pk2 == CDD_TOKEN_LPAREN ||
                    pk2 == CDD_TOKEN_COMMA || pk2 == CDD_TOKEN_KEYWORD_STRUCT ||
                    (pk2 >= CDD_TOKEN_PREPROC_INCLUDE &&
                     pk2 <= CDD_TOKEN_PREPROC_PRAGMA));
          if (!ok_pfx) {
            rc = msvc_tok_in_words(&toks[p - 2], k_decl_pfx, 6, &ok_pfx);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (ok_pfx) {
          *out_is_decl = 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Concatenates token texts in `toks[s..e_excl)` into `buf`.
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] buf Destination buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_slice_tokens(const cdd_token_t *toks, size_t s,
                                       size_t e_excl, char *buf, size_t cap) {
  size_t k;
  size_t w = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = s; k < e_excl; k++) {
    size_t need;
    if (toks[k].length == 0)
      continue;
    need = toks[k].length + (w > 0 ? 1u : 0u);
    if (w + need < cap) {
      if (w > 0)
        buf[w++] = ' ';
      memcpy(buf + w, toks[k].start, toks[k].length);
      w += toks[k].length;
    }
  }
  buf[w] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Replaces `tree->base_tokens->tokens[s..e_incl]` with `repl` on token
 * `s` and empties `s+1..e_incl`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] s First token index.
 * @param[in] e_incl Last token index (inclusive).
 * @param[in] repl Replacement C snippet text.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_replace_token_span(cdd_cst_tree_t *tree, size_t s,
                                             size_t e_incl, const char *repl) {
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
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                 tree->base_tokens->tokens[k].kind, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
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
static cdd_c_error_t msvc_node_token_bounds(const cdd_cst_node_t *node,
                                            const cdd_token_t **out_first,
                                            const cdd_token_t **out_last) {
  size_t c;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Locates the innermost lexical scope in `sc` whose CST subtree spans
 * `tok`.
 *
 * @param[in] sc Candidate scope root.
 * @param[in] tok Target base-token pointer.
 * @param[in,out] best_scope Updated to the deepest enclosing scope.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_find_scope_for_token(cdd_cst_scope_t *sc,
                                               const cdd_token_t *tok,
                                               cdd_cst_scope_t **best_scope) {
  size_t c;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `tok` names a well-known C/POSIX/dlfcn helper returning an
 * object or string pointer (`char *` / `void *`).
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_is_ptr Set to 1 if pointer-returning function name.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_known_ptr_fn(const cdd_token_t *tok,
                                          int *out_is_ptr) {
  static const char *const k_ptr_fns[] = {
      "dlsym",     "xstrdup",       "strdup",       "_strdup",
      "dirname",   "basename",      "getusername",  "getgroupname",
      "xreadlink", "xreadlinkat",   "dirtree_path", "xmprintf",
      "xmalloc",   "xzalloc",       "malloc",       "calloc",
      "realloc",   "strchr",        "strrchr",      "strstr",
      "getenv",    "fopen",         "fdopen",       "tmpfile",
      "popen",     "fgets",         "memchr",       "memrchr",
      "strchrnul", "stpcpy",        "stpncpy",      "mempcpy",
      "mmap",      "dlopen",        "pthread_self", "zmalloc",
      "zcalloc",   "zrealloc",      "zstrdup",      "sdsnew",
      "sdsempty",  "listNodeValue", "dictGetVal",   "dictGetKey"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr = 0;
  for (k = 0; k < sizeof(k_ptr_fns) / sizeof(k_ptr_fns[0]); k++) {
    size_t l = strlen(k_ptr_fns[k]);
    if (tok->length == l && memcmp(tok->start, k_ptr_fns[k], l) == 0) {
      *out_is_ptr = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a POSIX identifier commonly defined as a
 * function-like macro by portability shims (`rename`, `open`, `close`, etc.)
 * that would corrupt `<lhs>.<member>(args)` function-pointer calls unless
 * parenthesized as `(<lhs>.<member>)(args)`.
 *
 * @param[in] tok Member identifier token following `.` or `->`.
 * @param[out] out_match Set to 1 if macro-colliding POSIX function name.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_posix_macro_member(const cdd_token_t *tok,
                                                int *out_match) {
  static const char *const k_names[] = {
      "rename",   "open",        "close",        "read",     "write",
      "socket",   "closesocket", "ioctl",        "connect",  "accept",
      "bind",     "listen",      "recv",         "send",     "sendto",
      "recvfrom", "setsockopt",  "getsockopt",   "shutdown", "select",
      "poll",     "getaddrinfo", "freeaddrinfo", "stat",     "fstat",
      "lstat",    "mkdir",       "rmdir",        "unlink",   "chmod",
      "dup",      "dup2",        "fileno",       "isatty",   "fdopen",
      "popen",    "pclose",      "fopen",        "fclose",   "fflush",
      "printf",   "fprintf",     "putc",         "putchar",  "ferror",
      "getc",     "clearerr"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_names) / sizeof(k_names[0]); k++) {
    size_t l = strlen(k_names[k]);
    if (tok->length == l && memcmp(tok->start, k_names[k], l) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` names a `time_t *`-accepting time conversion routine.
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_match Set to 1 if matched.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_timep_fn(const cdd_token_t *tok, int *out_match) {
  static const char *const k_time_fns[] = {
      "localtime_r", "localtime", "gmtime_r", "gmtime",
      "ctime_r",     "ctime",     "cdf_ctime"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  for (k = 0; k < sizeof(k_time_fns) / sizeof(k_time_fns[0]); k++) {
    size_t l = strlen(k_time_fns[k]);
    if (tok->length == l && memcmp(tok->start, k_time_fns[k], l) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans the unary/postfix operand of a C cast starting at `start_idx`
 * in `toks[0..total)`, returning its exclusive end token index in `out_end`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Number of tokens in `toks`.
 * @param[in] start_idx First token after cast `)`.
 * @param[out] out_end Exclusive end index of the cast operand.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_scan_cast_operand_end(const cdd_token_t *toks,
                                                size_t total, size_t start_idx,
                                                size_t *out_end) {
  size_t k = start_idx;
  int is_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k + 1 < total &&
         ((toks[k].length == 1 && toks[k].start[0] == '&') ||
          toks[k].kind == CDD_TOKEN_STAR || toks[k].kind == CDD_TOKEN_MINUS ||
          toks[k].kind == CDD_TOKEN_PLUS)) {
    k++;
  }
  rc = msvc_is_c_ident_tok(&toks[k], &is_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (toks[k].kind == CDD_TOKEN_LPAREN) {
    int pd = 1;
    k++;
    while (k < total && pd > 0) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN)
        pd--;
      k++;
    }
  } else if (is_id || toks[k].kind == CDD_TOKEN_STRING ||
             toks[k].kind == CDD_TOKEN_NUMBER ||
             toks[k].kind == CDD_TOKEN_CHAR) {
    k++;
  }
  while (k < total) {
    int mem_id = 0;
    if (k + 1 < total) {
      rc = msvc_is_c_ident_tok(&toks[k + 1], &mem_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if ((toks[k].kind == CDD_TOKEN_DOT || toks[k].kind == CDD_TOKEN_ARROW) &&
        mem_id) {
      k += 2;
    } else if (toks[k].kind == CDD_TOKEN_LPAREN ||
               toks[k].kind == CDD_TOKEN_LBRACKET) {
      enum cdd_token_kind_t ok = toks[k].kind;
      enum cdd_token_kind_t ck =
          (ok == CDD_TOKEN_LPAREN) ? CDD_TOKEN_RPAREN : CDD_TOKEN_RBRACKET;
      int d = 1;
      k++;
      while (k < total && d > 0) {
        if (toks[k].kind == ok)
          d++;
        else if (toks[k].kind == ck)
          d--;
        k++;
      }
    } else {
      break;
    }
  }
  *out_end = (k > start_idx) ? k : (start_idx + 1);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[rp_idx]` (`)`) closes an explicit pointer cast
 * `(<TypeTokens> *)`.
 *
 * @param[in] toks Base token array.
 * @param[in] rp_idx Index of candidate cast closing `)`.
 * @param[out] out_is_pcast Set to 1 if `toks[..rp_idx]` is `(<Type> *)`.
 * @param[out] out_lp_idx Receives matching `(` index when `out_is_pcast == 1`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_ptr_cast_rparen(const cdd_token_t *toks,
                                                        size_t rp_idx,
                                                        int *out_is_pcast,
                                                        size_t *out_lp_idx) {
  static const char *const k_pc_quals[] = {"const", "volatile", "__restrict",
                                           "restrict"};
  size_t star_i = rp_idx;
  size_t lp;
  int pd = 1;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_pcast = 0;
  *out_lp_idx = 0;
  if (rp_idx < 3 || toks[rp_idx].kind != CDD_TOKEN_RPAREN)
    return CDD_C_SUCCESS;
  while (star_i > 1) {
    int is_q = (toks[star_i - 1].length == 0);
    if (!is_q) {
      rc = msvc_tok_in_words(&toks[star_i - 1], k_pc_quals, 4, &is_q);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!is_q)
      break;
    star_i--;
  }
  if (star_i < 2 || toks[star_i - 1].kind != CDD_TOKEN_STAR)
    return CDD_C_SUCCESS;
  lp = rp_idx;
  while (lp > 0 && pd > 0) {
    lp--;
    if (toks[lp].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (toks[lp].kind == CDD_TOKEN_LPAREN)
      pd--;
  }
  if (pd == 0 && lp + 1 < star_i - 1) {
    *out_is_pcast = 1;
    *out_lp_idx = lp;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if token index `cast_lp` lies inside or immediately after an
 * enclosing `(<PtrType> *)(..)` pointer-cast expression (`sed.c`
 * `(void *)(((unsigned long)cmd->next)+1)`).
 *
 * @param[in] toks Base token array.
 * @param[in] cast_lp Index of `(` starting `(long)` or `(unsigned long)`.
 * @param[out] out_in_vptr Set to 1 if enclosed by `(<PtrType> *)(...)`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_in_void_ptr_cast_ctx(const cdd_token_t *toks,
                                               size_t cast_lp,
                                               int *out_in_vptr) {
  size_t b = cast_lp;
  int pd = 0;
  size_t dummy_lp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_in_vptr = 0;
  if (cast_lp >= 4) {
    rc = msvc_is_ptr_cast_rparen(toks, cast_lp - 1, out_in_vptr, &dummy_lp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_in_vptr)
      return CDD_C_SUCCESS;
  }
  while (b > 0) {
    enum cdd_token_kind_t k;
    b--;
    k = toks[b].kind;
    if (k == CDD_TOKEN_SEMICOLON || k == CDD_TOKEN_LBRACE ||
        k == CDD_TOKEN_RBRACE) {
      break;
    }
    if (k == CDD_TOKEN_RPAREN) {
      pd++;
    } else if (k == CDD_TOKEN_LPAREN) {
      if (pd > 0) {
        pd--;
      } else if (b >= 4) {
        rc = msvc_is_ptr_cast_rparen(toks, b - 1, out_in_vptr, &dummy_lp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*out_in_vptr)
          return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a C control/jump keyword that cannot begin a type
 * declaration statement.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_ctrl Set to 1 if control/jump keyword.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_non_decl_stmt_kw(const cdd_token_t *tok,
                                                         int *out_ctrl) {
  static const char *const k_kws[] = {
      "return", "goto", "case",   "default", "if",       "else",   "while",
      "for",    "do",   "switch", "break",   "continue", "sizeof", "typedef"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `tok` is a C storage-class, aggregate, or stdint declaration
 * starter keyword.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ds Set to 1 if declaration-specifier keyword.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_decl_starter_kw(const cdd_token_t *tok,
                                                        int *out_is_ds) {
  static const char *const k_ds[] = {
      "static",   "extern",    "register", "auto",    "struct",
      "union",    "enum",      "size_t",   "ssize_t", "SSIZE_T",
      "intptr_t", "uintptr_t", "ptrdiff_t"};
  int is_ty = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Inspects a single declaration statement `toks[st_s..st_semi]` (at its
 * own brace/paren depth 0) for a variable declarator matching `vt` at or before
 * `max_decl_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] st_s Inclusive start index of statement.
 * @param[in] st_semi Inclusive end index (`;` token) of statement.
 * @param[in] max_decl_tok Maximum allowed declarator token index.
 * @param[in] vt Target variable identifier token.
 * @param[in,out] io_sc Populated on declaration match (`has_decl = 1`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_check_stmt_declares_var(
    const cdd_token_t *toks, size_t total, size_t st_s, size_t st_semi,
    size_t max_decl_tok, const cdd_token_t *vt,
    struct msvc_var_scope_t *io_sc) {
  size_t k = st_s;
  int is_ctrl = 0;
  int is_ds = 0;
  int looks_decl = 0;
  int stmt_single_long = 0;
  int stmt_unsigned = 0;
  int sub_bd = 0;
  int sub_pd = 0;
  int in_head = 1;
  int in_init = 0;
  int stars = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k < st_semi && toks[k].length == 0)
    k++;
  if (k >= st_semi)
    return CDD_C_SUCCESS;
  rc = msvc_is_non_decl_stmt_kw(&toks[k], &is_ctrl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ctrl)
    return CDD_C_SUCCESS;
  rc = msvc_is_decl_starter_kw(&toks[k], &is_ds);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ds) {
    looks_decl = 1;
  } else if (toks[k].kind == CDD_TOKEN_IDENTIFIER) {
    size_t p = k + 1;
    while (
        p < st_semi &&
        (toks[p].length == 0 || toks[p].kind == CDD_TOKEN_STAR ||
         (toks[p].length == 5 && memcmp(toks[p].start, "const", 5) == 0) ||
         (toks[p].length == 8 && memcmp(toks[p].start, "volatile", 8) == 0))) {
      p++;
    }
    if (p < st_semi && toks[p].kind == CDD_TOKEN_IDENTIFIER &&
        (toks[p + 1].kind == CDD_TOKEN_SEMICOLON ||
         toks[p + 1].kind == CDD_TOKEN_ASSIGN ||
         toks[p + 1].kind == CDD_TOKEN_COMMA ||
         toks[p + 1].kind == CDD_TOKEN_LBRACKET)) {
      looks_decl = 1;
    }
  }
  if (!looks_decl)
    return CDD_C_SUCCESS;

  for (; k <= st_semi; k++) {
    enum cdd_token_kind_t kk = toks[k].kind;
    if (toks[k].length == 0)
      continue;
    if (kk == CDD_TOKEN_LBRACE) {
      sub_bd++;
      continue;
    }
    if (kk == CDD_TOKEN_RBRACE) {
      sub_bd--;
      in_head = 0;
      continue;
    }
    if (sub_bd > 0)
      continue;
    if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
      sub_pd++;
      continue;
    }
    if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
      sub_pd--;
      continue;
    }
    if (sub_pd > 0)
      continue;

    if (kk == CDD_TOKEN_COMMA || kk == CDD_TOKEN_SEMICOLON) {
      in_head = 0;
      in_init = 0;
      stars = 0;
      continue;
    }
    if (kk == CDD_TOKEN_ASSIGN) {
      in_head = 0;
      in_init = 1;
      continue;
    }
    if (in_init)
      continue;
    if (kk == CDD_TOKEN_STAR) {
      in_head = 0;
      stars++;
      continue;
    }
    if (in_head && toks[k].length == 4 &&
        memcmp(toks[k].start, "long", 4) == 0) {
      size_t sp_s = 0;
      size_t sp_e = 0;
      int is_u = 0;
      int is_ll = 0;
      rc = msvc_parse_long_type_span(toks, total, k, &sp_s, &sp_e, &is_u,
                                     &is_ll);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ll) {
        stmt_single_long = 1;
        stmt_unsigned = is_u;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER && k <= max_decl_tok &&
        toks[k].length == vt->length &&
        memcmp(toks[k].start, vt->start, vt->length) == 0 &&
        (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
         toks[k + 1].kind == CDD_TOKEN_ASSIGN ||
         toks[k + 1].kind == CDD_TOKEN_COMMA ||
         toks[k + 1].kind == CDD_TOKEN_LBRACKET)) {
      io_sc->has_decl = 1;
      io_sc->is_param = 0;
      if (stmt_single_long && toks[k + 1].kind != CDD_TOKEN_LBRACKET &&
          stars <= 1) {
        io_sc->is_single_long = 1;
        io_sc->is_unsigned_long = stmt_unsigned;
        io_sc->is_ptr_slot = (stars == 1) ? 1 : 0;
      }
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a single lexical scope `[sc_s, sc_e]` at its direct brace depth
 * for a parameter or variable declaration of `vt` (at or before
 * `max_decl_tok`).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] sc_s Inclusive start token index of scope.
 * @param[in] sc_e Inclusive end token index of scope.
 * @param[in] max_decl_tok Maximum allowed declarator token index.
 * @param[in] sc_kind Scope kind: 0 = `{ ... }` block or file scope, 1 =
 * function root (`[fn->start_tok, fn->end_tok]`), 2 = `for (...)` header.
 * @param[in] body_lb_tok Function body `{` index when `sc_kind == 1`.
 * @param[in] vt Target variable identifier token.
 * @param[in,out] io_sc Populated with `has_decl = 1` on match.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_scan_scope_decl_of_var(
    const cdd_token_t *toks, size_t total, size_t sc_s, size_t sc_e,
    size_t max_decl_tok, int sc_kind, size_t body_lb_tok, const cdd_token_t *vt,
    struct msvc_var_scope_t *io_sc) {
  size_t scan_s;
  size_t scan_e;
  size_t st_s;
  size_t k;
  struct msvc_pp_bd_t sub_pp;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sc_kind == 1) {
    /* 1. Function parameter list `(param0, param1, ...)` */
    static const char *const k_ue_tags[] = {"union", "enum"};
    static const char *const k_cv_quals[] = {"const", "volatile"};
    size_t p_lp = sc_s;
    int ppd = 1;
    size_t ps;
    while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
      p_lp++;
    ps = p_lp + 1;
    for (k = p_lp + 1; ppd > 0; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN) {
        ppd++;
      } else if (toks[k].kind == CDD_TOKEN_RPAREN) {
        ppd--;
      }
      if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
        size_t pk;
        for (pk = ps; pk < k; pk++) {
          if (toks[pk].kind == CDD_TOKEN_IDENTIFIER &&
              toks[pk].length == vt->length &&
              memcmp(toks[pk].start, vt->start, vt->length) == 0 && pk > ps &&
              (pk + 1 == k || toks[pk + 1].kind == CDD_TOKEN_LBRACKET)) {
            int is_tag = (toks[pk - 1].kind == CDD_TOKEN_KEYWORD_STRUCT);
            if (!is_tag) {
              rc = msvc_tok_in_words(&toks[pk - 1], k_ue_tags, 2, &is_tag);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!is_tag) {
              size_t lk;
              io_sc->has_decl = 1;
              io_sc->is_param = 1;
              for (lk = ps; lk < pk; lk++) {
                if (toks[lk].length == 4 &&
                    memcmp(toks[lk].start, "long", 4) == 0) {
                  size_t sp_s = 0;
                  size_t sp_e = 0;
                  int is_u = 0;
                  int is_ll = 0;
                  rc = msvc_parse_long_type_span(toks, total, lk, &sp_s, &sp_e,
                                                 &is_u, &is_ll);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!is_ll && pk + 1 == k) {
                    size_t sk;
                    int stars = 0;
                    int bad_tok = 0;
                    for (sk = sp_e + 1; sk < pk; sk++) {
                      int is_cv = 0;
                      rc = msvc_tok_in_words(&toks[sk], k_cv_quals, 2, &is_cv);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (is_cv)
                        continue;
                      if (toks[sk].kind == CDD_TOKEN_STAR)
                        stars++;
                      else
                        bad_tok = 1;
                    }
                    if (!bad_tok && stars <= 1) {
                      io_sc->is_single_long = 1;
                      io_sc->is_unsigned_long = is_u;
                      io_sc->is_ptr_slot = (stars == 1) ? 1 : 0;
                    }
                  }
                  break;
                }
              }
              return CDD_C_SUCCESS;
            }
          }
        }
        ps = k + 1;
      }
    }
    scan_s = body_lb_tok + 1;
    scan_e = sc_e - 1;
  } else if (sc_kind == 2) {
    /* 2. `for ( <init_decl> ; ... )` header init clause */
    int fpd = 0;
    size_t init_s = sc_s + 2;
    for (k = sc_s + 2;; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        fpd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN) {
        if (fpd == 0)
          break;
        fpd--;
      } else if (fpd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
        return msvc_check_stmt_declares_var(toks, total, init_s, k,
                                            max_decl_tok, vt, io_sc);
      }
    }
    return CDD_C_SUCCESS;
  } else {
    scan_s = (toks[sc_s].kind == CDD_TOKEN_LBRACE) ? (sc_s + 1) : sc_s;
    scan_e = (toks[sc_e].kind == CDD_TOKEN_RBRACE) ? (sc_e - 1) : sc_e;
  }

  memset(&sub_pp, 0, sizeof(sub_pp));
  st_s = scan_s;
  for (k = scan_s; k <= scan_e; k++) {
    enum cdd_token_kind_t kk = toks[k].kind;
    int prev_bd = sub_pp.bd;
    int is_agg_def = 0;
    if (kk == CDD_TOKEN_LBRACE && prev_bd == 0 && pd == 0) {
      /* Check if `{` belongs to `struct`/`union`/`enum` specifier inside a
         variable declaration (`struct S { int x; } var;`) vs a block/fn body */
      size_t bk;
      for (bk = st_s; bk < k; bk++) {
        if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
            (toks[bk].length == 5 && memcmp(toks[bk].start, "union", 5) == 0) ||
            (toks[bk].length == 4 && memcmp(toks[bk].start, "enum", 4) == 0) ||
            toks[bk].kind == CDD_TOKEN_ASSIGN) {
          is_agg_def = 1;
          break;
        }
      }
    }
    rc = msvc_pp_brace_step(&sub_pp, &toks[k]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prev_bd == 0 && sub_pp.bd == 1 && !is_agg_def) {
      /* Entered nested compound block or function body: reset statement start
         when it closes */
      st_s = total;
      continue;
    }
    if (prev_bd > 0 && sub_pp.bd == 0) {
      if (st_s == total)
        st_s = k + 1;
      continue;
    }
    if (sub_pp.bd > 0)
      continue;
    if (kk >= CDD_TOKEN_PREPROC_INCLUDE && kk <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (st_s == k)
        st_s = k + 1;
      continue;
    }
    if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd > 0)
      continue;
    if (kk == CDD_TOKEN_COLON && k == st_s + 1 &&
        toks[st_s].kind == CDD_TOKEN_IDENTIFIER) {
      /* Statement label `lbl:` */
      st_s = k + 1;
      continue;
    }
    if (kk == CDD_TOKEN_SEMICOLON) {
      if (st_s <= max_decl_tok) {
        rc = msvc_check_stmt_declares_var(toks, total, st_s, k, max_decl_tok,
                                          vt, io_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (io_sc->has_decl)
          return CDD_C_SUCCESS;
      }
      st_s = k + 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the innermost declaring lexical scope `(fn_id, blk_start,
 * blk_end)` of variable `vt` referenced or declared at `tok_idx`. Never treats
 * `brace_depth > 0` as a file-scope global variable when `fn_id == 0`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] tok_idx Token index of `vt` reference or declaration.
 * @param[in] vt Identifier token of variable.
 * @param[out] out_sc Resolved scope and `long` declaration metadata.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_resolve_var_scope(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t tok_idx,
    const cdd_token_t *vt, struct msvc_var_scope_t *out_sc) {
  size_t fn_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_sc, 0, sizeof(*out_sc));
  if (vt->length >= 64)
    return CDD_C_SUCCESS;

  rc = msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, &fn_id);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (fn_id == 0) {
    struct msvc_pp_bd_t pp;
    size_t k;
    memset(&pp, 0, sizeof(pp));
    for (k = 0; k < tok_idx; k++) {
      rc = msvc_pp_brace_step(&pp, &toks[k]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (pp.bd != 0) {
      /* Inside an unindexed brace block (`brace_depth > 0`): NEVER treat as
         file-scope global! */
      out_sc->found_scope = 0;
      return CDD_C_SUCCESS;
    }
    out_sc->found_scope = 1;
    out_sc->fn_id = 0;
    out_sc->blk_start = 0;
    out_sc->blk_end = total - 1;
    return msvc_scan_scope_decl_of_var(toks, total, 0, total - 1, total, 0, 0,
                                       vt, out_sc);
  }

  {
    const struct msvc_fn_range_t *fn = &fn_ranges[fn_id - 1];
    size_t enc_s[32];
    size_t enc_e[32];
    int enc_kind[32];
    size_t num_enc = 1;
    size_t k;
    size_t ei;

    enc_s[0] = fn->start_tok;
    enc_e[0] = fn->end_tok;
    enc_kind[0] = 1;

    for (k = fn->body_lb_tok + 1; k < fn->end_tok; k++) {
      if ((toks[k].length == 3 && memcmp(toks[k].start, "for", 3) == 0) &&
          toks[k + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = k + 2;
        int fpd = 1;
        while (rp < fn->end_tok && fpd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            fpd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            fpd--;
          rp++;
        }
        if (fpd == 0) {
          size_t fe = rp;
          if (toks[rp].kind == CDD_TOKEN_LBRACE) {
            struct msvc_pp_bd_t fpp;
            memset(&fpp, 0, sizeof(fpp));
            fpp.bd = 1;
            fe = rp + 1;
            while (1) {
              rc = msvc_pp_brace_step(&fpp, &toks[fe]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fpp.bd == 0)
                break;
              fe++;
            }
          } else {
            int spd = 0;
            while (fe < fn->end_tok) {
              if (toks[fe].kind == CDD_TOKEN_LPAREN)
                spd++;
              else if (toks[fe].kind == CDD_TOKEN_RPAREN && spd > 0)
                spd--;
              else if (spd == 0 && toks[fe].kind == CDD_TOKEN_SEMICOLON)
                break;
              fe++;
            }
          }
          if (k <= tok_idx && tok_idx <= fe && num_enc < 32) {
            enc_s[num_enc] = k;
            enc_e[num_enc] = fe;
            enc_kind[num_enc] = 2;
            num_enc++;
          }
        }
      } else if (toks[k].kind == CDD_TOKEN_LBRACE) {
        struct msvc_pp_bd_t bpp;
        size_t rb = k + 1;
        memset(&bpp, 0, sizeof(bpp));
        bpp.bd = 1;
        while (rb < fn->end_tok) {
          rc = msvc_pp_brace_step(&bpp, &toks[rb]);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bpp.bd == 0)
            break;
          rb++;
        }
        if (k <= tok_idx && tok_idx <= rb && num_enc < 32) {
          enc_s[num_enc] = k;
          enc_e[num_enc] = rb;
          enc_kind[num_enc] = 0;
          num_enc++;
        }
      }
    }

    for (ei = num_enc; ei > 0; ei--) {
      size_t idx_e = ei - 1;
      rc = msvc_scan_scope_decl_of_var(toks, total, enc_s[idx_e], enc_e[idx_e],
                                       tok_idx, enc_kind[idx_e],
                                       fn->body_lb_tok, vt, out_sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (out_sc->has_decl) {
        out_sc->found_scope = 1;
        out_sc->fn_id = fn_id;
        out_sc->blk_start = enc_s[idx_e];
        out_sc->blk_end = enc_e[idx_e];
        return CDD_C_SUCCESS;
      }
    }

    /* Not declared in any enclosing block/param of `fn_id`: check file scope */
    out_sc->found_scope = 1;
    out_sc->fn_id = 0;
    out_sc->blk_start = 0;
    out_sc->blk_end = total - 1;
    return msvc_scan_scope_decl_of_var(toks, total, 0, total - 1, total, 0, 0,
                                       vt, out_sc);
  }
}

/**
 * @brief Determines whether `&` at `amp_idx` (`length == 1, start[0] == '&'`)
 * is the unary address-of operator rather than binary bitwise-AND.
 *
 * @param[in] toks Base token array.
 * @param[in] amp_idx Index of `&` token.
 * @param[in] sem_env Semantic scope environment (may be NULL).
 * @param[out] out_is_unary Set to 1 if unary `&`, 0 if binary `&`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_unary_amp(const cdd_token_t *toks,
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `[expr_s, expr_e]` is the entire `out_arg_idx`-th argument
 * of a direct function call `callee_ident(...)`, returning `out_callee_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] expr_s Inclusive start index of argument expression (`&var`).
 * @param[in] expr_e Inclusive end index of argument expression.
 * @param[out] out_is_call_arg Set to 1 if entire direct call argument.
 * @param[out] out_callee_tok Receives callee identifier token pointer.
 * @param[out] out_arg_idx Receives 0-based argument index.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_find_direct_call_arg_ctx(
    const cdd_token_t *toks, size_t total, size_t expr_s, size_t expr_e,
    int *out_is_call_arg, const cdd_token_t **out_callee_tok,
    size_t *out_arg_idx) {
  size_t prev_i = expr_s;
  size_t next_i = expr_e + 1;
  size_t scan;
  int pd = 0;
  size_t commas = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_call_arg = 0;
  *out_callee_tok = NULL;
  *out_arg_idx = 0;
  if (prev_i == 0 || next_i >= total)
    return CDD_C_SUCCESS;
  if (!(toks[prev_i - 1].kind == CDD_TOKEN_LPAREN ||
        toks[prev_i - 1].kind == CDD_TOKEN_COMMA) ||
      !(toks[next_i].kind == CDD_TOKEN_COMMA ||
        toks[next_i].kind == CDD_TOKEN_RPAREN)) {
    return CDD_C_SUCCESS;
  }
  scan = prev_i - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET) {
      pd++;
    } else if (sk == CDD_TOKEN_LBRACKET) {
      if (pd == 0)
        return CDD_C_SUCCESS;
      pd--;
    } else if (sk == CDD_TOKEN_LPAREN) {
      if (pd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER &&
            (scan < 2 || (toks[scan - 2].kind != CDD_TOKEN_DOT &&
                          toks[scan - 2].kind != CDD_TOKEN_ARROW))) {
          *out_is_call_arg = 1;
          *out_callee_tok = &toks[scan - 1];
          *out_arg_idx = commas;
        }
        return CDD_C_SUCCESS;
      }
      pd--;
    } else if (pd == 0 && sk == CDD_TOKEN_COMMA) {
      commas++;
    } else if (pd == 0 && (sk == CDD_TOKEN_SEMICOLON ||
                           sk == CDD_TOKEN_LBRACE || sk == CDD_TOKEN_RBRACE)) {
      return CDD_C_SUCCESS;
    }
    if (scan == 0)
      break;
    scan--;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Leaf scan checking all unary `&<vt>` uses within `v_sc`: returns
 * `*out_safe = 1` if no disqualifying `&<vt>` exists (ignoring calls to
 * `allow_fn_name` at `allow_param_idx`), or sets `*out_cand_static_fn_id` if
 * the only `&<vt>` uses are direct arguments to a single TU-local `static`
 * function.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] vt Target variable identifier token.
 * @param[in] v_sc Resolved variable scope of `vt`.
 * @param[in] allow_fn_name Optional TU-local static callee name to permit.
 * @param[in] allow_param_idx Parameter index permitted on `allow_fn_name`.
 * @param[out] out_safe Set to 1 if all `&<vt>` uses are safe.
 * @param[out] out_cand_static_fn_id 1-based static callee ID if candidate.
 * @param[out] out_cand_param_idx 0-based parameter index on static callee.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_check_var_addr_uses_leaf(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const cdd_token_t *vt,
    const struct msvc_var_scope_t *v_sc, const char *allow_fn_name,
    size_t allow_param_idx, int *out_safe, size_t *out_cand_static_fn_id,
    size_t *out_cand_param_idx) {
  size_t ak;
  size_t cand_fn = 0;
  size_t cand_pidx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_safe = 0;
  *out_cand_static_fn_id = 0;
  *out_cand_param_idx = 0;

  for (ak = v_sc->blk_start; ak <= v_sc->blk_end; ak++) {
    size_t open_i = ak;
    size_t close_i = ak;
    size_t amp_i;
    int is_unary = 0;
    struct msvc_var_scope_t use_sc;
    int is_call_arg = 0;
    const cdd_token_t *callee_t = NULL;
    size_t arg_idx = 0;

    if (toks[ak].kind != CDD_TOKEN_IDENTIFIER ||
        toks[ak].length != vt->length ||
        memcmp(toks[ak].start, vt->start, vt->length) != 0) {
      continue;
    }
    if (ak > 0 && (toks[ak - 1].kind == CDD_TOKEN_DOT ||
                   toks[ak - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    while (open_i > 0 && close_i + 1 < total &&
           toks[open_i - 1].kind == CDD_TOKEN_LPAREN &&
           toks[close_i + 1].kind == CDD_TOKEN_RPAREN) {
      open_i--;
      close_i++;
    }
    amp_i = open_i;
    if (amp_i == 0 || toks[amp_i - 1].length != 1 ||
        toks[amp_i - 1].start[0] != '&') {
      continue;
    }
    amp_i--;
    rc = msvc_is_unary_amp(toks, amp_i, sem_env, &is_unary);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_unary)
      continue;

    rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns, ak, vt,
                                &use_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (use_sc.fn_id != v_sc->fn_id || use_sc.blk_start != v_sc->blk_start) {
      continue;
    }

    /* Explicit `(intptr_t *)&var` or `(uintptr_t *)&var` is already 64-bit */
    if (amp_i >= 4 && toks[amp_i - 1].kind == CDD_TOKEN_RPAREN &&
        toks[amp_i - 2].kind == CDD_TOKEN_STAR &&
        toks[amp_i - 4].kind == CDD_TOKEN_LPAREN &&
        ((toks[amp_i - 3].length == 8 &&
          memcmp(toks[amp_i - 3].start, "intptr_t", 8) == 0) ||
         (toks[amp_i - 3].length == 9 &&
          memcmp(toks[amp_i - 3].start, "uintptr_t", 9) == 0))) {
      continue;
    }

    rc = msvc_find_direct_call_arg_ctx(toks, total, amp_i, close_i,
                                       &is_call_arg, &callee_t, &arg_idx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_call_arg) {
      size_t fi;
      if (allow_fn_name != NULL && arg_idx == allow_param_idx &&
          strlen(allow_fn_name) == callee_t->length &&
          memcmp(callee_t->start, allow_fn_name, callee_t->length) == 0) {
        continue;
      }
      if (allow_fn_name == NULL) {
        size_t matched_static = 0;
        for (fi = 0; fi < num_fns; fi++) {
          if (fn_ranges[fi].is_static &&
              strlen(fn_ranges[fi].name) == callee_t->length &&
              memcmp(fn_ranges[fi].name, callee_t->start, callee_t->length) ==
                  0) {
            matched_static = fi + 1;
            break;
          }
        }
        if (matched_static > 0 && (cand_fn == 0 || (cand_fn == matched_static &&
                                                    cand_pidx == arg_idx))) {
          cand_fn = matched_static;
          cand_pidx = arg_idx;
          continue;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  if (cand_fn > 0) {
    *out_cand_static_fn_id = cand_fn;
    *out_cand_param_idx = cand_pidx;
    return CDD_C_SUCCESS;
  }
  *out_safe = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates and simultaneously widens a TU-local `static` function's
 * `[unsigned] long *` parameter at `param_idx` together with all caller `&var`
 * arguments across the TU.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] static_fn_id 1-based function ID of TU-local `static` function.
 * @param[in] param_idx 0-based parameter index on `static_fn_id`.
 * @param[in,out] io_vars Dynamically grown tainted variable table.
 * @param[in,out] io_num_vars Active tainted variable count.
 * @param[in,out] io_cap_vars Allocated tainted variable capacity.
 * @param[in,out] io_sp_list Dynamically grown static pointer-parameter table.
 * @param[in,out] io_num_sp Active static pointer-parameter count.
 * @param[in,out] io_cap_sp Allocated static pointer-parameter capacity.
 * @param[out] out_ok Set to 1 if simultaneous widening succeeded.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_try_widen_static_ptr_param(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, size_t static_fn_id, size_t param_idx,
    struct msvc_tainted_var_t **io_vars, size_t *io_num_vars,
    size_t *io_cap_vars, struct msvc_static_ptr_param_t **io_sp_list,
    size_t *io_num_sp, size_t *io_cap_sp, int *out_ok) {
  const struct msvc_fn_range_t *cfn = &fn_ranges[static_fn_id - 1];
  const cdd_token_t *param_vt = NULL;
  int param_is_unsigned = 0;
  size_t p_lp;
  size_t k;
  const cdd_token_t *caller_vts[16];
  struct msvc_var_scope_t caller_scs[16];
  size_t num_callers = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok = 0;

  /* 1. Locate `param_idx` on `cfn` and verify `[unsigned] long *<param_vt>` */
  p_lp = cfn->start_tok;
  while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
    p_lp++;
  {
    int ppd = 1;
    size_t ps = p_lp + 1;
    size_t cur_p = 0;
    for (k = p_lp + 1; ppd > 0; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        ppd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN)
        ppd--;
      if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
        if (cur_p == param_idx) {
          size_t lk;
          if (k >= ps + 3 && toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
              toks[k - 2].kind == CDD_TOKEN_STAR) {
            for (lk = ps; lk + 2 <= k; lk++) {
              if (toks[lk].length == 4 &&
                  memcmp(toks[lk].start, "long", 4) == 0) {
                size_t sp_s = 0;
                size_t sp_e = 0;
                int is_u = 0;
                int is_ll = 0;
                rc = msvc_parse_long_type_span(toks, total, lk, &sp_s, &sp_e,
                                               &is_u, &is_ll);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_ll && sp_e + 1 == k - 2) {
                  param_vt = &toks[k - 1];
                  param_is_unsigned = is_u;
                }
                break;
              }
            }
          }
          break;
        }
        cur_p++;
        ps = k + 1;
      }
    }
  }
  if (param_vt == NULL)
    return CDD_C_SUCCESS;

  /* 2. Ensure `param_vt` inside `cfn` is not passed to another function call or
        assigned as a `long *` pointer value (only dereferenced/tested) */
  for (k = cfn->body_lb_tok + 1; k < cfn->end_tok; k++) {
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
        toks[k].length == param_vt->length &&
        memcmp(toks[k].start, param_vt->start, param_vt->length) == 0 &&
        !(toks[k - 1].kind == CDD_TOKEN_DOT ||
          toks[k - 1].kind == CDD_TOKEN_ARROW)) {
      int is_ca = 0;
      const cdd_token_t *ct = NULL;
      size_t ai = 0;
      rc = msvc_find_direct_call_arg_ctx(toks, total, k, k, &is_ca, &ct, &ai);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_ca || toks[k - 1].kind == CDD_TOKEN_ASSIGN)
        return CDD_C_SUCCESS;
    }
  }

  /* 3. Inspect all call sites of `cfn->name(...)` across the TU */
  for (k = 0; k + 2 < total; k++) {
    size_t fn_at_k = 0;
    size_t ak;
    int apd;
    size_t cur_a;
    size_t as_k;
    if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
        toks[k].length != strlen(cfn->name) ||
        memcmp(toks[k].start, cfn->name, toks[k].length) != 0 ||
        toks[k + 1].kind != CDD_TOKEN_LPAREN) {
      continue;
    }
    if (k > 0 && (toks[k - 1].kind == CDD_TOKEN_DOT ||
                  toks[k - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    rc = msvc_get_fn_id_at(fn_ranges, num_fns, k, &fn_at_k);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fn_at_k == 0 || k < fn_ranges[fn_at_k - 1].body_lb_tok)
      continue; /* declaration, prototype, or function definition header */

    apd = 1;
    cur_a = 0;
    as_k = k + 2;
    for (ak = k + 2; ak < total && apd > 0; ak++) {
      if (toks[ak].kind == CDD_TOKEN_LPAREN)
        apd++;
      else if (toks[ak].kind == CDD_TOKEN_RPAREN)
        apd--;
      if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) || apd == 0) {
        if (cur_a == param_idx) {
          size_t a_s = as_k;
          size_t a_e = ak;
          if (a_e == a_s + 1 &&
              ((toks[a_s].length == 1 && toks[a_s].start[0] == '0') ||
               (toks[a_s].length == 4 &&
                memcmp(toks[a_s].start, "NULL", 4) == 0))) {
            /* NULL / 0 pointer literal is compatible */
          } else if (a_e >= a_s + 2 && toks[a_s].length == 1 &&
                     toks[a_s].start[0] == '&') {
            size_t vs_i = a_s + 1;
            size_t ve_i = a_e - 1;
            struct msvc_var_scope_t c_sc;
            int c_safe = 0;
            size_t d_fn = 0;
            size_t d_pi = 0;
            while (vs_i < ve_i && toks[vs_i].kind == CDD_TOKEN_LPAREN &&
                   toks[ve_i].kind == CDD_TOKEN_RPAREN) {
              vs_i++;
              ve_i--;
            }
            if (vs_i != ve_i || toks[vs_i].kind != CDD_TOKEN_IDENTIFIER ||
                num_callers >= 16) {
              return CDD_C_SUCCESS;
            }
            rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns, vs_i,
                                        &toks[vs_i], &c_sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!c_sc.found_scope || !c_sc.is_single_long || c_sc.is_ptr_slot ||
                c_sc.is_unsigned_long != param_is_unsigned) {
              return CDD_C_SUCCESS;
            }
            rc = msvc_check_var_addr_uses_leaf(
                toks, total, fn_ranges, num_fns, sem_env, &toks[vs_i], &c_sc,
                cfn->name, param_idx, &c_safe, &d_fn, &d_pi);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!c_safe)
              return CDD_C_SUCCESS;
            caller_vts[num_callers] = &toks[vs_i];
            caller_scs[num_callers] = c_sc;
            num_callers++;
          } else {
            return CDD_C_SUCCESS;
          }
          break;
        }
        cur_a++;
        as_k = ak + 1;
      }
    }
  }

  /* 4. Commit parameter, static prototype entry, and all caller `&var`s */
  rc = msvc_add_tainted_var(io_vars, io_num_vars, io_cap_vars, param_vt,
                            static_fn_id, cfn->start_tok, cfn->end_tok, 1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_add_static_ptr_param(io_sp_list, io_num_sp, io_cap_sp, cfn->name,
                                 param_idx, param_is_unsigned);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = 0; k < num_callers; k++) {
    rc = msvc_add_tainted_var(io_vars, io_num_vars, io_cap_vars, caller_vts[k],
                              caller_scs[k].fn_id, caller_scs[k].blk_start,
                              caller_scs[k].blk_end, 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_ok = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Determines whether `[unsigned] long` variable `vt` in `v_sc` can be
 * safely widened to `[u]intptr_t` without causing `C4133` pointer mismatches,
 * simultaneously widening TU-local `static` `[unsigned] long *` callees when
 * valid.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] vt Variable identifier token.
 * @param[in] v_sc Resolved declaring scope of `vt`.
 * @param[in] want_ptr_slot 1 for `long *` pointer-slot variable, 0 for `long`.
 * @param[in,out] io_vars Dynamically grown tainted variable table.
 * @param[in,out] io_num_vars Active tainted variable count.
 * @param[in,out] io_cap_vars Allocated tainted variable capacity.
 * @param[in,out] io_sp_list Dynamically grown static pointer-parameter table.
 * @param[in,out] io_num_sp Active static pointer-parameter count.
 * @param[in,out] io_cap_sp Allocated static pointer-parameter capacity.
 * @param[out] out_can_widen Set to 1 if `vt` may be widened, 0 if forbidden.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_can_widen_var_with_static(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const cdd_token_t *vt,
    const struct msvc_var_scope_t *v_sc, int want_ptr_slot,
    struct msvc_tainted_var_t **io_vars, size_t *io_num_vars,
    size_t *io_cap_vars, struct msvc_static_ptr_param_t **io_sp_list,
    size_t *io_num_sp, size_t *io_cap_sp, int *out_can_widen) {
  int safe = 0;
  size_t cand_fn = 0;
  size_t cand_pidx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_can_widen = 0;
  if (!v_sc->found_scope || !v_sc->is_single_long ||
      v_sc->is_ptr_slot != want_ptr_slot) {
    return CDD_C_SUCCESS;
  }
  if (want_ptr_slot) {
    if (v_sc->is_param) {
      const struct msvc_fn_range_t *pfn = &fn_ranges[v_sc->fn_id - 1];
      size_t p_lp = pfn->start_tok;
      int ppd = 1;
      size_t ps;
      size_t cur_p = 0;
      size_t found_p = 0;
      size_t k;
      if (!pfn->is_static)
        return CDD_C_SUCCESS;
      while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
        p_lp++;
      ps = p_lp + 1;
      for (k = p_lp + 1; ppd > 0; k++) {
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          ppd++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN)
          ppd--;
        if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
          size_t pk;
          for (pk = ps; pk < k; pk++) {
            if (toks[pk].kind == CDD_TOKEN_IDENTIFIER &&
                toks[pk].length == vt->length &&
                memcmp(toks[pk].start, vt->start, vt->length) == 0) {
              found_p = cur_p;
              ppd = 0;
              break;
            }
          }
          cur_p++;
          ps = k + 1;
        }
      }
      return msvc_try_widen_static_ptr_param(
          toks, total, fn_ranges, num_fns, sem_env, v_sc->fn_id, found_p,
          io_vars, io_num_vars, io_cap_vars, io_sp_list, io_num_sp, io_cap_sp,
          out_can_widen);
    }
    *out_can_widen = 1;
    return CDD_C_SUCCESS;
  }

  rc = msvc_check_var_addr_uses_leaf(toks, total, fn_ranges, num_fns, sem_env,
                                     vt, v_sc, NULL, 0, &safe, &cand_fn,
                                     &cand_pidx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (safe) {
    *out_can_widen = 1;
    return CDD_C_SUCCESS;
  }
  if (cand_fn > 0) {
    return msvc_try_widen_static_ptr_param(toks, total, fn_ranges, num_fns,
                                           sem_env, cand_fn, cand_pidx, io_vars,
                                           io_num_vars, io_cap_vars, io_sp_list,
                                           io_num_sp, io_cap_sp, out_can_widen);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if argument tokens `toks[as..ae)` evaluate to a 64-bit LLP64
 * pointer-sized integer (`intptr_t`, `uintptr_t`, `ptrdiff_t`, `size_t`,
 * `ssize_t`, or `SSIZE_T`).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] tt_fields Recorded `GLOBALS(...)` fields.
 * @param[in] num_tt_fields Number of `tt_fields` entries.
 * @param[in] tainted_vars Recorded pointer-tainted variables.
 * @param[in] num_tainted_vars Number of `tainted_vars` entries.
 * @param[in] tainted_flds Recorded pointer-tainted struct fields.
 * @param[in] num_tainted_flds Number of `tainted_flds` entries.
 * @param[out] out_is_64 Set to 1 if 64-bit pointer-sized integer on LLP64.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_is_llp64_64bit_int_arg(
    const cdd_token_t *toks, size_t total, size_t as, size_t ae,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const struct msvc_tt_field_t *tt_fields,
    size_t num_tt_fields, const struct msvc_tainted_var_t *tainted_vars,
    size_t num_tainted_vars, const struct msvc_tainted_fld_t *tainted_flds,
    size_t num_tainted_flds, int *out_is_64) {
  cdd_cst_scope_t *cur_sc;
  char ety[160];
  int etn = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_64 = 0;

  /* 1. `TT.<field>` declared as `intptr_t`/`uintptr_t`/`size_t`/`ssize_t` */
  if (ae == as + 3 && toks[as].length == 2 &&
      memcmp(toks[as].start, "TT", 2) == 0 &&
      toks[as + 1].kind == CDD_TOKEN_DOT &&
      toks[as + 2].kind == CDD_TOKEN_IDENTIFIER) {
    const cdd_token_t *ft = &toks[as + 2];
    size_t gi;
    for (gi = 0; gi < num_tt_fields; gi++) {
      if (strlen(tt_fields[gi].name) == ft->length &&
          memcmp(tt_fields[gi].name, ft->start, ft->length) == 0) {
        if (tt_fields[gi].is_iptr_or_sz) {
          *out_is_64 = 1;
          return CDD_C_SUCCESS;
        }
        break;
      }
    }
  }

  /* 2. Local/parameter/global `long` variable widened to `intptr_t` in exact
        resolved lexical scope */
  if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER &&
      num_tainted_vars > 0) {
    struct msvc_var_scope_t arg_sc;
    size_t tv;
    rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns, as, &toks[as],
                                &arg_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (arg_sc.found_scope) {
      for (tv = 0; tv < num_tainted_vars; tv++) {
        if (!tainted_vars[tv].is_ptr_slot &&
            tainted_vars[tv].fn_id == arg_sc.fn_id &&
            tainted_vars[tv].blk_start == arg_sc.blk_start &&
            strlen(tainted_vars[tv].name) == toks[as].length &&
            memcmp(tainted_vars[tv].name, toks[as].start, toks[as].length) ==
                0) {
          *out_is_64 = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }

  /* 3. `<lhs>.<fld>` / `<lhs>-><fld>` widened to `intptr_t` */
  if (ae >= as + 3 && (toks[ae - 2].kind == CDD_TOKEN_DOT ||
                       toks[ae - 2].kind == CDD_TOKEN_ARROW)) {
    const cdd_token_t *ft = &toks[ae - 1];
    size_t fi;
    for (fi = 0; fi < num_tainted_flds; fi++) {
      if (!tainted_flds[fi].is_ptr_slot &&
          strlen(tainted_flds[fi].name) == ft->length &&
          memcmp(tainted_flds[fi].name, ft->start, ft->length) == 0) {
        *out_is_64 = 1;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* 4. Explicit TU declaration scan for 64-bit / `time_t` types when system
        headers are not expanded, followed by semantic type evaluation */
  if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER) {
    static const char *const k_tu64_tys[] = {
        "intptr_t", "uintptr_t",  "ptrdiff_t", "size_t",   "ssize_t", "SSIZE_T",
        "time_t",   "__time64_t", "int64_t",   "uint64_t", "__int64"};
    size_t fn_id_a = 0;
    size_t sc_s = 0;
    size_t sc_e = total > 0 ? total - 1 : 0;
    size_t k;
    rc = msvc_get_fn_id_at(fn_ranges, num_fns, as, &fn_id_a);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fn_id_a > 0) {
      sc_s = fn_ranges[fn_id_a - 1].start_tok;
      sc_e = as;
    }
    for (k = sc_s; k + 1 <= sc_e; k++) {
      if (toks[k + 1].kind == CDD_TOKEN_IDENTIFIER &&
          toks[k + 1].length == toks[as].length &&
          memcmp(toks[k + 1].start, toks[as].start, toks[as].length) == 0) {
        int m64 = 0;
        rc =
            msvc_tok_in_words(&toks[k], k_tu64_tys,
                              sizeof(k_tu64_tys) / sizeof(k_tu64_tys[0]), &m64);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (m64) {
          *out_is_64 = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }

  cur_sc = sem_env->global_scope;
  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[as], &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ety[0] = '\0';
  rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, &toks[as], ae - as,
                                CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                &etn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!etn && strchr(ety, '*') == NULL) {
    static const char *const k_i64_tys[] = {
        "intptr_t", "uintptr_t",  "ptrdiff_t", "size_t",   "ssize_t", "SSIZE_T",
        "time_t",   "__time64_t", "int64_t",   "uint64_t", "__int64"};
    size_t ti;
    for (ti = 0; ti < sizeof(k_i64_tys) / sizeof(k_i64_tys[0]); ti++) {
      if (strstr(ety, k_i64_tys[ti]) != NULL) {
        *out_is_64 = 1;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/** @brief Checks whether non-NUL character `c` is in ASCII set `set`. */
#define MSVC_CHAR_IN_SET(c, set)                                               \
  (((c) != '\0') & (strchr((set), (unsigned char)(c)) != NULL))

/**
 * @brief Checks if `callee_tok` (with format string at 0-based call argument
 * `fmt_arg_pos`) is a `*printf` function, a known printf-style logger
 * (`serverLog`, `RedisModule_Log`, etc.), or a TU-declared variadic `...`
 * function whose `fmt_arg_pos`-th parameter immediately precedes `...`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] callee_tok Callee identifier token.
 * @param[in] fmt_arg_pos 0-based argument index of candidate format string.
 * @param[out] out_is_pf Set to 1 if printf-like format call.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_printf_or_logger_call(
    const cdd_token_t *toks, size_t total, const cdd_token_t *callee_tok,
    size_t fmt_arg_pos, int *out_is_pf) {
  static const char *const k_log_fns[] = {"serverLog",
                                          "_serverLog",
                                          "RedisModule_Log",
                                          "ValkeyModule_Log",
                                          "RM_Log",
                                          "VM_Log",
                                          "RedisModule_ReplyWithErrorFormat",
                                          "ValkeyModule_ReplyWithErrorFormat",
                                          "syslog",
                                          "err",
                                          "errx",
                                          "warn",
                                          "warnx",
                                          "serverPanic",
                                          "_serverPanic"};
  int in_log = 0;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_pf = 0;
  if (callee_tok->length >= 6 &&
      memcmp(callee_tok->start + callee_tok->length - 6, "printf", 6) == 0) {
    *out_is_pf = 1;
    return CDD_C_SUCCESS;
  }
  rc = msvc_tok_in_words(callee_tok, k_log_fns,
                         sizeof(k_log_fns) / sizeof(k_log_fns[0]), &in_log);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (in_log) {
    *out_is_pf = 1;
    return CDD_C_SUCCESS;
  }
  /* Check TU declarations `callee_tok(p0, ..., p_fmt, ...)` for `...` at
     parameter position `fmt_arg_pos + 1` */
  for (k = 0; k + 4 < total; k++) {
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
        toks[k].length == callee_tok->length &&
        memcmp(toks[k].start, callee_tok->start, callee_tok->length) == 0 &&
        toks[k + 1].kind == CDD_TOKEN_LPAREN) {
      int pd = 1;
      size_t pk;
      size_t commas = 0;
      for (pk = k + 2; pk < total && pd > 0; pk++) {
        if (toks[pk].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (toks[pk].kind == CDD_TOKEN_RPAREN)
          pd--;
        else if (pd == 1 && toks[pk].kind == CDD_TOKEN_COMMA)
          commas++;
        else if (pd == 1 && toks[pk].kind == CDD_TOKEN_DOT && pk + 2 < total &&
                 toks[pk + 1].kind == CDD_TOKEN_DOT &&
                 toks[pk + 2].kind == CDD_TOKEN_DOT) {
          if (commas == fmt_arg_pos + 1) {
            *out_is_pf = 1;
            return CDD_C_SUCCESS;
          }
          break;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `*printf` and printf-logger single-`l` `%...l{d,i,u,x,X}`
 * format specifiers using compiler-guarded `__AWM_PRI{d,i,u,x,X}64` macros
 * (`#if defined(_MSC_VER)` `"%I64*"` vs `"%ll*"`) and `(__awm_i64_t)` /
 * `(__awm_u64_t)` argument casts when the matching argument is 64-bit on LLP64
 * (`C4477`, compatible with MSVC 2005 `msvcrt`, MSVC 2022/2026 UCRT, GCC,
 * Clang, and MinGW).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fmt_idx Token index of format string literal.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] tt_fields Recorded `GLOBALS(...)` fields.
 * @param[in] num_tt_fields Number of `tt_fields` entries.
 * @param[in] tainted_vars Recorded pointer-tainted variables.
 * @param[in] num_tainted_vars Number of `tainted_vars` entries.
 * @param[in] tainted_flds Recorded pointer-tainted struct fields.
 * @param[in] num_tainted_flds Number of `tainted_flds` entries.
 * @param[in,out] io_needs_fmt64 Set to 1 when `__AWM_FMT64_DEFINED` is needed.
 * @param[out] out_rewrote Set to 1 if any `%...l*` specifier was upgraded.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_port_rewrite_llp64_printf(
    cdd_cst_tree_t *tree, size_t fmt_idx,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const struct msvc_tt_field_t *tt_fields,
    size_t num_tt_fields, const struct msvc_tainted_var_t *tainted_vars,
    size_t num_tainted_vars, const struct msvc_tainted_fld_t *tainted_flds,
    size_t num_tainted_flds, int *io_needs_fmt64, int *out_rewrote) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t scan;
  int bpd = 0;
  size_t fmt_arg_pos = 0;
  int is_printf_call = 0;
  size_t arg_s[16];
  size_t arg_e[16];
  size_t n_args = 0;
  size_t k;
  int apd = 0;
  size_t cur_as;
  const char *fsrc;
  size_t flen;
  char nfmt[512];
  size_t nw = 0;
  size_t fp = 0;
  size_t arg_m = 0;
  int changed = 0;
  cdd_c_error_t rc;

  *out_rewrote = 0;
  if (fmt_idx == 0 || fmt_idx + 2 >= total ||
      toks[fmt_idx + 1].kind != CDD_TOKEN_COMMA ||
      toks[fmt_idx].length >= 200) {
    return CDD_C_SUCCESS;
  }

  /* Verify enclosing call callee is `*printf`, logger, or variadic `...` */
  scan = fmt_idx - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_LPAREN) {
      if (bpd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER) {
          rc = msvc_is_printf_or_logger_call(toks, total, &toks[scan - 1],
                                             fmt_arg_pos, &is_printf_call);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        break;
      }
      bpd--;
    } else if (sk == CDD_TOKEN_RPAREN) {
      bpd++;
    } else if (bpd == 0 && sk == CDD_TOKEN_COMMA) {
      fmt_arg_pos++;
    } else if (bpd == 0 && (sk == CDD_TOKEN_SEMICOLON ||
                            sk == CDD_TOKEN_LBRACE || sk == CDD_TOKEN_RBRACE)) {
      break;
    }
    if (scan == 0)
      break;
    scan--;
  }
  if (!is_printf_call)
    return CDD_C_SUCCESS;

  /* Collect variadic argument spans following `fmt_idx + 1` (`,`) */
  cur_as = fmt_idx + 2;
  for (k = cur_as; k < total; k++) {
    enum cdd_token_kind_t kk = toks[k].kind;
    if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
      apd++;
    } else if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
      if (apd == 0) {
        if (kk == CDD_TOKEN_RPAREN && k > cur_as && n_args < 16) {
          arg_s[n_args] = cur_as;
          arg_e[n_args] = k;
          n_args++;
        }
        break;
      }
      apd--;
    } else if (apd == 0 && kk == CDD_TOKEN_COMMA) {
      if (k > cur_as && n_args < 16) {
        arg_s[n_args] = cur_as;
        arg_e[n_args] = k;
        n_args++;
      }
      cur_as = k + 1;
    }
  }
  if (n_args == 0)
    return CDD_C_SUCCESS;

  /* `toks[fmt_idx]` is a `CDD_TOKEN_STRING` ending with `'"'`, so `fsrc[flen-1]
     == '"'` acts as an in-bounds sentinel throughout `%` specifier parsing. */
  fsrc = (const char *)toks[fmt_idx].start;
  flen = toks[fmt_idx].length;
  while (fp < flen) {
    if (fsrc[fp] != '%') {
      nfmt[nw++] = fsrc[fp++];
      continue;
    }
    if (fsrc[fp + 1] == '%') {
      nfmt[nw++] = '%';
      nfmt[nw++] = '%';
      fp += 2;
      continue;
    }
    nfmt[nw++] = fsrc[fp++];
    /* Flags */
    while (MSVC_CHAR_IN_SET(fsrc[fp], "-+ #0")) {
      nfmt[nw++] = fsrc[fp++];
    }
    /* Width */
    if (fsrc[fp] == '*') {
      nfmt[nw++] = fsrc[fp++];
      arg_m++;
    } else {
      while (isdigit((unsigned char)fsrc[fp]))
        nfmt[nw++] = fsrc[fp++];
    }
    /* Precision */
    if (fsrc[fp] == '.') {
      nfmt[nw++] = fsrc[fp++];
      if (fsrc[fp] == '*') {
        nfmt[nw++] = fsrc[fp++];
        arg_m++;
      } else {
        while (isdigit((unsigned char)fsrc[fp]))
          nfmt[nw++] = fsrc[fp++];
      }
    }
    /* Length modifier */
    {
      int single_l = 0;
      if (fsrc[fp] == 'l' && fsrc[fp + 1] == 'l') {
        nfmt[nw++] = fsrc[fp++];
        nfmt[nw++] = fsrc[fp++];
      } else if (fsrc[fp] == 'l') {
        single_l = 1;
        nfmt[nw++] = fsrc[fp++];
      } else if (fsrc[fp] == 'h' && fsrc[fp + 1] == 'h') {
        nfmt[nw++] = fsrc[fp++];
        nfmt[nw++] = fsrc[fp++];
      } else if (MSVC_CHAR_IN_SET(fsrc[fp], "hztjL")) {
        nfmt[nw++] = fsrc[fp++];
      }
      if (fsrc[fp] != '"') {
        char conv = fsrc[fp];
        size_t cur_m = arg_m++;
        if (single_l && MSVC_CHAR_IN_SET(conv, "diuxX") && cur_m < n_args) {
          int is_64 = 0;
          rc = msvc_is_llp64_64bit_int_arg(
              toks, total, arg_s[cur_m], arg_e[cur_m], fn_ranges, num_fns,
              sem_env, tt_fields, num_tt_fields, tainted_vars, num_tainted_vars,
              tainted_flds, num_tainted_flds, &is_64);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_64) {
            char abuf[160];
            char cbuf[208];
            const char *pri_mac = "__AWM_PRIu64";
            const char *cast_ty = "__awm_u64_t";
            if (conv == 'd') {
              pri_mac = "__AWM_PRId64";
              cast_ty = "__awm_i64_t";
            } else if (conv == 'i') {
              pri_mac = "__AWM_PRIi64";
              cast_ty = "__awm_i64_t";
            } else if (conv == 'x') {
              pri_mac = "__AWM_PRIx64";
            } else if (conv == 'X') {
              pri_mac = "__AWM_PRIX64";
            }
            /* Replace trailing `'l'` written to `nfmt[nw - 1]` with string-
               concatenated `" __AWM_PRI*64 "` */
            nw--;
            fp++;
            if (fp + 1 == flen) {
              nw += (size_t)CDD_SNPRINTF(nfmt + nw, sizeof(nfmt) - nw, "\" %s",
                                         pri_mac);
              fp++;
            } else {
              nw += (size_t)CDD_SNPRINTF(nfmt + nw, sizeof(nfmt) - nw,
                                         "\" %s \"", pri_mac);
            }
            rc = msvc_slice_tokens(toks, arg_s[cur_m], arg_e[cur_m], abuf,
                                   sizeof(abuf));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(cbuf, sizeof(cbuf), "(%s)(%s)", cast_ty, abuf);
            rc = msvc_replace_token_span(tree, arg_s[cur_m], arg_e[cur_m] - 1,
                                         cbuf);
            if (rc != CDD_C_SUCCESS)
              return rc;
            *io_needs_fmt64 = 1;
            changed = 1;
            continue;
          }
        }
        nfmt[nw++] = fsrc[fp++];
      }
    }
  }
  nfmt[nw] = '\0';

  if (changed) {
    const char *ps = NULL;
    rc = cdd_pool_string_safe(tree, nfmt, &ps);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &toks[fmt_idx], CDD_TOKEN_STRING, ps,
                                 strlen(ps));
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_rewrote = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Case-insensitive ASCII substring check on a bounded buffer.
 *
 * @param[in] hay Buffer to scan.
 * @param[in] hay_len Length of @p hay.
 * @param[in] needle Null-terminated ASCII needle.
 * @param[out] out_found Written as 1 if @p needle occurs in @p hay, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_str_icontains(const char *hay,
                                                   size_t hay_len,
                                                   const char *needle,
                                                   int *out_found) {
  size_t nlen;
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Unwraps balanced outer grouping parentheses `((expr)) -> expr` on a
 * half-open token slice `[*io_s, *io_e)`.
 *
 * @param[in] toks Base token array.
 * @param[in,out] io_s Inclusive start token index.
 * @param[in,out] io_e Exclusive end token index.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_unwrap_outer_parens(const cdd_token_t *toks, size_t *io_s, size_t *io_e) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Matches a 64-bit integer type/keyword token (`sizeof`, `size_t`,
 * `uintptr_t`, `intptr_t`, `uint64_t`, `int64_t`, `ptrdiff_t`) and returns its
 * width kind (`3..7`, or `0` if unmatched).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_kind Receives `3..7` on match, else `0`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_tok_64bit_ctx_kind(const cdd_token_t *tok,
                                                        int *out_kind) {
  static const struct {
    const char *name;
    int kind;
  } k_t64[] = {{"sizeof", 3},   {"size_t", 3},   {"uintptr_t", 4},
               {"intptr_t", 5}, {"uint64_t", 6}, {"int64_t", 7},
               {"ptrdiff_t", 7}};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_kind = 0;
  for (k = 0; k < sizeof(k_t64) / sizeof(k_t64[0]); k++) {
    if (strlen(k_t64[k].name) == tok->length &&
        memcmp(tok->start, k_t64[k].name, tok->length) == 0) {
      *out_kind = k_t64[k].kind;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Matches a parenthesized single-`long` cast specifier (in any valid
 * ISO C specifier order) inside raw `#define` macro text, rejecting `long long`
 * and pointer casts `(long *)`.
 *
 * @param[in] s Macro text buffer.
 * @param[in] len Length of @p s.
 * @param[in] lp_pos Index of `'('` in @p s.
 * @param[out] out_rp_pos Index of matching `')'` when matched.
 * @param[out] out_is_unsigned Written as 1 when `unsigned` is present, else 0.
 * @param[out] out_matched Written as 1 when `[lp_pos..rp_pos]` is a single
 * `long` integer cast, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_match_str_long_cast(
    const char *s, size_t len, size_t lp_pos, size_t *out_rp_pos,
    int *out_is_unsigned, int *out_matched) {
  size_t p;
  int n_long = 0;
  int n_unsigned = 0;
  int n_signed = 0;
  int n_int = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_rp_pos = lp_pos;
  *out_is_unsigned = 0;
  *out_matched = 0;
  p = lp_pos + 1;
  while (p < len) {
    unsigned char uc = (unsigned char)s[p];
    if (isspace(uc) ||
        (s[p] == '\\' && p + 1 < len && isspace((unsigned char)s[p + 1]))) {
      p++;
      continue;
    }
    if (s[p] == ')')
      break;
    if (isalpha(uc) || s[p] == '_') {
      size_t ws = p;
      size_t wl;
      while (p < len && (isalnum((unsigned char)s[p]) || s[p] == '_')) {
        p++;
      }
      wl = p - ws;
      if (wl == 4 && memcmp(s + ws, "long", 4) == 0)
        n_long++;
      else if (wl == 8 && memcmp(s + ws, "unsigned", 8) == 0)
        n_unsigned++;
      else if (wl == 6 && memcmp(s + ws, "signed", 6) == 0)
        n_signed++;
      else if (wl == 3 && memcmp(s + ws, "int", 3) == 0)
        n_int++;
      else
        return CDD_C_SUCCESS;
    } else {
      return CDD_C_SUCCESS;
    }
  }
  if (p < len && n_long == 1 && (n_unsigned + n_signed) <= 1 && n_int <= 1) {
    *out_rp_pos = p;
    *out_is_unsigned = (n_unsigned == 1) ? 1 : 0;
    *out_matched = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites LLP64 pointer-truncating `(long)` / `(unsigned long)` (in any
 * ISO C specifier order) casts across single- and multi-line `#define` tokens,
 * including `(void *)(unsigned long)<ident>`, `((Type *)(long)1)`, and
 * function-like pointer/alignment macros `#define ALIGN(ptr, type) ...`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ptk `#define` token to inspect and rewrite in place.
 * @param[in,out] io_needs_stdint Set to 1 if `intptr_t`/`uintptr_t` is emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_define_llp64_casts(
    cdd_cst_tree_t *tree, cdd_token_t *ptk, int *io_needs_stdint) {
  static const char *const k_short_ptr_p[] = {"p", "str", "buf", "base"};
  const char *s;
  size_t len;
  size_t pos = 0;
  size_t mname_s = 0;
  size_t mname_l = 0;
  size_t param_s = 0;
  size_t param_e = 0;
  int macro_is_ptr_like = 0;
  size_t body_s = 0;
  size_t hit_cnt = 0;
  char *out_b = NULL;
  size_t out_cap;
  size_t out_pos = 0;
  size_t last_copy = 0;
  void *raw_out = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  s = (const char *)ptk->start;
  len = ptk->length;

  /* Parse `#` + `define` + `<NAME>` + optional `(<params>)` */
  while (isspace((unsigned char)s[pos]) || s[pos] == '#')
    pos++;
  pos += 6;
  while (pos < len && isspace((unsigned char)s[pos]))
    pos++;
  mname_s = pos;
  while (pos < len && (isalnum((unsigned char)s[pos]) || s[pos] == '_')) {
    pos++;
  }
  mname_l = pos - mname_s;
  if (mname_l > 0) {
    int has_al = 0;
    int has_pt = 0;
    int has_ad = 0;
    rc = msvc_str_icontains(s + mname_s, mname_l, "align", &has_al);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_str_icontains(s + mname_s, mname_l, "ptr", &has_pt);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_str_icontains(s + mname_s, mname_l, "addr", &has_ad);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_al || has_pt || has_ad)
      macro_is_ptr_like = 1;
  }

  if (pos < len && s[pos] == '(') {
    pos++;
    param_s = pos;
    while (pos < len && s[pos] != ')')
      pos++;
    param_e = pos;
    if (pos < len)
      pos++;
  }
  body_s = pos;
  if (body_s >= len)
    return CDD_C_SUCCESS;

  out_cap = len * 3 + 64;
  rc = gnu_malloc(out_cap, &raw_out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  out_b = (char *)raw_out;

  pos = body_s;
  while (pos < len) {
    char c = s[pos];
    if (c == '"' || c == '\'') {
      char q = c;
      pos++;
      while (pos < len && s[pos] != q) {
        if (s[pos] == '\\' && pos + 1 < len)
          pos += 2;
        else
          pos++;
      }
      if (pos < len)
        pos++;
      continue;
    }
    if (c == '/' && pos + 1 < len && s[pos + 1] == '*') {
      pos += 2;
      while (pos + 1 < len && !(s[pos] == '*' && s[pos + 1] == '/'))
        pos++;
      pos = (pos + 1 < len) ? (pos + 2) : len;
      continue;
    }
    if (c == '(') {
      size_t rp = 0;
      int is_u = 0;
      int matched = 0;
      rc = msvc_match_str_long_cast(s, len, pos, &rp, &is_u, &matched);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_b);
        return rc;
      }
      if (matched) {
        int do_widen = 0;
        /* Check A: preceded by a pointer cast `(<Type> *)` */
        {
          size_t bp = pos;
          while (bp > body_s &&
                 (isspace((unsigned char)s[bp - 1]) || s[bp - 1] == '\\')) {
            bp--;
          }
          if (bp > body_s && s[bp - 1] == ')') {
            size_t star_chk = bp - 1;
            while (star_chk > body_s &&
                   isspace((unsigned char)s[star_chk - 1])) {
              star_chk--;
            }
            if (star_chk > body_s && s[star_chk - 1] == '*') {
              do_widen = 1;
            }
          }
        }
        /* Check B: operand is `&...`, `"..."`, `NULL`, or pointer macro arg */
        if (!do_widen) {
          size_t op = rp + 1;
          while (op < len && (isspace((unsigned char)s[op]) || s[op] == '\\' ||
                              s[op] == '(')) {
            op++;
          }
          if (op < len) {
            if ((s[op] == '&' && (op + 1 >= len || s[op + 1] != '&')) ||
                s[op] == '"') {
              do_widen = 1;
            } else if (isalpha((unsigned char)s[op]) || s[op] == '_') {
              size_t ws = op;
              size_t wl;
              while (op < len &&
                     (isalnum((unsigned char)s[op]) || s[op] == '_')) {
                op++;
              }
              wl = op - ws;
              if (wl == 4 && memcmp(s + ws, "NULL", 4) == 0) {
                do_widen = 1;
              } else {
                size_t pp = param_s;
                while (pp < param_e) {
                  if (isalnum((unsigned char)s[pp]) || s[pp] == '_') {
                    size_t pws = pp;
                    size_t pwl;
                    while (pp < param_e &&
                           (isalnum((unsigned char)s[pp]) || s[pp] == '_')) {
                      pp++;
                    }
                    pwl = pp - pws;
                    if (pwl == wl && memcmp(s + pws, s + ws, wl) == 0) {
                      int hp = 0;
                      int ha = 0;
                      size_t spk;
                      rc = msvc_str_icontains(s + ws, wl, "ptr", &hp);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(out_b);
                        return rc;
                      }
                      rc = msvc_str_icontains(s + ws, wl, "addr", &ha);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(out_b);
                        return rc;
                      }
                      if (hp || ha || macro_is_ptr_like)
                        do_widen = 1;
                      for (spk = 0; spk < 4; spk++) {
                        if (strlen(k_short_ptr_p[spk]) == wl &&
                            memcmp(s + ws, k_short_ptr_p[spk], wl) == 0) {
                          do_widen = 1;
                        }
                      }
                      break;
                    }
                  } else {
                    pp++;
                  }
                }
              }
            }
          }
        }
        if (do_widen) {
          const char *repl_t = is_u ? "(uintptr_t)" : "(intptr_t)";
          size_t rl = strlen(repl_t);
          size_t chunk_l = pos - last_copy;
          memcpy(out_b + out_pos, s + last_copy, chunk_l);
          out_pos += chunk_l;
          memcpy(out_b + out_pos, repl_t, rl);
          out_pos += rl;
          last_copy = rp + 1;
          pos = rp + 1;
          hit_cnt++;
          continue;
        }
      }
    }
    pos++;
  }

  if (hit_cnt > 0) {
    const char *pooled_d = NULL;
    size_t tail_l = len - last_copy;
    memcpy(out_b + out_pos, s + last_copy, tail_l);
    out_pos += tail_l;
    out_b[out_pos] = '\0';
    *io_needs_stdint = 1;
    rc = cdd_pool_string_safe(tree, out_b, &pooled_d);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(out_b);
      return rc;
    }
    C_CDD_FREE(out_b);
    return replace_token_with_text(tree, ptk, ptk->kind, pooled_d,
                                   strlen(pooled_d));
  }

  C_CDD_FREE(out_b);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if an identifier names a known POSIX/Win32/Redis opaque pointer
 * typedef (whose variables lack an explicit `*` at their declaration site).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ptr_td Written as 1 if opaque pointer typedef, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_opaque_ptr_typedef_name(const cdd_token_t *tok, int *out_is_ptr_td) {
  static const char *const k_ptr_tds[] = {
      "pthread_t", "sds",    "caddr_t", "HANDLE",  "HMODULE",
      "HINSTANCE", "HWND",   "PVOID",   "LPVOID",  "LPCVOID",
      "LPSTR",     "LPCSTR", "LPWSTR",  "LPCWSTR", "va_list"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr_td = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER || tok->length == 0)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_ptr_tds) / sizeof(k_ptr_tds[0]); k++) {
    if (strlen(k_ptr_tds[k]) == tok->length &&
        memcmp(tok->start, k_ptr_tds[k], tok->length) == 0) {
      *out_is_ptr_td = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Fallback pointer operand detector for `C4311` `(long)<ptr>` casts
 * covering unparsed external pointer typedefs (`FILE *fp`, `pthread_t tid`,
 * `sds s`), TU-declared pointer-returning functions (`getMcontextEip`), and
 * cross-header struct pointer fields (`robj::ptr`, `listNode::value`,
 * `Dl_info::dli_saddr`, `dli_fbase`, `sival_ptr`, `iov_base`).
 *
 * @param[in] toks Base token array.
 * @param[in] n_toks Total number of tokens.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] op_s Start index of cast operand.
 * @param[in] op_e End index (exclusive) of cast operand.
 * @param[out] out_is_ptr Written as 1 if operand is a pointer, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_opaque_or_xhdr_ptr_operand(
    const cdd_token_t *toks, size_t n_toks,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t op_s,
    size_t op_e, int *out_is_ptr) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr = 0;

  /* Unwrap outer parentheses `(fp)` -> `fp` */
  rc = msvc_unwrap_outer_parens(toks, &op_s, &op_e);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Case 1: Single variable `tid` / `s` / `h` declared with an opaque pointer
     typedef (`pthread_t tid`, `sds s`, `HANDLE h`) */
  if (op_e == op_s + 1 && toks[op_s].kind == CDD_TOKEN_IDENTIFIER) {
    const cdd_token_t *id_t = &toks[op_s];
    size_t fn_id = 0;
    size_t scan_s = 0;
    size_t k;
    rc = msvc_get_fn_id_at(fn_ranges, num_fns, op_s, &fn_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fn_id > 0)
      scan_s = fn_ranges[fn_id - 1].start_tok;
    for (k = (scan_s > 0 ? scan_s : 1); k < op_s; k++) {
      if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
          toks[k].length == id_t->length &&
          memcmp(toks[k].start, id_t->start, id_t->length) == 0 &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
          (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
           toks[k + 1].kind == CDD_TOKEN_ASSIGN ||
           toks[k + 1].kind == CDD_TOKEN_COMMA ||
           toks[k + 1].kind == CDD_TOKEN_RPAREN)) {
        int is_ptd = 0;
        rc = msvc_is_opaque_ptr_typedef_name(&toks[k - 1], &is_ptd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ptd) {
          *out_is_ptr = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  /* Case 2: Call `fn(...)` returning opaque pointer typedef or `getMcontextEip`
   */
  if (op_s + 3 <= op_e && toks[op_s].kind == CDD_TOKEN_IDENTIFIER &&
      toks[op_s + 1].kind == CDD_TOKEN_LPAREN &&
      toks[op_e - 1].kind == CDD_TOKEN_RPAREN) {
    const cdd_token_t *fn_t = &toks[op_s];
    size_t k;
    if (fn_t->length == 14 && memcmp(fn_t->start, "getMcontextEip", 14) == 0) {
      *out_is_ptr = 1;
      return CDD_C_SUCCESS;
    }
    for (k = 1; k + 2 < n_toks; k++) {
      if (k != op_s && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
          toks[k].length == fn_t->length &&
          memcmp(toks[k].start, fn_t->start, fn_t->length) == 0 &&
          toks[k + 1].kind == CDD_TOKEN_LPAREN &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
        int is_ptd = 0;
        rc = msvc_is_opaque_ptr_typedef_name(&toks[k - 1], &is_ptd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ptd) {
          *out_is_ptr = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  /* Case 3: Cross-header struct pointer member (`o->ptr`, `ln->value`,
     `info.dli_saddr`, `dli_fbase`, `sival_ptr`, `iov_base`) */
  if (op_e >= op_s + 3 && toks[op_s].kind != CDD_TOKEN_STAR &&
      (toks[op_e - 2].kind == CDD_TOKEN_ARROW ||
       toks[op_e - 2].kind == CDD_TOKEN_DOT) &&
      toks[op_e - 1].kind == CDD_TOKEN_IDENTIFIER) {
    static const char *const k_xhdr_ptr_flds[] = {
        "ptr",       "value",     "dli_saddr", "dli_fbase",
        "dli_fname", "dli_sname", "sival_ptr", "iov_base"};
    const cdd_token_t *mft = &toks[op_e - 1];
    size_t fi;
    int matched_name = 0;
    for (fi = 0; fi < sizeof(k_xhdr_ptr_flds) / sizeof(k_xhdr_ptr_flds[0]);
         fi++) {
      if (strlen(k_xhdr_ptr_flds[fi]) == mft->length &&
          memcmp(mft->start, k_xhdr_ptr_flds[fi], mft->length) == 0) {
        matched_name = 1;
        break;
      }
    }
    if (matched_name) {
      /* Verify no TU-local struct/union defines `<mft>` as a scalar integer */
      size_t si;
      int tu_scalar_fld = 0;
      for (si = 0; si + 3 < n_toks && !tu_scalar_fld; si++) {
        if ((toks[si].kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (toks[si].length == 5 &&
              memcmp(toks[si].start, "union", 5) == 0)) &&
            (toks[si + 1].kind == CDD_TOKEN_LBRACE ||
             toks[si + 2].kind == CDD_TOKEN_LBRACE)) {
          size_t lb =
              (toks[si + 1].kind == CDD_TOKEN_LBRACE) ? (si + 1) : (si + 2);
          size_t fk = lb + 1;
          int sbd = 1;
          while (fk < n_toks && sbd > 0) {
            if (toks[fk].kind == CDD_TOKEN_LBRACE)
              sbd++;
            else if (toks[fk].kind == CDD_TOKEN_RBRACE)
              sbd--;
            else if (toks[fk].kind == CDD_TOKEN_IDENTIFIER &&
                     toks[fk].length == mft->length &&
                     memcmp(toks[fk].start, mft->start, mft->length) == 0 &&
                     (toks[fk + 1].kind == CDD_TOKEN_SEMICOLON ||
                      toks[fk + 1].kind == CDD_TOKEN_COLON)) {
              if (toks[fk - 1].kind != CDD_TOKEN_STAR) {
                int is_ptd = 0;
                rc = msvc_is_opaque_ptr_typedef_name(&toks[fk - 1], &is_ptd);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_ptd)
                  tu_scalar_fld = 1;
              }
            }
            fk++;
          }
          si = fk - 1;
        }
      }
      if (!tu_scalar_fld)
        *out_is_ptr = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Propagates 1-hop pointer-width arithmetic taint across `[unsigned]
 * long` assignments/initializers (`unsigned long next = ((uintptr_t)eip + sz) &
 * ...; unsigned long end = next + 64;`), ensuring chained address variables
 * widen to `uintptr_t`/`intptr_t` before `printf` and declaration passes.
 *
 * @param[in] toks Base token array.
 * @param[in] n_toks Total token count.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] sem_env Semantic scope environment.
 * @param[in,out] io_tainted_vars Dynamic tainted-variable array.
 * @param[in,out] io_num_tainted_vars Count of tainted variables.
 * @param[in,out] io_cap_tainted_vars Capacity of tainted variables.
 * @param[in,out] io_static_params Dynamic static-pointer-parameter array.
 * @param[in,out] io_num_static_params Count of widened static params.
 * @param[in,out] io_cap_static_params Capacity of widened static params.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_propagate_1hop_llp64_taint(
    const cdd_token_t *toks, size_t n_toks,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, struct msvc_tainted_var_t **io_tainted_vars,
    size_t *io_num_tainted_vars, size_t *io_cap_tainted_vars,
    struct msvc_static_ptr_param_t **io_static_params,
    size_t *io_num_static_params, size_t *io_cap_static_params) {
  int pass;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (pass = 0; pass < 2; pass++) {
    size_t before_cnt = *io_num_tainted_vars;
    size_t k;
    for (k = 1; k + 2 < n_toks; k++) {
      if (toks[k].kind == CDD_TOKEN_ASSIGN &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
          !(k >= 2 && (toks[k - 2].kind == CDD_TOKEN_DOT ||
                       toks[k - 2].kind == CDD_TOKEN_ARROW ||
                       toks[k - 2].kind == CDD_TOKEN_STAR))) {
        const cdd_token_t *lhs_t = &toks[k - 1];
        struct msvc_var_scope_t lhs_sc;
        size_t rk = k + 1;
        int rpd = 0;
        int rhs_has_iptr = 0;
        int rhs_is_bool_or_narrow = 0;

        /* Skip if `=` is actually `+=`, `&=`, etc. (still ok to inspect, or
           `==` which is CDD_TOKEN_EQ anyway). If narrowed `(long)(intptr_t)`,
           skip propagation. */
        if (k + 4 < n_toks && toks[k + 1].kind == CDD_TOKEN_LPAREN &&
            ((toks[k + 2].length == 4 &&
              memcmp(toks[k + 2].start, "long", 4) == 0) ||
             (toks[k + 2].length == 8 &&
              memcmp(toks[k + 2].start, "unsigned", 8) == 0 &&
              toks[k + 3].length == 4 &&
              memcmp(toks[k + 3].start, "long", 4) == 0) ||
             toks[k + 2].kind == CDD_TOKEN_KEYWORD_INT)) {
          rhs_is_bool_or_narrow = 1;
        }

        while (rk < n_toks && !rhs_is_bool_or_narrow) {
          const cdd_token_t *rt = &toks[rk];
          if (rt->kind == CDD_TOKEN_LPAREN || rt->kind == CDD_TOKEN_LBRACKET) {
            /* Skip function call argument lists `fn(...)` and `sizeof(...)` */
            if (rk > k + 1 && toks[rk - 1].kind == CDD_TOKEN_IDENTIFIER) {
              int cpd = 1;
              rk++;
              while (rk < n_toks && cpd > 0) {
                if (toks[rk].kind == CDD_TOKEN_LPAREN ||
                    toks[rk].kind == CDD_TOKEN_LBRACKET)
                  cpd++;
                else if (toks[rk].kind == CDD_TOKEN_RPAREN ||
                         toks[rk].kind == CDD_TOKEN_RBRACKET)
                  cpd--;
                rk++;
              }
              continue;
            }
            rpd++;
          } else if (rt->kind == CDD_TOKEN_RPAREN ||
                     rt->kind == CDD_TOKEN_RBRACKET) {
            if (rpd == 0)
              break;
            rpd--;
          } else if (rpd == 0 && (rt->kind == CDD_TOKEN_SEMICOLON ||
                                  rt->kind == CDD_TOKEN_COMMA)) {
            break;
          } else if (rpd == 0 &&
                     (rt->kind == CDD_TOKEN_EQ || rt->kind == CDD_TOKEN_NEQ ||
                      ((rt->kind == CDD_TOKEN_LT || rt->kind == CDD_TOKEN_GT) &&
                       !(rk + 1 < n_toks && toks[rk + 1].kind == rt->kind &&
                         toks[rk + 1].leading_trivia == NULL) &&
                       toks[rk - 1].kind != rt->kind))) {
            rhs_is_bool_or_narrow = 1;
            break;
          }
          if ((rt->length == 8 && memcmp(rt->start, "intptr_t", 8) == 0) ||
              (rt->length == 9 && memcmp(rt->start, "uintptr_t", 9) == 0)) {
            rhs_has_iptr = 1;
          } else if (rt->kind == CDD_TOKEN_IDENTIFIER && *io_num_tainted_vars) {
            struct msvc_var_scope_t r_sc;
            size_t tv;
            rc = msvc_resolve_var_scope(toks, n_toks, fn_ranges, num_fns, rk,
                                        rt, &r_sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (r_sc.found_scope) {
              for (tv = 0; tv < *io_num_tainted_vars; tv++) {
                if ((*io_tainted_vars)[tv].is_ptr_slot == 0 &&
                    (*io_tainted_vars)[tv].fn_id == r_sc.fn_id &&
                    (*io_tainted_vars)[tv].blk_start == r_sc.blk_start &&
                    strlen((*io_tainted_vars)[tv].name) == rt->length &&
                    memcmp((*io_tainted_vars)[tv].name, rt->start,
                           rt->length) == 0) {
                  rhs_has_iptr = 1;
                  break;
                }
              }
            }
          }
          rk++;
        }

        if (rhs_has_iptr && !rhs_is_bool_or_narrow) {
          rc = msvc_resolve_var_scope(toks, n_toks, fn_ranges, num_fns, k - 1,
                                      lhs_t, &lhs_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (lhs_sc.found_scope && lhs_sc.is_single_long &&
              !lhs_sc.is_ptr_slot) {
            int can_w = 0;
            rc = msvc_can_widen_var_with_static(
                toks, n_toks, fn_ranges, num_fns, sem_env, lhs_t, &lhs_sc, 0,
                io_tainted_vars, io_num_tainted_vars, io_cap_tainted_vars,
                io_static_params, io_num_static_params, io_cap_static_params,
                &can_w);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (can_w) {
              rc = msvc_add_tainted_var(
                  io_tainted_vars, io_num_tainted_vars, io_cap_tainted_vars,
                  lhs_t, lhs_sc.fn_id, lhs_sc.blk_start, lhs_sc.blk_end, 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
    if (*io_num_tainted_vars == before_cnt)
      break;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies the declared integer width of an in-scope variable (or
 * enclosing function return type) directly from `tree->base_tokens` after
 * declaration widening has already promoted tainted `long`s to
 * `intptr_t`/`uintptr_t`.
 *
 * `*out_kind`:
 *  - `0`: unknown / pointer / array / struct / float
 *  - `1`: 32-bit signed integer (`int`, `long`, `short`, `int32_t`, ...)
 *  - `2`: 32-bit unsigned integer (`unsigned`, `unsigned long`, `uint32_t`,
 * ...)
 *  - `3`: 64-bit `size_t`
 *  - `4`: 64-bit `uintptr_t`
 *  - `5`: 64-bit `intptr_t`
 *  - `6`: 64-bit `uint64_t` / `unsigned long long` / `unsigned __int64`
 *  - `7`: 64-bit `int64_t` / `long long` / `__int64` / `ssize_t` / `ptrdiff_t`
 *         / `time_t` / `off_t`
 *
 * @param[in] toks Base token array.
 * @param[in] search_s Start token index to scan from.
 * @param[in] search_e End token index (exclusive) to scan up to.
 * @param[in] ident Variable or function identifier to locate.
 * @param[in] is_fn_ret Non-zero when matching `<ret_type> ident(`.
 * @param[out] out_kind Classified width kind (`0..7`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_classify_decl_int_width(
    const cdd_token_t *toks, size_t search_s, size_t search_e,
    const cdd_token_t *ident, int is_fn_ret, int *out_kind) {
  static const struct {
    const char *name;
    int kind;
  } k_ty_map[] = {
      {"size_t", 3},  {"uintptr_t", 4}, {"intptr_t", 5},  {"uint64_t", 6},
      {"u_int64", 6}, {"int64_t", 7},   {"__int64", 7},   {"ssize_t", 7},
      {"SSIZE_T", 7}, {"idx_t", 7},     {"ptrdiff_t", 7}, {"time_t", 7},
      {"off_t", 7},   {"uint32_t", 2},  {"uint16_t", 2},  {"uint8_t", 2},
      {"DWORD", 2},   {"ULONG", 2},     {"UINT", 2},      {"int32_t", 1},
      {"int16_t", 1}, {"int8_t", 1},    {"LONG", 1},      {"INT", 1}};
  static const char *const k_cv_q[] = {"const", "volatile"};
  size_t k;
  int best_kind = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_kind = 0;

  for (k = search_s; k < search_e; k++) {
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
        toks[k].length == ident->length &&
        memcmp(toks[k].start, ident->start, ident->length) == 0) {
      enum cdd_token_kind_t nk = toks[k + 1].kind;
      size_t ts;
      size_t tk;
      int saw_star = 0;
      int n_long = 0;
      int n_unsigned = 0;
      int n_signed = 0;
      int n_int_s = 0;
      int mapped_k = 0;

      if (!(is_fn_ret || nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_ASSIGN ||
            nk == CDD_TOKEN_COMMA || nk == CDD_TOKEN_RPAREN)) {
        continue;
      }
      ts = k;
      while (ts > search_s) {
        enum cdd_token_kind_t pk = toks[ts - 1].kind;
        if (pk == CDD_TOKEN_SEMICOLON || pk == CDD_TOKEN_LBRACE ||
            pk == CDD_TOKEN_RBRACE || pk == CDD_TOKEN_LPAREN) {
          break;
        }
        if (pk == CDD_TOKEN_COMMA) {
          /* Parameter list `(TypeA a, TypeB b)` has a type token before `b`
             without `=`; multi-declarator `long a = 1, b = 2;` does not */
          if (ts < k)
            break;
        }
        ts--;
      }
      {
        size_t sp = k;
        while (sp > ts) {
          int is_cv = 0;
          rc = msvc_tok_in_words(&toks[sp - 1], k_cv_q, 2, &is_cv);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cv)
            break;
          sp--;
        }
        if (sp > ts && toks[sp - 1].kind == CDD_TOKEN_STAR)
          saw_star = 1;
      }
      if (saw_star)
        continue;

      for (tk = ts; tk < k; tk++) {
        const cdd_token_t *tt = &toks[tk];
        size_t mi;
        if (tt->kind == CDD_TOKEN_ASSIGN || tt->kind == CDD_TOKEN_COMMA ||
            tt->kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tt->length == 4 && memcmp(tt->start, "long", 4) == 0)
          n_long++;
        else if (tt->length == 8 && memcmp(tt->start, "unsigned", 8) == 0)
          n_unsigned++;
        else if (tt->length == 6 && memcmp(tt->start, "signed", 6) == 0)
          n_signed++;
        else if (tt->kind == CDD_TOKEN_KEYWORD_INT ||
                 (tt->length == 5 && memcmp(tt->start, "short", 5) == 0))
          n_int_s++;
        else {
          for (mi = 0; mi < sizeof(k_ty_map) / sizeof(k_ty_map[0]); mi++) {
            if (strlen(k_ty_map[mi].name) == tt->length &&
                memcmp(tt->start, k_ty_map[mi].name, tt->length) == 0) {
              mapped_k = k_ty_map[mi].kind;
              if (mapped_k == 7 && n_unsigned > 0)
                mapped_k = 6;
              break;
            }
          }
        }
      }

      if (mapped_k >= 3)
        best_kind = mapped_k;
      else if (n_long >= 2)
        best_kind = (n_unsigned > 0) ? 6 : 7;
      else if (mapped_k != 0)
        best_kind = mapped_k;
      else if (n_long == 1 || n_int_s > 0 || n_unsigned > 0 || n_signed > 0)
        best_kind = (n_unsigned > 0) ? 2 : 1;
    }
  }
  *out_kind = best_kind;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves a variable's integer width classification (`0..7`) at usage
 * site @p tok_idx (searching enclosing function first, then file-scope
 * declarations before @p tok_idx).
 *
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] tok_idx Usage site token index.
 * @param[in] ident Identifier token.
 * @param[out] out_kind Classified width kind (`0..7`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_var_int_width(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, size_t tok_idx, const cdd_token_t *ident, int *out_kind) {
  size_t fn_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_kind = 0;
  rc = msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, &fn_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (fn_id > 0) {
    size_t fs = fn_ranges[fn_id - 1].start_tok;
    rc = msvc_classify_decl_int_width(toks, fs, tok_idx, ident, 0, out_kind);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_kind != 0)
      return CDD_C_SUCCESS;
  }
  /* File-scope search (`brace_depth == 0`) */
  {
    size_t k;
    int bd = 0;
    for (k = 0; k < tok_idx; k++) {
      if (toks[k].kind == CDD_TOKEN_LBRACE)
        bd++;
      else if (toks[k].kind == CDD_TOKEN_RBRACE && bd > 0)
        bd--;
      else if (bd == 0 && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
               toks[k].length == ident->length &&
               memcmp(toks[k].start, ident->start, ident->length) == 0) {
        size_t gs = k;
        while (gs > 0 && toks[gs - 1].kind != CDD_TOKEN_SEMICOLON &&
               toks[gs - 1].kind != CDD_TOKEN_RBRACE) {
          gs--;
        }
        rc = msvc_classify_decl_int_width(toks, gs, k + 1, ident, 0, out_kind);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*out_kind != 0)
          return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Widens `C4319` 32-bit `& ~(<mask>)` zero-extending bitwise-NOT masks
 * on 64-bit operands, `C4312` 32-bit integer/literal-to-pointer casts
 * (`(void *)0xdeadbeef`, `(void *)(current_dict_used)`), and `C4334` 32-bit
 * shift literals (`1 << bits`, `1U << bits`, `1L << bits`, `1UL << bits`) in
 * 64-bit contexts.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] sem_env Semantic scope environment.
 * @param[in,out] io_needs_stdint Set to 1 if `<stdint.h>` types are emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_widen_c4319_c4312_c4334(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, cdd_cst_scope_env_t *sem_env, int *io_needs_stdint) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  /* Pass A: `C4319` `<64bit_lhs> & ~<32bit_mask>` / `<64bit_lhs> &= ~<mask>` */
  for (i = 1; i + 2 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t n_toks = tree->base_tokens->size;
    if (toks[i].length == 1 && toks[i].start[0] == '&') {
      size_t tilde_idx = 0;
      int is_u_amp = 0;
      if (toks[i + 1].length == 1 && toks[i + 1].start[0] == '&') {
        i++;
        continue;
      }
      if (toks[i + 1].kind == CDD_TOKEN_TILDE) {
        rc = msvc_is_unary_amp(toks, i, sem_env, &is_u_amp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_u_amp)
          tilde_idx = i + 1;
      } else if (toks[i + 1].kind == CDD_TOKEN_ASSIGN &&
                 toks[i + 1].leading_trivia == NULL &&
                 toks[i + 2].kind == CDD_TOKEN_TILDE) {
        tilde_idx = i + 2;
      }
      if (tilde_idx > 0 && tilde_idx + 1 < n_toks) {
        /* Inspect LHS expression before `&` for 64-bit width */
        int lhs_is_64 = 0;
        size_t lb = i;
        int lpd = 0;
        while (lb > 0) {
          const cdd_token_t *lt = &toks[lb - 1];
          if (lt->kind == CDD_TOKEN_SEMICOLON || lt->kind == CDD_TOKEN_LBRACE ||
              lt->kind == CDD_TOKEN_RBRACE) {
            break;
          }
          if (lt->kind == CDD_TOKEN_RPAREN || lt->kind == CDD_TOKEN_RBRACKET)
            lpd++;
          else if (lt->kind == CDD_TOKEN_LPAREN ||
                   lt->kind == CDD_TOKEN_LBRACKET) {
            if (lpd == 0)
              break;
            lpd--;
          } else if (lpd == 0 && (lt->kind == CDD_TOKEN_ASSIGN ||
                                  lt->kind == CDD_TOKEN_COMMA)) {
            break;
          }
          {
            int tk64 = 0;
            rc = msvc_tok_64bit_ctx_kind(lt, &tk64);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (tk64 >= 3) {
              lhs_is_64 = 1;
              break;
            }
          }
          if (lt->kind == CDD_TOKEN_IDENTIFIER) {
            int wk = 0;
            rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, lb - 1, lt,
                                           &wk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (wk >= 3) {
              lhs_is_64 = 1;
              break;
            }
          }
          lb--;
        }

        if (lhs_is_64) {
          size_t ms = tilde_idx + 1;
          size_t me = ms + 1;
          size_t us;
          size_t ue;
          int mask_already_64 = 0;
          rc = msvc_scan_cast_operand_end(toks, n_toks, ms, &me);
          if (rc != CDD_C_SUCCESS)
            return rc;
          us = ms;
          ue = me;
          rc = msvc_unwrap_outer_parens(toks, &us, &ue);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (us + 3 <= ue && toks[us].kind == CDD_TOKEN_LPAREN &&
              toks[us + 2].kind == CDD_TOKEN_RPAREN) {
            int ck64 = 0;
            rc = msvc_tok_64bit_ctx_kind(&toks[us + 1], &ck64);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ck64 >= 3)
              mask_already_64 = 1;
          } else if (ue == us + 1 && toks[us].kind == CDD_TOKEN_NUMBER) {
            int has_ll = 0;
            int has_i64 = 0;
            rc = msvc_str_icontains((const char *)toks[us].start,
                                    toks[us].length, "ll", &has_ll);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = msvc_str_icontains((const char *)toks[us].start,
                                    toks[us].length, "i64", &has_i64);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (has_ll || has_i64)
              mask_already_64 = 1;
          } else if (ue == us + 1 && toks[us].kind == CDD_TOKEN_IDENTIFIER) {
            int mwk = 0;
            rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, us,
                                           &toks[us], &mwk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (mwk >= 3)
              mask_already_64 = 1;
          }
          if (!mask_already_64) {
            char m_str[192];
            char repl[240];
            rc = msvc_slice_tokens(toks, us, ue, m_str, sizeof(m_str));
            if (rc != CDD_C_SUCCESS)
              return rc;
            *io_needs_stdint = 1;
            CDD_SNPRINTF(repl, sizeof(repl), "~((uintptr_t)(%s))", m_str);
            rc = msvc_replace_token_span(tree, tilde_idx, me - 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = me - 1;
          }
        }
      }
    }
  }

  /* Pass B: `C4312` 32-bit integer/literal -> pointer cast widening */
  for (i = 2; i + 1 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t n_toks = tree->base_tokens->size;
    if (toks[i].kind == CDD_TOKEN_RPAREN) {
      size_t lp_idx = 0;
      int is_pcast = 0;
      rc = msvc_is_ptr_cast_rparen(toks, i, &is_pcast, &lp_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pcast) {
        size_t op_s = i + 1;
        size_t op_e = op_s + 1;
        size_t u_s;
        size_t u_e;
        int ins_cast = 0; /* 1 = intptr_t, 2 = uintptr_t */
        if (toks[op_s].kind == CDD_TOKEN_SEMICOLON ||
            toks[op_s].kind == CDD_TOKEN_COMMA ||
            toks[op_s].kind == CDD_TOKEN_RPAREN ||
            toks[op_s].kind == CDD_TOKEN_ASSIGN ||
            toks[op_s].kind == CDD_TOKEN_LBRACE) {
          continue;
        }
        rc = msvc_scan_cast_operand_end(toks, n_toks, op_s, &op_e);
        if (rc != CDD_C_SUCCESS)
          return rc;
        u_s = op_s;
        u_e = op_e;
        rc = msvc_unwrap_outer_parens(toks, &u_s, &u_e);
        if (rc != CDD_C_SUCCESS)
          return rc;

        /* Subcase B1: Non-zero 32-bit integer literal `(void *)0xdeadbeef` /
           `(void *)-1` */
        if ((u_e == u_s + 1 && toks[u_s].kind == CDD_TOKEN_NUMBER) ||
            (u_e == u_s + 2 &&
             (toks[u_s].kind == CDD_TOKEN_MINUS ||
              toks[u_s].kind == CDD_TOKEN_PLUS) &&
             toks[u_s + 1].kind == CDD_TOKEN_NUMBER)) {
          int is_neg = (toks[u_s].kind == CDD_TOKEN_MINUS);
          const cdd_token_t *nt = &toks[u_e - 1];
          const char *ns = (const char *)nt->start;
          size_t nl = nt->length;
          int has_dot = (memchr(ns, '.', nl) != NULL);
          int has_ll = 0;
          int has_i64 = 0;
          rc = msvc_str_icontains(ns, nl, "ll", &has_ll);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_str_icontains(ns, nl, "i64", &has_i64);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!has_dot && !has_ll && !has_i64) {
            size_t di = 0;
            int is_hex = 0;
            size_t sig_digits = 0;
            int non_zero = 0;
            if (nl >= 2 && ns[0] == '0' &&
                tolower((unsigned char)ns[1]) == 'x') {
              is_hex = 1;
              di = 2;
            }
            for (; di < nl; di++) {
              unsigned char dc = (unsigned char)ns[di];
              if (isdigit(dc) || (is_hex && isxdigit(dc))) {
                if (dc != '0') {
                  non_zero = 1;
                  sig_digits++;
                } else if (sig_digits > 0) {
                  sig_digits++;
                }
              } else {
                break;
              }
            }
            if (non_zero && !(is_hex && sig_digits > 8)) {
              ins_cast = is_neg ? 1 : 2;
            }
          }
        } else if (u_e == u_s + 1 && toks[u_s].kind == CDD_TOKEN_IDENTIFIER) {
          /* Subcase B2: 32-bit integer variable `(void *)(current_dict_used)`
           */
          int wk = 0;
          rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, u_s,
                                         &toks[u_s], &wk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (wk == 1)
            ins_cast = 1;
          else if (wk == 2)
            ins_cast = 2;
        }

        if (ins_cast != 0) {
          const char *rp_repl =
              (ins_cast == 1) ? ")(intptr_t)" : ")(uintptr_t)";
          *io_needs_stdint = 1;
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i],
                                       CDD_TOKEN_RPAREN, rp_repl,
                                       strlen(rp_repl));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }

  /* Pass C: `C4334` 32-bit shift literal `1 << bits`, `1U << bits`,
     `1L << bits`, `1UL << bits` in 64-bit contexts */
  for (i = 1; i + 2 < tree->base_tokens->size; i++) {
    static const char *const k_sz_allocs[] = {"malloc",  "calloc",  "realloc",
                                              "zmalloc", "zcalloc", "zrealloc"};
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t n_toks = tree->base_tokens->size;
    if (toks[i].kind == CDD_TOKEN_LT && toks[i + 1].kind == CDD_TOKEN_LT &&
        toks[i + 1].leading_trivia == NULL &&
        !(toks[i + 2].kind == CDD_TOKEN_ASSIGN &&
          toks[i + 2].leading_trivia == NULL) &&
        toks[i - 1].kind == CDD_TOKEN_NUMBER &&
        !(i >= 2 && toks[i - 2].kind == CDD_TOKEN_RPAREN)) {
      const cdd_token_t *nt = &toks[i - 1];
      const char *ns = (const char *)nt->start;
      size_t nl = nt->length;
      int has_dot = (memchr(ns, '.', nl) != NULL);
      int has_ll = 0;
      int has_i64 = 0;
      rc = msvc_str_icontains(ns, nl, "ll", &has_ll);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = msvc_str_icontains(ns, nl, "i64", &has_i64);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!has_dot && !has_ll && !has_i64) {
        int ctx_kind = 0;
        {
          size_t fs = i - 1;
          size_t fe = i + 2;
          int pd = 0;
          while (fs > 0) {
            enum cdd_token_kind_t pk = toks[fs - 1].kind;
            if (pk == CDD_TOKEN_SEMICOLON || pk == CDD_TOKEN_LBRACE ||
                pk == CDD_TOKEN_RBRACE || pk == CDD_TOKEN_ASSIGN ||
                (pd == 0 && pk == CDD_TOKEN_COMMA)) {
              break;
            }
            if (pk == CDD_TOKEN_RPAREN)
              pd++;
            else if (pk == CDD_TOKEN_LPAREN) {
              if (pd == 0) {
                if (fs >= 2 && toks[fs - 2].kind == CDD_TOKEN_IDENTIFIER)
                  break;
              } else {
                pd--;
              }
            }
            fs--;
          }
          pd = 0;
          while (fe < n_toks) {
            enum cdd_token_kind_t ek = toks[fe].kind;
            if (ek == CDD_TOKEN_SEMICOLON || ek == CDD_TOKEN_LBRACE ||
                ek == CDD_TOKEN_RBRACE || (pd == 0 && ek == CDD_TOKEN_COMMA)) {
              break;
            }
            if (ek == CDD_TOKEN_LPAREN)
              pd++;
            else if (ek == CDD_TOKEN_RPAREN && pd > 0)
              pd--;
            fe++;
          }
          {
            size_t sk;
            for (sk = fs; sk < fe && ctx_kind == 0; sk++) {
              const cdd_token_t *st = &toks[sk];
              int tk64 = 0;
              if (sk == i + 2)
                continue;
              rc = msvc_tok_64bit_ctx_kind(st, &tk64);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (tk64 >= 3) {
                ctx_kind = tk64;
              } else if (st->kind == CDD_TOKEN_IDENTIFIER) {
                int wk = 0;
                rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, sk, st,
                                               &wk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (wk >= 3)
                  ctx_kind = wk;
              }
            }
          }
        }

        if (ctx_kind == 0) {
          size_t bk = i - 1;
          int bpd = 0;
          while (bk > 0) {
            enum cdd_token_kind_t bknd = toks[bk - 1].kind;
            if (bknd == CDD_TOKEN_SEMICOLON || bknd == CDD_TOKEN_LBRACE ||
                bknd == CDD_TOKEN_RBRACE) {
              break;
            }
            if (bknd == CDD_TOKEN_RPAREN)
              bpd++;
            else if (bknd == CDD_TOKEN_LPAREN) {
              if (bpd == 0) {
                if (bk >= 2 && toks[bk - 2].kind == CDD_TOKEN_IDENTIFIER) {
                  int is_al = 0;
                  rc = msvc_tok_in_words(&toks[bk - 2], k_sz_allocs, 6, &is_al);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (is_al) {
                    ctx_kind = 3;
                    break;
                  }
                }
              } else {
                bpd--;
              }
            } else if (bpd == 0 && bknd == CDD_TOKEN_ASSIGN && bk >= 2) {
              size_t lhs_pos = bk - 2;
              if (lhs_pos > 0 && toks[bk - 1].leading_trivia == NULL &&
                  (toks[lhs_pos].kind == CDD_TOKEN_PLUS ||
                   toks[lhs_pos].kind == CDD_TOKEN_MINUS ||
                   toks[lhs_pos].kind == CDD_TOKEN_STAR ||
                   (toks[lhs_pos].length == 1 &&
                    strchr("|&^", toks[lhs_pos].start[0]) != NULL))) {
                lhs_pos--;
              }
              if (toks[lhs_pos].kind == CDD_TOKEN_IDENTIFIER) {
                int lwk = 0;
                rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns,
                                               lhs_pos + 1, &toks[lhs_pos],
                                               &lwk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (lwk >= 3)
                  ctx_kind = lwk;
              }
              break;
            } else if (bpd == 0 && toks[bk - 1].length == 6 &&
                       memcmp(toks[bk - 1].start, "return", 6) == 0) {
              size_t fn_id = 0;
              rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_id);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fn_id > 0) {
                size_t hs = fn_ranges[fn_id - 1].start_tok;
                size_t blb = fn_ranges[fn_id - 1].body_lb_tok;
                size_t hk;
                for (hk = hs; hk + 1 < blb; hk++) {
                  if (toks[hk].kind == CDD_TOKEN_IDENTIFIER &&
                      toks[hk + 1].kind == CDD_TOKEN_LPAREN) {
                    int rwk = 0;
                    rc = msvc_classify_decl_int_width(toks, hs, hk + 2,
                                                      &toks[hk], 1, &rwk);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (rwk >= 3)
                      ctx_kind = rwk;
                    break;
                  }
                }
              }
              break;
            }
            bk--;
          }
        }

        if (ctx_kind >= 3) {
          const char *cast_ty = "uint64_t";
          const char *pooled_num = NULL;
          size_t base_l = nl;
          char num_repl[96];
          while (base_l > 1 &&
                 (ns[base_l - 1] == 'u' || ns[base_l - 1] == 'U' ||
                  ns[base_l - 1] == 'l' || ns[base_l - 1] == 'L')) {
            base_l--;
          }
          if (ctx_kind == 3)
            cast_ty = "size_t";
          else if (ctx_kind == 4)
            cast_ty = "uintptr_t";
          else if (ctx_kind == 5)
            cast_ty = "intptr_t";
          else if (ctx_kind == 7)
            cast_ty = "int64_t";
          if (ctx_kind != 3)
            *io_needs_stdint = 1;
          CDD_SNPRINTF(num_repl, sizeof(num_repl), "(%s)%.*s", cast_ty,
                       (int)base_l, ns);
          rc = cdd_pool_string_safe(tree, num_repl, &pooled_num);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i - 1],
                                       CDD_TOKEN_NUMBER, pooled_num,
                                       strlen(pooled_num));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if call argument `toks[as..ae)` evaluates to an
 * `_Atomic`-qualified pointer (`_Atomic(T) *`, `_Atomic T *`, `atomic_* *`)
 * that is not already explicitly cast to `(void *)` or `(const void *)`.
 *
 * @param[in] toks Base token array.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[out] out_is_at_ptr Set to 1 if argument needs an untyped void-pointer
 * cast.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_atomic_ptr_arg(const cdd_token_t *toks, cdd_cst_scope_env_t *sem_env,
                       size_t as, size_t ae, int *out_is_at_ptr) {
  cdd_cst_scope_t *cur_sc = sem_env->global_scope;
  char ety[160];
  int is_tn = 0;
  const char *last_star;
  const char *at_pos;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_at_ptr = 0;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[as], &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ety[0] = '\0';
  rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, &toks[as], ae - as,
                                CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                &is_tn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  last_star = strrchr(ety, '*');
  if (last_star != NULL) {
    at_pos = strstr(ety, "_Atomic");
    if (at_pos == NULL)
      at_pos = strstr(ety, "atomic_");
    if (at_pos != NULL) {
      *out_is_at_ptr = 1;
      return CDD_C_SUCCESS;
    }
  }

  /* Fallback TU token scan when outer aggregate comes from an unexpanded header
   */
  if (toks[as].kind != CDD_TOKEN_LPAREN) {
    const cdd_token_t *id_t = NULL;
    int is_member = 0;
    size_t k;
    if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER) {
      id_t = &toks[as];
    } else if (ae == as + 2 && toks[as].length == 1 &&
               toks[as].start[0] == '&') {
      id_t = &toks[as + 1];
    } else if (ae >= as + 3 && (toks[ae - 2].kind == CDD_TOKEN_ARROW ||
                                toks[ae - 2].kind == CDD_TOKEN_DOT)) {
      id_t = &toks[ae - 1];
      is_member = 1;
    }
    if (id_t != NULL) {
      for (k = 1; k < as; k++) {
        if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
            toks[k].length == id_t->length &&
            memcmp(toks[k].start, id_t->start, id_t->length) == 0 &&
            !(toks[k - 1].kind == CDD_TOKEN_DOT ||
              toks[k - 1].kind == CDD_TOKEN_ARROW)) {
          size_t b = k;
          int saw_at = 0;
          int saw_star = (as + 2 == ae);
          while (b > 0) {
            const cdd_token_t *bt = &toks[b - 1];
            if (bt->kind == CDD_TOKEN_SEMICOLON ||
                bt->kind == CDD_TOKEN_LBRACE || bt->kind == CDD_TOKEN_RBRACE ||
                (!is_member && bt->kind == CDD_TOKEN_COMMA)) {
              break;
            }
            if (bt->kind == CDD_TOKEN_STAR)
              saw_star = 1;
            if ((bt->length == 7 && memcmp(bt->start, "_Atomic", 7) == 0) ||
                (bt->length > 7 && memcmp(bt->start, "atomic_", 7) == 0)) {
              saw_at = 1;
            }
            b--;
          }
          if (saw_at && (saw_star || toks[k + 1].kind == CDD_TOKEN_LBRACKET)) {
            *out_is_at_ptr = 1;
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps `_Atomic(T) *` / `_Atomic T *` arguments passed to untyped
 * memory APIs (`free`, `zfree`, `zfree_usable`, `realloc`, `zrealloc`,
 * `ztryrealloc`, `extend_to_usable`, `memcpy`, `memmove`, `memset`, `memcmp`)
 * in explicit `(void *)` / `(const void *)` casts (`C4090` fix).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_wrap_atomic_mem_api_args(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const struct {
    const char *name;
    int arg0_mode;
    int arg1_mode;
  } k_mem_apis[] = {{"free", 1, 0},
                    {"zfree", 1, 0},
                    {"zfree_usable", 1, 0},
                    {"realloc", 1, 0},
                    {"zrealloc", 1, 0},
                    {"zrealloc_usable", 1, 0},
                    {"ztryrealloc", 1, 0},
                    {"ztryrealloc_usable", 1, 0},
                    {"extend_to_usable", 1, 0},
                    {"memset", 1, 0},
                    {"memcpy", 1, 2},
                    {"memmove", 1, 2},
                    {"memcmp", 2, 2}};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    size_t api_idx = sizeof(k_mem_apis) / sizeof(k_mem_apis[0]);
    size_t mi;
    if (t->kind != CDD_TOKEN_IDENTIFIER ||
        toks[i + 1].kind != CDD_TOKEN_LPAREN ||
        (i > 0 && (toks[i - 1].kind == CDD_TOKEN_DOT ||
                   toks[i - 1].kind == CDD_TOKEN_ARROW))) {
      continue;
    }
    for (mi = 0; mi < sizeof(k_mem_apis) / sizeof(k_mem_apis[0]); mi++) {
      if (strlen(k_mem_apis[mi].name) == t->length &&
          memcmp(t->start, k_mem_apis[mi].name, t->length) == 0) {
        api_idx = mi;
        break;
      }
    }
    if (api_idx < sizeof(k_mem_apis) / sizeof(k_mem_apis[0])) {
      size_t rp = i + 2;
      int pd = 1;
      size_t arg_s[2];
      size_t arg_e[2];
      size_t nargs = 0;
      size_t cur_s = i + 2;
      size_t ai;
      while (rp < total) {
        enum cdd_token_kind_t rk = toks[rp].kind;
        if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET) {
          pd++;
        } else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
          pd--;
          if (pd == 0) {
            if (rp > cur_s && nargs < 2) {
              arg_s[nargs] = cur_s;
              arg_e[nargs] = rp;
              nargs++;
            }
            break;
          }
        } else if (pd == 1 && rk == CDD_TOKEN_COMMA) {
          if (nargs < 2) {
            arg_s[nargs] = cur_s;
            arg_e[nargs] = rp;
            nargs++;
          }
          cur_s = rp + 1;
        }
        rp++;
      }
      if (pd == 0 &&
          !(rp + 1 < total && toks[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        for (ai = 0; ai < nargs; ai++) {
          int mode = (ai == 0) ? k_mem_apis[api_idx].arg0_mode
                               : k_mem_apis[api_idx].arg1_mode;
          if (mode != 0) {
            int need_c = 0;
            rc = msvc_is_atomic_ptr_arg(toks, sem_env, arg_s[ai], arg_e[ai],
                                        &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_c) {
              char abuf[192];
              char cbuf[240];
              rc = c_low_slice_text(toks, arg_s[ai], arg_e[ai], abuf,
                                    sizeof(abuf));
              if (rc != CDD_C_SUCCESS)
                return rc;
              CDD_SNPRINTF(cbuf, sizeof(cbuf), "%s(%s)",
                           (mode == 2) ? "(const void *)" : "(void *)", abuf);
              rc =
                  msvc_replace_token_span(tree, arg_s[ai], arg_e[ai] - 1, cbuf);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up the inner array bound `[BoundExpr]` of a 2D array
 * (`Elem id[Outer][BoundExpr]`) or pointer-to-array (`Elem (*id)[Bound]`)
 * expression `toks[es..ee)`.
 *
 * `*out_state`:
 *  - `0`: not a 2D array or pointer-to-array
 *  - `1`: fixed inner bound copied to `out_bound`
 *  - `-1`: incomplete pointer-to-array `Elem (*id)[]`
 *
 * @param[in] toks Base token array.
 * @param[in] es Inclusive start index of expression.
 * @param[in] ee Exclusive end index of expression.
 * @param[out] out_bound Destination buffer for inner bound text.
 * @param[in] bound_cap Capacity of `out_bound`.
 * @param[out] out_state Resolved state (`0`, `1`, or `-1`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_expr_array_ptr_bound(
    const cdd_token_t *toks, size_t es, size_t ee, char *out_bound,
    size_t bound_cap, int *out_state) {
  const cdd_token_t *id_t = NULL;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  out_bound[0] = '\0';
  *out_state = 0;
  rc = msvc_unwrap_outer_parens(toks, &es, &ee);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ee == es + 1) {
    id_t = &toks[es];
  } else if (ee >= es + 3 && (toks[ee - 2].kind == CDD_TOKEN_ARROW ||
                              toks[ee - 2].kind == CDD_TOKEN_DOT)) {
    id_t = &toks[ee - 1];
  }
  if (id_t == NULL)
    return CDD_C_SUCCESS;

  for (k = 1; k + 2 < es; k++) {
    if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
        toks[k].length != id_t->length ||
        memcmp(toks[k].start, id_t->start, id_t->length) != 0) {
      continue;
    }
    /* Case 1: `Elem (*id)[Bound]` or `Elem (*id)[]` */
    if (toks[k - 1].kind == CDD_TOKEN_STAR &&
        toks[k - 2].kind == CDD_TOKEN_LPAREN &&
        toks[k + 1].kind == CDD_TOKEN_RPAREN &&
        toks[k + 2].kind == CDD_TOKEN_LBRACKET) {
      size_t rb = k + 3;
      int bpd = 1;
      while (bpd > 0) {
        if (toks[rb].kind == CDD_TOKEN_LBRACKET)
          bpd++;
        else if (toks[rb].kind == CDD_TOKEN_RBRACKET)
          bpd--;
        if (bpd > 0)
          rb++;
      }
      if (rb == k + 3) {
        *out_state = -1;
      } else {
        rc = c_low_slice_text(toks, k + 3, rb, out_bound, bound_cap);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_state = 1;
      }
    } else if (toks[k + 1].kind == CDD_TOKEN_LBRACKET) {
      /* Case 2: 2D array `Elem id[Outer][Bound]` */
      size_t rb1 = k + 2;
      int bpd = 1;
      while (bpd > 0) {
        if (toks[rb1].kind == CDD_TOKEN_LBRACKET)
          bpd++;
        else if (toks[rb1].kind == CDD_TOKEN_RBRACKET)
          bpd--;
        if (bpd > 0)
          rb1++;
      }
      if (toks[rb1 + 1].kind == CDD_TOKEN_LBRACKET) {
        size_t rb2 = rb1 + 2;
        bpd = 1;
        while (bpd > 0) {
          if (toks[rb2].kind == CDD_TOKEN_LBRACKET)
            bpd++;
          else if (toks[rb2].kind == CDD_TOKEN_RBRACKET)
            bpd--;
          if (bpd > 0)
            rb2++;
        }
        rc = c_low_slice_text(toks, rb1 + 2, rb2, out_bound, bound_cap);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_state = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes `ElemType (*param)[]` incomplete-array-pointer function
 * parameters (`valkey/src/networking.c:2612` `initReplyIOV` `char
 * (*prefixes)[]` assigned to `char (*)[24]`, MSVC `C4048`) to `ElemType
 * (*param)[BoundExpr]`, and inserts explicit target-bound pointer casts when
 * polymorphic or assigned from external incomplete-array-pointer symbols.
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_normalize_incomplete_array_ptr_params(cdd_cst_tree_t *tree) {
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));

  /* Pass 1: Normalize `Elem (*param)[]` on function definitions & prototypes */
  for (i = 1; i + 6 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    rc = msvc_pp_brace_step(&pp, &toks[i - 1]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd == 0 && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      const cdd_token_t *fn_t = &toks[i];
      size_t rp = i + 2;
      int pd = 1;
      size_t ps = i + 2;
      size_t p_idx = 0;
      while (rp < total) {
        if (toks[rp].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (toks[rp].kind == CDD_TOKEN_RPAREN)
          pd--;
        if ((pd == 1 && toks[rp].kind == CDD_TOKEN_COMMA) || pd == 0) {
          /* Match `<ElemTokens> ( * <param_id> ) [ ]` at `[ps..rp)` */
          if (rp >= ps + 7 && toks[rp - 1].kind == CDD_TOKEN_RBRACKET &&
              toks[rp - 2].kind == CDD_TOKEN_LBRACKET &&
              toks[rp - 3].kind == CDD_TOKEN_RPAREN &&
              toks[rp - 4].kind == CDD_TOKEN_IDENTIFIER &&
              toks[rp - 5].kind == CDD_TOKEN_STAR &&
              toks[rp - 6].kind == CDD_TOKEN_LPAREN) {
            const cdd_token_t *p_id = &toks[rp - 4];
            char param_elem[96];
            char first_bnd[96];
            int has_bnd = 0;
            int is_poly = 0;
            size_t ck;

            rc = c_low_slice_text(toks, ps, rp - 6, param_elem,
                                  sizeof(param_elem));
            if (rc != CDD_C_SUCCESS)
              return rc;
            first_bnd[0] = '\0';

            /* 1a. Inspect call sites `fn_t(..., arg_{p_idx}, ...)` in TU */
            {
              struct msvc_pp_bd_t cpp;
              memset(&cpp, 0, sizeof(cpp));
              for (ck = 0; ck + 2 < total; ck++) {
                rc = msvc_pp_brace_step(&cpp, &toks[ck]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (cpp.bd > 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[ck].length == fn_t->length &&
                    memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                    toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                  size_t ak = ck + 2;
                  size_t as = ck + 2;
                  size_t ca = 0;
                  int apd = 1;
                  while (ak < total && apd > 0) {
                    if (toks[ak].kind == CDD_TOKEN_LPAREN ||
                        toks[ak].kind == CDD_TOKEN_LBRACKET)
                      apd++;
                    else if (toks[ak].kind == CDD_TOKEN_RPAREN ||
                             toks[ak].kind == CDD_TOKEN_RBRACKET)
                      apd--;
                    if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) ||
                        apd == 0) {
                      if (ca == p_idx && ak > as) {
                        char cb[96];
                        int cst = 0;
                        rc = msvc_lookup_expr_array_ptr_bound(toks, as, ak, cb,
                                                              sizeof(cb), &cst);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                        if (cst == 1) {
                          if (!has_bnd) {
                            CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                         cb);
                            has_bnd = 1;
                          } else if (strcmp(first_bnd, cb) != 0) {
                            is_poly = 1;
                          }
                        }
                        break;
                      }
                      ca++;
                      as = ak + 1;
                    }
                    ak++;
                  }
                }
              }
            }

            /* 1b. Inspect body of `fn_t` definition (whether `i` is prototype
                   or definition!) for `<lhs_with_bound> = <p_id>` */
            {
              struct msvc_pp_bd_t dpp;
              memset(&dpp, 0, sizeof(dpp));
              for (ck = 0; ck + 3 < total; ck++) {
                int pbd = dpp.bd;
                rc = msvc_pp_brace_step(&dpp, &toks[ck]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (pbd == 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[ck].length == fn_t->length &&
                    memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                    toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                  size_t drp = ck + 2;
                  int dpd = 1;
                  while (drp < total && dpd > 0) {
                    if (toks[drp].kind == CDD_TOKEN_LPAREN)
                      dpd++;
                    else if (toks[drp].kind == CDD_TOKEN_RPAREN)
                      dpd--;
                    drp++;
                  }
                  if (drp < total && toks[drp].kind == CDD_TOKEN_LBRACE) {
                    struct msvc_pp_bd_t bpp;
                    size_t bk = drp + 1;
                    memset(&bpp, 0, sizeof(bpp));
                    bpp.bd = 1;
                    while (bk + 1 < total && bpp.bd > 0) {
                      rc = msvc_pp_brace_step(&bpp, &toks[bk]);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (bpp.bd > 0 && toks[bk].kind == CDD_TOKEN_ASSIGN &&
                          toks[bk + 1].kind == CDD_TOKEN_IDENTIFIER &&
                          toks[bk + 1].length == p_id->length &&
                          memcmp(toks[bk + 1].start, p_id->start,
                                 p_id->length) == 0) {
                        /* Either `(*var)[Bound] = p_id` or `lhs = p_id` */
                        if (toks[bk - 1].kind == CDD_TOKEN_RBRACKET) {
                          size_t lb = bk - 1;
                          int lbd = 1;
                          while (lbd > 0) {
                            lb--;
                            if (toks[lb].kind == CDD_TOKEN_RBRACKET)
                              lbd++;
                            else if (toks[lb].kind == CDD_TOKEN_LBRACKET)
                              lbd--;
                          }
                          if (lb + 1 < bk - 1) {
                            char cb[96];
                            rc = c_low_slice_text(toks, lb + 1, bk - 1, cb,
                                                  sizeof(cb));
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            if (!has_bnd) {
                              CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                           cb);
                              has_bnd = 1;
                            } else if (strcmp(first_bnd, cb) != 0) {
                              is_poly = 1;
                            }
                          }
                        } else {
                          size_t ls = bk;
                          char cb[96];
                          int cst = 0;
                          while (toks[ls - 1].kind != CDD_TOKEN_SEMICOLON &&
                                 toks[ls - 1].kind != CDD_TOKEN_LBRACE &&
                                 toks[ls - 1].kind != CDD_TOKEN_RBRACE) {
                            ls--;
                          }
                          rc = msvc_lookup_expr_array_ptr_bound(
                              toks, ls, bk, cb, sizeof(cb), &cst);
                          if (rc != CDD_C_SUCCESS)
                            return rc;
                          if (cst == 1) {
                            if (!has_bnd) {
                              CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                           cb);
                              has_bnd = 1;
                            } else if (strcmp(first_bnd, cb) != 0) {
                              is_poly = 1;
                            }
                          }
                        }
                      }
                      bk++;
                    }
                  }
                }
              }
            }

            if (has_bnd) {
              char brk_repl[128];
              CDD_SNPRINTF(brk_repl, sizeof(brk_repl), "[%s]", first_bnd);
              rc = msvc_replace_token_span(tree, rp - 2, rp - 1, brk_repl);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;

              /* If polymorphic, cast mismatched call-site args to
                 `(<param_elem> (*)[<first_bnd>])(void *)(<arg>)` */
              if (is_poly) {
                struct msvc_pp_bd_t cpp;
                memset(&cpp, 0, sizeof(cpp));
                for (ck = 0; ck + 2 < total; ck++) {
                  rc = msvc_pp_brace_step(&cpp, &toks[ck]);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (cpp.bd > 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                      toks[ck].length == fn_t->length &&
                      memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                      toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                    size_t ak = ck + 2;
                    size_t as = ck + 2;
                    size_t ca = 0;
                    int apd = 1;
                    while (ak < total) {
                      if (toks[ak].kind == CDD_TOKEN_LPAREN ||
                          toks[ak].kind == CDD_TOKEN_LBRACKET)
                        apd++;
                      else if (toks[ak].kind == CDD_TOKEN_RPAREN ||
                               toks[ak].kind == CDD_TOKEN_RBRACKET)
                        apd--;
                      if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) ||
                          apd == 0) {
                        if (ca == p_idx && ak > as &&
                            toks[as].kind != CDD_TOKEN_LPAREN) {
                          char cb[96];
                          int cst = 0;
                          rc = msvc_lookup_expr_array_ptr_bound(
                              toks, as, ak, cb, sizeof(cb), &cst);
                          if (rc != CDD_C_SUCCESS)
                            return rc;
                          if (cst == 1 && strcmp(cb, first_bnd) != 0) {
                            char as_s[128];
                            char pc_s[384];
                            rc = c_low_slice_text(toks, as, ak, as_s,
                                                  sizeof(as_s));
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            CDD_SNPRINTF(pc_s, sizeof(pc_s),
                                         "(%s (*)[%s])(void *)(%s)", param_elem,
                                         first_bnd, as_s);
                            rc =
                                msvc_replace_token_span(tree, as, ak - 1, pc_s);
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            toks = tree->base_tokens->tokens;
                          }
                        }
                        if (apd == 0)
                          break;
                        ca++;
                        as = ak + 1;
                      }
                      ak++;
                    }
                  }
                }
              }
            }
          }
          p_idx++;
          ps = rp + 1;
        }
        if (pd == 0)
          break;
        rp++;
      }
    }
  }

  /* Pass 2: Cast any remaining `Elem (*lhs)[TargetBound] = rhs` where `rhs`
     has a different bound or incomplete `(*)[]` bound (`cst == -1`) */
  for (i = 6; i + 2 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    if (toks[i].kind == CDD_TOKEN_ASSIGN &&
        toks[i - 1].kind == CDD_TOKEN_RBRACKET &&
        toks[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
      size_t lb = i - 1;
      int lbd = 1;
      while (lbd > 0) {
        lb--;
        if (toks[lb].kind == CDD_TOKEN_RBRACKET)
          lbd++;
        else if (toks[lb].kind == CDD_TOKEN_LBRACKET)
          lbd--;
      }
      if (lb >= 4 && lb + 1 < i - 1 && toks[lb - 1].kind == CDD_TOKEN_RPAREN &&
          toks[lb - 3].kind == CDD_TOKEN_STAR &&
          toks[lb - 4].kind == CDD_TOKEN_LPAREN) {
        size_t re = i + 2;
        char re_bd[96];
        int rst = 0;
        while (re < total && toks[re].kind != CDD_TOKEN_SEMICOLON &&
               toks[re].kind != CDD_TOKEN_COMMA) {
          re++;
        }
        rc = msvc_lookup_expr_array_ptr_bound(toks, i + 1, re, re_bd,
                                              sizeof(re_bd), &rst);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rst == -1 || rst == 1) {
          char tgt_bd[96];
          rc = c_low_slice_text(toks, lb + 1, i - 1, tgt_bd, sizeof(tgt_bd));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rst == -1 || strcmp(re_bd, tgt_bd) != 0) {
            size_t ts = lb - 4;
            char tgt_el[96];
            char rhs_s[128];
            char cast_s[384];
            while (toks[ts - 1].kind != CDD_TOKEN_SEMICOLON &&
                   toks[ts - 1].kind != CDD_TOKEN_LBRACE &&
                   toks[ts - 1].kind != CDD_TOKEN_RBRACE) {
              ts--;
            }
            rc = c_low_slice_text(toks, ts, lb - 4, tgt_el, sizeof(tgt_el));
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_slice_text(toks, i + 1, re, rhs_s, sizeof(rhs_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(cast_s, sizeof(cast_s), "(%s (*)[%s])(void *)(%s)",
                         tgt_el, tgt_bd, rhs_s);
            rc = msvc_replace_token_span(tree, i + 1, re - 1, cast_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a constant-false scalar token (`0`, `false`,
 * `FALSE`, `NULL`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_zero Set to 1 if constant-false literal/identifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_false_atom_tok(const cdd_token_t *tok,
                                                       int *out_zero) {
  static const char *const k_false_ids[] = {"false", "FALSE", "NULL"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 1 && tok->start[0] == '0') {
    *out_zero = 1;
    return CDD_C_SUCCESS;
  }
  return msvc_tok_in_words(tok, k_false_ids, 3, out_zero);
}

/**
 * @brief Checks if `assert(<cond>)` argument `toks[cs..ce)` is a compile-time
 * constant-false unreachable assertion (`0`, `false`, `!1`, `!"msg"`, `0 &&
 * "msg"`, `false && ...`).
 *
 * @param[in] toks Base token array.
 * @param[in] cs Inclusive start index of condition.
 * @param[in] ce Exclusive end index of condition.
 * @param[out] out_is_false Set to 1 if constant-false condition.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_const_false_assert_cond(
    const cdd_token_t *toks, size_t cs, size_t ce, int *out_is_false) {
  size_t k;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_false = 0;
  rc = msvc_unwrap_outer_parens(toks, &cs, &ce);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ce == cs + 1) {
    return msvc_is_false_atom_tok(&toks[cs], out_is_false);
  }
  if (toks[cs].length == 1 && toks[cs].start[0] == '!') {
    size_t ns = cs + 1;
    size_t ne = ce;
    rc = msvc_unwrap_outer_parens(toks, &ns, &ne);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ne == ns + 1 &&
        (toks[ns].kind == CDD_TOKEN_STRING ||
         (toks[ns].length == 1 && toks[ns].start[0] == '1') ||
         (toks[ns].length == 4 && (memcmp(toks[ns].start, "true", 4) == 0 ||
                                   memcmp(toks[ns].start, "TRUE", 4) == 0)))) {
      *out_is_false = 1;
    }
    return CDD_C_SUCCESS;
  }
  /* Check top-level `&&` (`0 && "msg"` or `"msg" && 0`) */
  for (k = cs; k + 1 < ce; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN)
      pd--;
    else if (pd == 0 && toks[k].length == 1 && toks[k].start[0] == '&' &&
             toks[k + 1].length == 1 && toks[k + 1].start[0] == '&' &&
             toks[k].offset + 1 == toks[k + 1].offset) {
      size_t ls = cs;
      size_t le = k;
      size_t rs = k + 2;
      size_t re = ce;
      int lz = 0;
      int rz = 0;
      rc = msvc_unwrap_outer_parens(toks, &ls, &le);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (le == ls + 1) {
        rc = msvc_is_false_atom_tok(&toks[ls], &lz);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!lz) {
        rc = msvc_unwrap_outer_parens(toks, &rs, &re);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (re == rs + 1) {
          rc = msvc_is_false_atom_tok(&toks[rs], &rz);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (lz || rz) {
        *out_is_false = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `#if defined(_MSC_VER)\n__assume(0);\n...` after terminal
 * `assert(0)` / `assert(false)` / `assert(0 && "...")` statements in branches
 * of non-`void` functions (`redis` `hnsw.c:918`, `tests/modules/list.c:151`,
 * eliminating `/DNDEBUG` `C4715`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_append_unreachable_after_assert_zero(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  static const char *const k_assert_fns[] = {"assert", "serverAssert",
                                             "redisAssert", "valkeyAssert"};
  static const char *const k_term_next[] = {"case", "default", "else"};
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (fi = 0; fi < num_fns; fi++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    size_t lp = fn->start_tok;
    int has_void = 0;
    int has_star = 0;
    size_t k;
    while (toks[lp].kind != CDD_TOKEN_LPAREN) {
      if (toks[lp].length == 4 && memcmp(toks[lp].start, "void", 4) == 0)
        has_void = 1;
      else if (toks[lp].kind == CDD_TOKEN_STAR)
        has_star = 1;
      lp++;
    }
    if (has_void && !has_star)
      continue;

    for (k = fn->body_lb_tok + 1; k + 3 < fn->end_tok; k++) {
      int is_afn = 0;
      toks = tree->base_tokens->tokens;
      if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
          toks[k + 1].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = msvc_tok_in_words(&toks[k], k_assert_fns, 4, &is_afn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_afn) {
        size_t rp = k + 2;
        int pd = 1;
        while (rp < fn->end_tok && pd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          if (pd > 0)
            rp++;
        }
        if (pd == 0 && rp > k + 2 && toks[rp + 1].kind == CDD_TOKEN_SEMICOLON) {
          int is_cf = 0;
          rc = msvc_is_const_false_assert_cond(toks, k + 2, rp, &is_cf);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cf) {
            size_t semi_i = rp + 1;
            size_t nk = semi_i + 1;
            int is_term = (toks[nk].kind == CDD_TOKEN_RBRACE);
            if (!is_term) {
              rc = msvc_tok_in_words(&toks[nk], k_term_next, 3, &is_term);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!is_term && toks[nk].length == 5 &&
                memcmp(toks[nk].start, "break", 5) == 0) {
              is_term = 1;
            }
            if (is_term) {
              int need_braces = (toks[k - 1].kind == CDD_TOKEN_KEYWORD_ELSE ||
                                 toks[k - 1].kind == CDD_TOKEN_RPAREN);
              size_t acap = (semi_i - k + 1) * 32 + 256;
              void *raw_a = NULL;
              char *as_s = NULL;
              void *raw_r = NULL;
              char *repl = NULL;
              rc = gnu_malloc(acap, &raw_a);
              if (rc != CDD_C_SUCCESS)
                return rc;
              as_s = (char *)raw_a;
              rc = c_low_slice_text(toks, k, semi_i + 1, as_s, acap);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_s);
                return rc;
              }
              rc = gnu_malloc(acap + 192, &raw_r);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_s);
                return rc;
              }
              repl = (char *)raw_r;
              CDD_SNPRINTF(repl, acap + 192,
                           "%s%s\n#if defined(_MSC_VER)\n__assume(0);\n"
                           "#elif defined(__GNUC__) || defined(__clang__)\n"
                           "__builtin_unreachable();\n#endif%s",
                           need_braces ? "{ " : "", as_s,
                           need_braces ? "\n}" : "");
              C_CDD_FREE(as_s);
              rc = msvc_replace_token_span(tree, k, semi_i, repl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(repl);
                return rc;
              }
              C_CDD_FREE(repl);
              k = semi_i;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Hoists side-effecting expressions inside `assert(<expr>);` under
 * `--with-auto-win-msvc` into `{ int __awm_assert_ok = (<expr>) ? 1 : 0; if
 * (!__awm_assert_ok) { assert(__awm_assert_ok); } }` without `(void)` discards,
 * preventing `/DNDEBUG` Release builds from erasing required side effects or
 * leaving out-parameters uninitialized (`C4700`).
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_hoist_assert_side_effects(cdd_cst_tree_t *tree) {
  static const char *const k_pure_ops[] = {"sizeof",
                                           "_Alignof",
                                           "alignof",
                                           "_Countof",
                                           "countof",
                                           "offsetof",
                                           "__builtin_constant_p",
                                           "__builtin_types_compatible_p"};
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i + 4 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd > 0 && i > 0 && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i].length == 6 && memcmp(toks[i].start, "assert", 6) == 0 &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      enum cdd_token_kind_t pk = toks[i - 1].kind;
      int is_stmt_ctx =
          (pk == CDD_TOKEN_SEMICOLON || pk == CDD_TOKEN_LBRACE ||
           pk == CDD_TOKEN_RBRACE || pk == CDD_TOKEN_COLON ||
           pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_KEYWORD_ELSE);
      if (is_stmt_ctx) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < total && pd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          if (pd > 0)
            rp++;
        }
        if (pd == 0 && rp > i + 2 && rp + 1 < total &&
            toks[rp + 1].kind == CDD_TOKEN_SEMICOLON) {
          int is_cf = 0;
          rc = msvc_is_const_false_assert_cond(toks, i + 2, rp, &is_cf);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cf) {
            int has_se = 0;
            size_t sk;
            for (sk = i + 2; sk < rp && !has_se; sk++) {
              if (toks[sk].kind == CDD_TOKEN_ASSIGN) {
                has_se = 1;
              } else if (sk + 1 < rp &&
                         ((toks[sk].kind == CDD_TOKEN_PLUS &&
                           toks[sk + 1].kind == CDD_TOKEN_PLUS) ||
                          (toks[sk].kind == CDD_TOKEN_MINUS &&
                           toks[sk + 1].kind == CDD_TOKEN_MINUS)) &&
                         toks[sk].offset + 1 == toks[sk + 1].offset) {
                has_se = 1;
              } else if (sk > i + 2 && toks[sk].kind == CDD_TOKEN_LPAREN &&
                         toks[sk - 1].kind == CDD_TOKEN_IDENTIFIER) {
                int is_pure = 0;
                rc = msvc_tok_in_words(
                    &toks[sk - 1], k_pure_ops,
                    sizeof(k_pure_ops) / sizeof(k_pure_ops[0]), &is_pure);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_pure)
                  has_se = 1;
              }
            }
            if (has_se) {
              size_t ecap = (rp - i) * 32 + 128;
              void *raw_e = NULL;
              char *expr_s = NULL;
              void *raw_r = NULL;
              char *repl = NULL;
              rc = gnu_malloc(ecap, &raw_e);
              if (rc != CDD_C_SUCCESS)
                return rc;
              expr_s = (char *)raw_e;
              rc = c_low_slice_text(toks, i + 2, rp, expr_s, ecap);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(expr_s);
                return rc;
              }
              rc = gnu_malloc(ecap + 128, &raw_r);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(expr_s);
                return rc;
              }
              repl = (char *)raw_r;
              CDD_SNPRINTF(repl, ecap + 128,
                           "{ int __awm_assert_ok = (%s) ? 1 : 0; "
                           "if (!__awm_assert_ok) { assert(__awm_assert_ok); "
                           "} }",
                           expr_s);
              C_CDD_FREE(expr_s);
              rc = msvc_replace_token_span(tree, i, rp + 1, repl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(repl);
                return rc;
              }
              C_CDD_FREE(repl);
              i = rp + 1;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Zero-initializes (`= {0}`) uninitialized stack `struct`/`union`
 * variables whose member (or aggregate value) is read before `&var` is passed
 * to an initializer or `var` / `var.field` is assigned (`quicklistEntry entry;
 * int sz = entry.sz; quicklistInit...(&entry);` in `redis/src/quicklist.c`,
 * eliminating `C4700` and `/RTCu` traps).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_zero_init_read_before_init_structs(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const char *const k_skip_head[] = {
      "static",   "extern",  "typedef",  "enum",      "char",
      "short",    "long",    "float",    "double",    "signed",
      "unsigned", "void",    "_Bool",    "bool",      "size_t",
      "ssize_t",  "SSIZE_T", "intptr_t", "uintptr_t", "ptrdiff_t"};
  struct msvc_pp_bd_t pp;
  int pd = 0;
  int agg_bd = -1;
  size_t st_s = 0;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (agg_bd < 0 && i >= 1) {
        const cdd_token_t *p1 = &toks[i - 1];
        const cdd_token_t *p2 = (i >= 2) ? &toks[i - 2] : NULL;
        int is_agg =
            (p1->kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (p1->length == 5 && memcmp(p1->start, "union", 5) == 0) ||
             (p2 != NULL && p1->kind == CDD_TOKEN_IDENTIFIER &&
              (p2->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (p2->length == 5 && memcmp(p2->start, "union", 5) == 0))));
        if (is_agg)
          agg_bd = prev_bd;
      }
      st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (agg_bd >= 0 && pp.bd <= agg_bd)
        agg_bd = -1;
      st_s = i + 1;
      continue;
    }
    if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
        t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (pd == 0)
        st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
      continue;

    if (pp.bd > 0 && agg_bd < 0 && i >= st_s + 2) {
      size_t hs = st_s;
      int is_ctrl = 0;
      int is_skip = 0;
      int explicit_su = 0;
      int known_su_td = 0;
      size_t decl_s = 0;

      if (toks[hs].length == 5 && memcmp(toks[hs].start, "const", 5) == 0) {
        hs++;
      }
      if (hs + 1 < i && toks[hs].kind != CDD_TOKEN_KEYWORD_INT) {
        rc = msvc_is_non_decl_stmt_kw(&toks[hs], &is_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ctrl) {
          rc = msvc_tok_in_words(&toks[hs], k_skip_head,
                                 sizeof(k_skip_head) / sizeof(k_skip_head[0]),
                                 &is_skip);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_ctrl && !is_skip) {
          if (toks[hs].kind == CDD_TOKEN_KEYWORD_STRUCT ||
              (toks[hs].length == 5 &&
               memcmp(toks[hs].start, "union", 5) == 0)) {
            explicit_su = 1;
            decl_s = hs + 2;
          } else if (toks[hs].kind == CDD_TOKEN_IDENTIFIER &&
                     toks[hs].length < 64) {
            char tnm[64];
            const cdd_cst_symbol_t *sym;
            decl_s = hs + 1;
            memcpy(tnm, toks[hs].start, toks[hs].length);
            tnm[toks[hs].length] = '\0';
            for (sym = sem_env->global_scope->symbols; sym != NULL;
                 sym = sym->next) {
              if (sym->kind == CDD_CST_SYMBOL_TYPEDEF &&
                  strcmp(sym->name, tnm) == 0 &&
                  (strstr(sym->type_str, "struct") != NULL ||
                   strstr(sym->type_str, "union") != NULL)) {
                known_su_td = 1;
                break;
              }
            }
          }
        }
      }

      if (decl_s > 0 && decl_s < i) {
        size_t dk = decl_s;
        while (dk < i) {
          if (toks[dk].kind == CDD_TOKEN_IDENTIFIER &&
              (toks[dk + 1].kind == CDD_TOKEN_SEMICOLON ||
               toks[dk + 1].kind == CDD_TOKEN_COMMA)) {
            const cdd_token_t *vt = &toks[dk];
            struct msvc_pp_bd_t bpp;
            size_t uk;
            int need_zero = 0;
            memset(&bpp, 0, sizeof(bpp));
            bpp.bd = 1;
            for (uk = i + 1; uk < total; uk++) {
              rc = msvc_pp_brace_step(&bpp, &toks[uk]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (bpp.bd == 0)
                break;
              if (toks[uk].kind != CDD_TOKEN_IDENTIFIER ||
                  toks[uk].length != vt->length ||
                  memcmp(toks[uk].start, vt->start, vt->length) != 0) {
                continue;
              }
              if (toks[uk - 1].kind == CDD_TOKEN_DOT ||
                  toks[uk - 1].kind == CDD_TOKEN_ARROW) {
                continue;
              }
              /* Skip `sizeof(var)` and `sizeof var` */
              if ((toks[uk - 1].length == 6 &&
                   memcmp(toks[uk - 1].start, "sizeof", 6) == 0) ||
                  (toks[uk - 1].kind == CDD_TOKEN_LPAREN &&
                   toks[uk - 2].length == 6 &&
                   memcmp(toks[uk - 2].start, "sizeof", 6) == 0)) {
                continue;
              }
              /* Address-taken `&var` / `&(var)` initializes `var` */
              {
                size_t oi = uk;
                while (toks[oi - 1].kind == CDD_TOKEN_LPAREN)
                  oi--;
                if (toks[oi - 1].length == 1 && toks[oi - 1].start[0] == '&')
                  break;
              }
              /* Whole-struct assignment `var = ...` initializes `var` */
              if (uk + 1 < total && toks[uk + 1].kind == CDD_TOKEN_ASSIGN) {
                break;
              }
              /* Member access `var.<fld>` */
              if (uk + 2 < total && toks[uk + 1].kind == CDD_TOKEN_DOT) {
                size_t mk = uk + 3;
                while (mk < total) {
                  if (toks[mk].kind == CDD_TOKEN_DOT) {
                    mk += 2;
                  } else if (toks[mk].kind == CDD_TOKEN_LBRACKET) {
                    int mbd = 1;
                    mk++;
                    while (mk < total && mbd > 0) {
                      if (toks[mk].kind == CDD_TOKEN_LBRACKET)
                        mbd++;
                      else if (toks[mk].kind == CDD_TOKEN_RBRACKET)
                        mbd--;
                      mk++;
                    }
                  } else {
                    break;
                  }
                }
                /* Simple field write `var.fld = rhs` vs compound `+=` / read */
                if (mk < total && toks[mk].kind == CDD_TOKEN_ASSIGN) {
                  break;
                }
                need_zero = 1;
                break;
              }
              /* Whole-value read `return var;` / `fn(var)` on known struct */
              if (explicit_su || known_su_td) {
                need_zero = 1;
                break;
              }
            }
            if (need_zero) {
              char zbuf[128];
              const char *pz = NULL;
              CDD_SNPRINTF(zbuf, sizeof(zbuf), "%.*s = {0}", (int)vt->length,
                           (const char *)vt->start);
              rc = cdd_pool_string_safe(tree, zbuf, &pz);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  replace_token_with_text(tree, &tree->base_tokens->tokens[dk],
                                          CDD_TOKEN_IDENTIFIER, pz, strlen(pz));
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;
            }
            dk++;
          } else {
            int dpd = 0;
            while (dk < i) {
              if (toks[dk].kind == CDD_TOKEN_LPAREN ||
                  toks[dk].kind == CDD_TOKEN_LBRACKET) {
                dpd++;
              } else if (toks[dk].kind == CDD_TOKEN_RPAREN ||
                         toks[dk].kind == CDD_TOKEN_RBRACKET) {
                if (dpd > 0)
                  dpd--;
              } else if (dpd == 0 && toks[dk].kind == CDD_TOKEN_COMMA) {
                break;
              }
              dk++;
            }
          }
          if (dk < i)
            dk++;
        }
      }
    }
    st_s = i + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok->start[0..tok->length)` contains NUL-terminated
 * substring `sub` without requiring NUL termination on `tok->start`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] sub NUL-terminated substring to search for.
 * @param[out] out_has Set to 1 if `sub` occurs in `tok`, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t msvc_tok_contains_str(const cdd_token_t *tok,
                                                      const char *sub,
                                                      int *out_has) {
  size_t slen = strlen(sub);
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `tok` is an `#undef <ident>` directive token, optionally
 * extracting the `[out_us..out_ue)` identifier bounds inside `tok->start`.
 *
 * @param[in] tok Candidate `#undef` token.
 * @param[out] out_is_undef Set to 1 if `tok` is `#undef <ident>`, else 0.
 * @param[out] out_us Receives start byte offset of identifier in `tok->start`.
 * @param[out] out_ue Receives end byte offset of identifier in `tok->start`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_undef_tok(const cdd_token_t *tok,
                                                     int *out_is_undef,
                                                     size_t *out_us,
                                                     size_t *out_ue) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  int has_u = 0;
  cdd_c_error_t rc;
  *out_is_undef = 0;
  *out_us = 0;
  *out_ue = 0;
  if (len < 7 || s[0] != '#')
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_has_word_at(s, len, p, "undef", &has_u);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!has_u)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 5, len, out_us);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_ue = *out_us;
  while (*out_ue < len && C_LOW_IS_ID_CHAR(s[*out_ue]))
    (*out_ue)++;
  if (*out_ue > *out_us)
    *out_is_undef = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Matches `s[0..len)` against the 25 C11 Annex K / MSVC Safe-CRT `*_s`
 * function identifiers (`printf_s` .. `bsearch_s`).
 *
 * @param[in] s Identifier character slice.
 * @param[in] len Slice length in bytes.
 * @param[out] out_idx Receives index `0..24` on match, or `-1` otherwise.
 * @param[out] out_name Receives matched NUL-terminated identifier, or NULL.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t msvc_match_crt_s_name(const char *s, size_t len,
                                                      int *out_idx,
                                                      const char **out_name) {
  static const char *const k_crt_s[25] = {
      "printf_s",   "fprintf_s",  "sprintf_s",   "snprintf_s", "vprintf_s",
      "vfprintf_s", "vsprintf_s", "vsnprintf_s", "scanf_s",    "fscanf_s",
      "sscanf_s",   "fopen_s",    "freopen_s",   "getenv_s",   "strcpy_s",
      "strncpy_s",  "strcat_s",   "strncat_s",   "strtok_s",   "memcpy_s",
      "memmove_s",  "memset_s",   "strerror_s",  "qsort_s",    "bsearch_s"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_idx = -1;
  *out_name = NULL;
  if (len < 7 || s[len - 2] != '_' || s[len - 1] != 's')
    return CDD_C_SUCCESS;
  for (k = 0; k < 25; k++) {
    size_t kl = strlen(k_crt_s[k]);
    if (len == kl && memcmp(s, k_crt_s[k], kl) == 0) {
      *out_idx = (int)k;
      *out_name = k_crt_s[k];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Renames TU-local (`static`) functions and variables colliding with
 * MSVC / Annex K `*_s` identifiers (`busybox/coreutils/stat.c`
 * `static void printf_s(...)`) to `__awm_tu_<name>`.
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_rename_tu_local_safe_crt_syms(cdd_cst_tree_t *tree) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  struct msvc_pp_bd_t pp;
  int pd = 0;
  int saw_static = 0;
  int saw_typedef = 0;
  int in_init = 0;
  uint32_t local_mask = 0;
  uint32_t macro_mask = 0;
  size_t i;
  cdd_c_error_t rc;

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *dp = (const char *)t->start;
      size_t p = 0;
      size_t nm_s = 0;
      size_t nm_e;
      int midx = -1;
      const char *mnm = NULL;
      rc = c_low_skip_hspace(dp, 1, t->length, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(dp, p + 6, t->length, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < t->length && C_LOW_IS_ID_CHAR(dp[nm_e]))
        nm_e++;
      rc = msvc_match_crt_s_name(dp + nm_s, nm_e - nm_s, &midx, &mnm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (midx >= 0)
        macro_mask |= ((uint32_t)1u << (unsigned int)midx);
      continue;
    }
    if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
        t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
      continue;
    }
    if (prev_bd == 0) {
      if (pd == 0 && !in_init && t->kind == CDD_TOKEN_IDENTIFIER) {
        if (t->length == 6 && memcmp(t->start, "static", 6) == 0) {
          saw_static = 1;
          continue;
        }
        if (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) {
          saw_typedef = 1;
          continue;
        }
      }
      if (saw_static && !saw_typedef && !in_init &&
          t->kind == CDD_TOKEN_IDENTIFIER) {
        size_t nk = 0;
        int is_decl_id = 0;
        rc = c_low_next_nz(toks, i + 1, n, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nk < n) {
          enum cdd_token_kind_t nkind = toks[nk].kind;
          if (pd == 0 &&
              (nkind == CDD_TOKEN_LPAREN || nkind == CDD_TOKEN_ASSIGN ||
               nkind == CDD_TOKEN_COMMA || nkind == CDD_TOKEN_SEMICOLON ||
               nkind == CDD_TOKEN_LBRACKET)) {
            is_decl_id = 1;
          } else if (pd == 1 && nkind == CDD_TOKEN_RPAREN &&
                     toks[i - 1].kind == CDD_TOKEN_STAR &&
                     toks[i - 2].kind == CDD_TOKEN_LPAREN) {
            is_decl_id = 1;
          }
        }
        if (is_decl_id) {
          int cidx = -1;
          const char *cnm = NULL;
          rc = msvc_match_crt_s_name((const char *)t->start, t->length, &cidx,
                                     &cnm);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cidx >= 0)
            local_mask |= ((uint32_t)1u << (unsigned int)cidx);
        }
      }
      if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
        pd++;
      } else if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
        if (pd > 0)
          pd--;
      } else if (pd == 0) {
        if (t->kind == CDD_TOKEN_ASSIGN) {
          in_init = 1;
        } else if (t->kind == CDD_TOKEN_COMMA) {
          in_init = 0;
        } else if (t->kind == CDD_TOKEN_SEMICOLON) {
          saw_static = 0;
          saw_typedef = 0;
          in_init = 0;
        }
      }
    }
    if (!in_init &&
        ((prev_bd == 0 && pp.bd == 1) || (prev_bd > 0 && pp.bd == 0))) {
      saw_static = 0;
      saw_typedef = 0;
    }
  }

  local_mask &= ~macro_mask;
  if (local_mask == 0)
    return CDD_C_SUCCESS;

  {
    struct msvc_pp_bd_t pp2;
    int pend_agg = 0;
    int agg_bd_base = -1;
    memset(&pp2, 0, sizeof(pp2));
    for (i = 0; i < n; i++) {
      cdd_token_t *t = &toks[i];
      int prev_bd2 = pp2.bd;
      if (t->length == 0)
        continue;
      rc = msvc_pp_brace_step(&pp2, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (t->kind == CDD_TOKEN_KEYWORD_STRUCT ||
          (t->length == 5 && memcmp(t->start, "union", 5) == 0)) {
        if (agg_bd_base < 0)
          pend_agg = 1;
      } else if (t->kind == CDD_TOKEN_LBRACE) {
        if (pend_agg) {
          agg_bd_base = prev_bd2;
          pend_agg = 0;
        }
      } else if (t->kind == CDD_TOKEN_RBRACE) {
        pend_agg = 0;
        if (agg_bd_base >= 0 && pp2.bd <= agg_bd_base)
          agg_bd_base = -1;
      } else if (t->kind == CDD_TOKEN_SEMICOLON || t->kind == CDD_TOKEN_STAR ||
                 t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_RPAREN ||
                 t->kind == CDD_TOKEN_ASSIGN || t->kind == CDD_TOKEN_COMMA) {
        pend_agg = 0;
      }
      if (t->kind == CDD_TOKEN_IDENTIFIER) {
        int cidx = -1;
        const char *cnm = NULL;
        rc = msvc_match_crt_s_name((const char *)t->start, t->length, &cidx,
                                   &cnm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (cidx >= 0 &&
            (local_mask & ((uint32_t)1u << (unsigned int)cidx)) != 0) {
          size_t pk = 0;
          int skip = (agg_bd_base >= 0);
          rc = c_low_prev_nz(toks, i, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!skip && pk > 0) {
            const cdd_token_t *pt = &toks[pk - 1];
            skip = (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
                    pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                    (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
                    (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0));
          }
          if (!skip) {
            char rbuf[48];
            const char *pr = NULL;
            CDD_SNPRINTF(rbuf, sizeof(rbuf), "__awm_tu_%s", cnm);
            rc = cdd_pool_string_safe(tree, rbuf, &pr);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pr,
                                         strlen(pr));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      } else if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
        const char *s = (const char *)t->start;
        size_t len = t->length;
        size_t p = 0;
        size_t body_s = 0;
        size_t k;
        int changed = 0;
        struct c_low_strbuf_t sb;
        rc = c_low_skip_hspace(s, 1, len, &p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (p + 6 > len)
          continue;
        rc = c_low_skip_hspace(s, p + 6, len, &body_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (body_s < len && C_LOW_IS_ID_CHAR(s[body_s]))
          body_s++;
        if (body_s < len && s[body_s] == '(') {
          while (body_s < len && s[body_s] != ')')
            body_s++;
          if (body_s < len)
            body_s++;
        }
        memset(&sb, 0, sizeof(sb));
        rc = c_low_sb_append_len(&sb, s, body_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        k = body_s;
        while (k < len) {
          if (s[k] == '"' || s[k] == '\'') {
            size_t qe = k;
            rc = c_low_scan_quoted(s, k, len, &qe);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_append_len(&sb, s + k, qe - k);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            k = qe;
            continue;
          }
          if (C_LOW_IS_ID_START(s[k])) {
            size_t ie = k + 1;
            int cidx = -1;
            const char *cnm = NULL;
            while (ie < len && C_LOW_IS_ID_CHAR(s[ie]))
              ie++;
            rc = msvc_match_crt_s_name(s + k, ie - k, &cidx, &cnm);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (cidx >= 0 &&
                (local_mask & ((uint32_t)1u << (unsigned int)cidx)) != 0) {
              rc = c_low_sb_append_n(&sb, 2, "__awm_tu_", cnm);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              changed = 1;
            } else {
              rc = c_low_sb_append_len(&sb, s + k, ie - k);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
            }
            k = ie;
            continue;
          }
          rc = c_low_sb_append_len(&sb, s + k, 1);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k++;
        }
        if (changed) {
          const char *pooled = NULL;
          size_t olen = sb.len;
          rc = cdd_pool_string_safe(tree, sb.data, &pooled);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, t->kind, pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Sanitizes `#define` redefinitions (`C4005`) across CRT suppression
 * macros, `_USE_MATH_DEFINES`/`WIN32_LEAN_AND_MEAN`/`NOMINMAX`, fallback
 * `static_assert` shims, Winsock compatibility `#define`s (preserving vtable
 * `(*close)` and `.close`/`s->close` members), stdio redirection `#define`s,
 * and duplicate project `#define`s (`GLOB_ALTDIRFUNC`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[out] out_has_compat_macro Set to 1 if TU defines Winsock/stdio macros.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_sanitize_preproc_defines(cdd_cst_tree_t *tree, int *out_has_compat_macro) {
  static const struct {
    const char *name;
    int arity;
  } k_ws_defs[17] = {{"socket", 3},      {"bind", 3},        {"connect", 3},
                     {"accept", 3},      {"listen", 2},      {"recv", 4},
                     {"send", 4},        {"sendto", 6},      {"recvfrom", 6},
                     {"getsockopt", 5},  {"setsockopt", 5},  {"closesocket", 1},
                     {"close", 1},       {"ioctl", 3},       {"poll", 3},
                     {"getaddrinfo", 4}, {"freeaddrinfo", 1}};
  static const char *const k_stdio_defs[9] = {"FILE",   "printf",  "fprintf",
                                              "putc",   "putchar", "fflush",
                                              "ferror", "getc",    "clearerr"};
  static const char *const k_arity_params[6] = {"_a1",
                                                "_a1, _a2",
                                                "_a1, _a2, _a3",
                                                "_a1, _a2, _a3, _a4",
                                                "_a1, _a2, _a3, _a4, _a5",
                                                "_a1, _a2, _a3, _a4, _a5, _a6"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  char top_names[32][64];
  char top_vals[32][96];
  size_t num_top = 0;
  int pp_d = 0;
  size_t i;
  cdd_c_error_t rc;

  *out_has_compat_macro = 0;
  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    const char *s = (const char *)t->start;
    size_t len = t->length;
    if (len == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      continue;
    }
    if (t->kind == CDD_TOKEN_OTHER && pp_d == 0) {
      int is_u = 0;
      size_t us = 0;
      size_t ue = 0;
      rc = msvc_parse_undef_tok(t, &is_u, &us, &ue);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_u && ue - us < 64) {
        size_t ti;
        for (ti = 0; ti < num_top; ti++) {
          if (strlen(top_names[ti]) == ue - us &&
              memcmp(top_names[ti], s + us, ue - us) == 0) {
            top_names[ti][0] = '\0';
          }
        }
      }
      continue;
    }
    if (t->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;

    {
      size_t p = 0;
      size_t nm_s = 0;
      size_t nm_e;
      size_t id_l;
      char nm[64];
      size_t pk = 0;

      if (s[0] != '#')
        continue;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p + 6 > len || memcmp(s + p, "define", 6) != 0)
        continue;
      rc = c_low_skip_hspace(s, p + 6, len, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < len && C_LOW_IS_ID_CHAR(s[nm_e]))
        nm_e++;
      id_l = nm_e - nm_s;
      if (id_l == 0 || id_l >= 64)
        continue;
      memcpy(nm, s + nm_s, id_l);
      nm[id_l] = '\0';

      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* 1. Strip upstream CRT / Winsock deprecation-suppression `#define`s */
      if ((strncmp(nm, "_CRT_", 5) == 0 || strncmp(nm, "_WINSOCK_", 9) == 0) &&
          ((id_l > 12 && strcmp(nm + id_l - 12, "_NO_WARNINGS") == 0) ||
           (id_l > 13 && strcmp(nm + id_l - 13, "_NO_DEPRECATE") == 0))) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }

      /* 2. Wrap bare `_USE_MATH_DEFINES`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX` */
      if (strcmp(nm, "_USE_MATH_DEFINES") == 0 ||
          strcmp(nm, "WIN32_LEAN_AND_MEAN") == 0 ||
          strcmp(nm, "NOMINMAX") == 0) {
        int already_g = 0;
        if (pk > 0 && (toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFDEF)) {
          rc = msvc_tok_contains_str(&toks[pk - 1], nm, &already_g);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!already_g) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append_n(&sb, 3, "#ifndef ", nm, "\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append_len(&sb, s, len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append(&sb, "\n#endif");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          olen = sb.len;
          rc = cdd_pool_string_safe(tree, sb.data, &pooled);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, t->kind, pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        continue;
      }

      /* 3. Guard fallback `#define static_assert(...)` against UCRT C11 */
      if (strcmp(nm, "static_assert") == 0) {
        int already_sa = 0;
        if (pk > 0 && (toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_ELIF)) {
          rc = msvc_tok_contains_str(&toks[pk - 1], "static_assert",
                                     &already_sa);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!already_sa) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append(
              &sb, "#if defined(_MSC_VER) && defined(__STDC_VERSION__) && "
                   "__STDC_VERSION__ >= 201112L\n#ifndef static_assert\n"
                   "#define static_assert _Static_assert\n#endif\n"
                   "#elif !defined(static_assert)\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append_len(&sb, s, len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append(&sb, "\n#endif");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          olen = sb.len;
          rc = cdd_pool_string_safe(tree, sb.data, &pooled);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, t->kind, pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        continue;
      }

      /* 4. Winsock, stdio redirection, `GLOB_ALTDIRFUNC`, & duplicate top-level
            `#define`s */
      {
        int ws_arity = 0;
        int in_stdio = 0;
        int is_glob_alt = (strcmp(nm, "GLOB_ALTDIRFUNC") == 0);
        int is_dup_top = 0;
        size_t wi;

        for (wi = 0; wi < 17; wi++) {
          if (strcmp(nm, k_ws_defs[wi].name) == 0) {
            ws_arity = k_ws_defs[wi].arity;
            break;
          }
        }
        if (ws_arity == 0) {
          for (wi = 0; wi < 9; wi++) {
            if (strcmp(nm, k_stdio_defs[wi]) == 0) {
              in_stdio = 1;
              break;
            }
          }
        }
        if (ws_arity > 0 || in_stdio)
          *out_has_compat_macro = 1;

        if (pp_d == 0) {
          size_t vs = 0;
          size_t ve = len;
          char vbuf[96];
          size_t vl;
          size_t ti;
          int found_top = 0;
          rc = c_low_skip_hspace(s, nm_e, len, &vs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          while (ve > vs && isspace((unsigned char)s[ve - 1])) {
            ve--;
          }
          vl = (ve - vs < 95) ? (ve - vs) : 95;
          memcpy(vbuf, s + vs, vl);
          vbuf[vl] = '\0';
          for (ti = 0; ti < num_top; ti++) {
            if (strcmp(top_names[ti], nm) == 0) {
              found_top = 1;
              if (strcmp(top_vals[ti], vbuf) != 0)
                is_dup_top = 1;
              CDD_SNPRINTF(top_vals[ti], sizeof(top_vals[0]), "%s", vbuf);
              break;
            }
          }
          if (!found_top && num_top < 32) {
            CDD_SNPRINTF(top_names[num_top], sizeof(top_names[0]), "%s", nm);
            CDD_SNPRINTF(top_vals[num_top], sizeof(top_vals[0]), "%s", vbuf);
            num_top++;
          }
        }

        if (ws_arity > 0 || in_stdio || is_glob_alt || is_dup_top) {
          int already_u = 0;
          size_t chk_i = 0;
          if (pk >= 1 && toks[pk - 1].kind == CDD_TOKEN_OTHER) {
            chk_i = pk;
          } else if (pk >= 2 && toks[pk - 1].kind == CDD_TOKEN_PREPROC_ENDIF &&
                     toks[pk - 2].kind == CDD_TOKEN_OTHER) {
            chk_i = pk - 1;
          }
          if (chk_i > 0) {
            int is_u = 0;
            size_t us = 0;
            size_t ue = 0;
            rc = msvc_parse_undef_tok(&toks[chk_i - 1], &is_u, &us, &ue);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_u && ue - us == id_l &&
                memcmp(toks[chk_i - 1].start + us, nm, id_l) == 0) {
              already_u = 1;
            }
          }
          if (!already_u) {
            struct c_low_strbuf_t sb;
            const char *pooled = NULL;
            size_t olen;
            int upgraded_ws = 0;
            memset(&sb, 0, sizeof(sb));
            rc = c_low_sb_append_n(&sb, 5, "#ifdef ", nm, "\n#undef ", nm,
                                   "\n#endif\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (ws_arity > 0 && !(nm_e < len && s[nm_e] == '(')) {
              size_t bs = 0;
              size_t be = len;
              rc = c_low_skip_hspace(s, nm_e, len, &bs);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              while (be > bs && isspace((unsigned char)s[be - 1])) {
                be--;
              }
              if (be > bs && be - bs < 64 && C_LOW_IS_ID_START(s[bs])) {
                size_t bk = bs + 1;
                while (bk < be && C_LOW_IS_ID_CHAR(s[bk]))
                  bk++;
                if (bk == be &&
                    !(be - bs == id_l && memcmp(s + bs, nm, id_l) == 0)) {
                  char tgt[64];
                  const char *pstr = k_arity_params[ws_arity - 1];
                  memcpy(tgt, s + bs, be - bs);
                  tgt[be - bs] = '\0';
                  rc = c_low_sb_append_n(&sb, 9, "#define ", nm, "(", pstr,
                                         ") ", tgt, "(", pstr, ")");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                  }
                  upgraded_ws = 1;
                }
              }
            }
            if (!upgraded_ws) {
              rc = c_low_sb_append_len(&sb, s, len);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
            }
            olen = sb.len;
            rc = cdd_pool_string_safe(tree, sb.data, &pooled);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_free(&sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, t->kind, pooled, olen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Eliminates `C4273` (`inconsistent dll linkage`) without `/wd4273`
 * across bare `extern int errno;`, `extern` `<time.h>` globals (`tzname`,
 * `timezone`, `daylight`), intra-TU `__declspec(dllimport)` declarations of
 * symbols defined in the same TU, and non-`static` custom fallback definitions
 * of UCRT
 * `_ACRTIMP` POSIX functions (`strdup`, `putenv`, `isatty`, etc.).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions in `tree`.
 * @param[in] num_fns Number of entries in `fn_ranges`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_c4273_dll_linkage(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  static const char *const k_ucrt_fns[] = {
      "strdup", "_strdup", "putenv",  "_putenv",  "tzset",    "_tzset",
      "isatty", "_isatty", "fileno",  "_fileno",  "fdopen",   "_fdopen",
      "popen",  "_popen",  "pclose",  "_pclose",  "getcwd",   "_getcwd",
      "chdir",  "_chdir",  "mkdir",   "_mkdir",   "rmdir",    "_rmdir",
      "unlink", "_unlink", "chmod",   "_chmod",   "umask",    "_umask",
      "access", "_access", "lseek",   "_lseek",   "dup",      "_dup",
      "dup2",   "_dup2",   "stricmp", "_stricmp", "strnicmp", "_strnicmp"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  char init_vars[32][64];
  size_t num_init_vars = 0;
  struct msvc_pp_bd_t pp;
  int pd = 0;
  size_t i;
  size_t fi;
  cdd_c_error_t rc;

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd != 0)
      continue;
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd == 0 && i > 0 && t->kind == CDD_TOKEN_ASSIGN &&
        toks[i - 1].kind == CDD_TOKEN_IDENTIFIER && toks[i - 1].length < 64 &&
        num_init_vars < 32) {
      memcpy(init_vars[num_init_vars], toks[i - 1].start, toks[i - 1].length);
      init_vars[num_init_vars][toks[i - 1].length] = '\0';
      num_init_vars++;
    }
    if (pd == 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "extern", 6) == 0) {
      if (i + 3 < n && toks[i + 1].kind == CDD_TOKEN_KEYWORD_INT &&
          toks[i + 2].length == 5 &&
          memcmp(toks[i + 2].start, "errno", 5) == 0 &&
          toks[i + 3].kind == CDD_TOKEN_SEMICOLON) {
        rc = msvc_replace_token_span(
            tree, i, i + 3,
            "\n#if !defined(_MSC_VER) && !defined(errno)\nextern int "
            "errno;\n#endif\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i += 3;
        continue;
      }
      {
        size_t sk = i + 1;
        int has_par = 0;
        int has_time_g = 0;
        while (sk < n && toks[sk].kind != CDD_TOKEN_SEMICOLON) {
          if (toks[sk].kind == CDD_TOKEN_LPAREN ||
              toks[sk].kind == CDD_TOKEN_LBRACE) {
            has_par = 1;
            if (toks[sk].kind == CDD_TOKEN_LBRACE)
              break;
          } else if (toks[sk].kind == CDD_TOKEN_IDENTIFIER &&
                     ((toks[sk].length == 6 &&
                       memcmp(toks[sk].start, "tzname", 6) == 0) ||
                      (toks[sk].length == 8 &&
                       memcmp(toks[sk].start, "timezone", 8) == 0) ||
                      (toks[sk].length == 8 &&
                       memcmp(toks[sk].start, "daylight", 8) == 0))) {
            has_time_g = 1;
          }
          sk++;
        }
        if (has_time_g && !has_par && sk < n) {
          char st_s[192];
          char repl[288];
          rc = c_low_slice_text(toks, i, sk + 1, st_s, sizeof(st_s));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl, sizeof(repl),
                       "\n#if !defined(_MSC_VER)\n%s\n#else\n"
                       "#include <time.h>\n#endif\n",
                       st_s);
          rc = msvc_replace_token_span(tree, i, sk, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = sk;
          continue;
        }
      }
    }
  }

  /* Intra-TU `__declspec(dllimport)` on a symbol defined in this TU */
  for (i = 0; i + 4 < n; i++) {
    if (toks[i].length == 10 && memcmp(toks[i].start, "__declspec", 10) == 0 &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN && toks[i + 2].length == 9 &&
        memcmp(toks[i + 2].start, "dllimport", 9) == 0 &&
        toks[i + 3].kind == CDD_TOKEN_RPAREN) {
      size_t k = i + 4;
      int dpd = 0;
      size_t fn_lp = 0;
      size_t var_id = 0;
      int saw_eq = 0;
      int is_def = 0;
      while (k < n) {
        enum cdd_token_kind_t kk = toks[k].kind;
        if (kk == CDD_TOKEN_LPAREN) {
          if (dpd == 0 && fn_lp == 0 && !saw_eq)
            fn_lp = k;
          dpd++;
        } else if (kk == CDD_TOKEN_RPAREN) {
          if (dpd > 0)
            dpd--;
        } else if (dpd == 0) {
          if (kk == CDD_TOKEN_IDENTIFIER && !saw_eq)
            var_id = k;
          else if (kk == CDD_TOKEN_ASSIGN)
            saw_eq = 1;
          else if (kk == CDD_TOKEN_LBRACE) {
            is_def = 1;
            break;
          } else if (kk == CDD_TOKEN_SEMICOLON) {
            if (saw_eq)
              is_def = 1;
            break;
          }
        }
        k++;
      }
      if (!is_def) {
        size_t sym_i = (fn_lp > i + 4) ? (fn_lp - 1) : var_id;
        if (sym_i > 0 && toks[sym_i].kind == CDD_TOKEN_IDENTIFIER &&
            toks[sym_i].length < 64) {
          size_t vi;
          for (fi = 0; fi < num_fns; fi++) {
            if (strlen(fn_ranges[fi].name) == toks[sym_i].length &&
                memcmp(fn_ranges[fi].name, toks[sym_i].start,
                       toks[sym_i].length) == 0) {
              is_def = 1;
              break;
            }
          }
          for (vi = 0; !is_def && vi < num_init_vars; vi++) {
            if (strlen(init_vars[vi]) == toks[sym_i].length &&
                memcmp(init_vars[vi], toks[sym_i].start, toks[sym_i].length) ==
                    0) {
              is_def = 1;
            }
          }
        }
      }
      if (is_def) {
        rc = replace_token_with_text(tree, &toks[i + 2], CDD_TOKEN_IDENTIFIER,
                                     "dllexport", 9);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  /* Non-`static` top-level function definitions colliding with UCRT dllimport
   */
  for (fi = 0; fi < num_fns; fi++) {
    size_t uk;
    int matched_u = 0;
    if (fn_ranges[fi].is_static)
      continue;
    for (uk = 0; uk < sizeof(k_ucrt_fns) / sizeof(k_ucrt_fns[0]); uk++) {
      if (strcmp(fn_ranges[fi].name, k_ucrt_fns[uk]) == 0) {
        matched_u = 1;
        break;
      }
    }
    if (matched_u) {
      const char *fnm = fn_ranges[fi].name;
      size_t flen = strlen(fnm);
      size_t anchor = fn_ranges[fi].start_tok;
      size_t st_s = 0;
      size_t k;
      memset(&pp, 0, sizeof(pp));
      pd = 0;
      for (k = 0; k < fn_ranges[fi].start_tok; k++) {
        rc = msvc_pp_brace_step(&pp, &toks[k]);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pp.bd != 0)
          continue;
        if (toks[k].kind >= CDD_TOKEN_PREPROC_INCLUDE &&
            toks[k].kind <= CDD_TOKEN_PREPROC_PRAGMA) {
          if (pd == 0)
            st_s = k + 1;
          continue;
        }
        if (toks[k].kind == CDD_TOKEN_LPAREN) {
          if (pd == 0 && k > st_s && toks[k - 1].length == flen &&
              memcmp(toks[k - 1].start, fnm, flen) == 0) {
            anchor = st_s;
            break;
          }
          pd++;
        } else if (toks[k].kind == CDD_TOKEN_RPAREN && pd > 0) {
          pd--;
        } else if (pd == 0 && (toks[k].kind == CDD_TOKEN_SEMICOLON ||
                               toks[k].kind == CDD_TOKEN_RBRACE)) {
          st_s = k + 1;
        }
      }
      {
        int has_awm_tu = 0;
        rc = msvc_tok_contains_str(&toks[anchor], "__awm_tu_", &has_awm_tu);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!has_awm_tu && anchor > 0) {
          rc = msvc_tok_contains_str(&toks[anchor - 1], "__awm_tu_",
                                     &has_awm_tu);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!has_awm_tu) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append_n(&sb, 7, "\n#undef ", fnm, "\n#define ", fnm,
                                 " __awm_tu_", fnm, "\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (fnm[0] != '_') {
            rc = c_low_sb_append_n(&sb, 7, "#undef _", fnm, "\n#define _", fnm,
                                   " __awm_tu_", fnm, "\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_sb_append_len(&sb, (const char *)toks[anchor].start,
                                   toks[anchor].length);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          olen = sb.len;
          rc = cdd_pool_string_safe(tree, sb.data, &pooled);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &toks[anchor], toks[anchor].kind,
                                       pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Under `--with-auto-win-msvc`, rewrites non-call (value /
 * function-pointer) identifier references to macro-redirected POSIX `stat`,
 * `lstat`, and `fstat` to exact-signature `posix_stat_func`, `posix_lstat`, and
 * `posix_fstat` (`gawk` `io.c:3440`, `extension/filefuncs.c:465,481`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_posix_stat_fn_ptrs(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const struct {
    const char *src;
    size_t slen;
    const char *dst;
    size_t dlen;
  } k_map[3] = {{"stat", 4, "posix_stat_func", 15},
                {"lstat", 5, "posix_lstat", 11},
                {"fstat", 5, "posix_fstat", 11}};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    size_t mi;
    int matched = -1;
    size_t pk = 0;
    size_t nk = 0;
    int is_shadowed = 0;
    cdd_cst_scope_t *cur_sc = sem_env->global_scope;
    const cdd_cst_scope_t *sc_it;

    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    for (mi = 0; mi < 3; mi++) {
      if (t->length == k_map[mi].slen &&
          memcmp(t->start, k_map[mi].src, k_map[mi].slen) == 0) {
        matched = (int)mi;
        break;
      }
    }
    if (matched < 0)
      continue;

    rc = c_low_next_nz(toks, i + 1, n, &nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nk < n && toks[nk].kind == CDD_TOKEN_LPAREN)
      continue;

    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk > 0) {
      const cdd_token_t *pt = &toks[pk - 1];
      if (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
          pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
          (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
          (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0) ||
          (pt->length == 4 && memcmp(pt->start, "goto", 4) == 0)) {
        continue;
      }
      if (nk < n && toks[nk].kind == CDD_TOKEN_COLON &&
          (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_LBRACE ||
           pt->kind == CDD_TOKEN_RBRACE)) {
        continue;
      }
    }

    rc = msvc_find_scope_for_token(sem_env->global_scope, t, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (sc_it = cur_sc; sc_it != NULL && !is_shadowed; sc_it = sc_it->parent) {
      const cdd_cst_symbol_t *it;
      for (it = sc_it->symbols; it != NULL; it = it->next) {
        if (strcmp(it->name, k_map[matched].src) == 0 &&
            (it->kind == CDD_CST_SYMBOL_VARIABLE ||
             it->kind == CDD_CST_SYMBOL_TYPEDEF ||
             it->kind == CDD_CST_SYMBOL_ENUM_CONSTANT)) {
          is_shadowed = 1;
          break;
        }
      }
    }
    if (is_shadowed)
      continue;

    rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                 k_map[matched].dst, k_map[matched].dlen);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recognizes undeclared GNU/POSIX string functions (`mempcpy`,
 * `memrchr`, `strchrnul`, `stpcpy`, `stpncpy`, `strsignal` — fixing MSVC
 * `C4013` / `C2113` across `dash`), injecting `#include "posix-strings.h"`
 * under
 * `--with-auto-win-msvc` or portable ISO C helpers otherwise.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] with_awm Non-zero when `--with-auto-win-msvc` is active.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_inject_gnu_string_helpers(cdd_cst_tree_t *tree, int with_awm) {
  static const char *const k_gnu_strs[6] = {"mempcpy", "memrchr", "strchrnul",
                                            "stpcpy",  "stpncpy", "strsignal"};
  static const char *const k_gnu_shims[6] = {
      ("#ifndef __CDD_MEMPCPY_DEFINED\n#define __CDD_MEMPCPY_DEFINED\n"
       "__CDD_STR_INL void *__cdd_mempcpy(void *d, const void *s, size_t n) {\n"
       "  return (void *)((char *)memcpy(d, s, n) + n);\n}\n"
       "#undef mempcpy\n#define mempcpy __cdd_mempcpy\n#endif\n"),
      ("#ifndef __CDD_MEMRCHR_DEFINED\n#define __CDD_MEMRCHR_DEFINED\n"
       "__CDD_STR_INL void *__cdd_memrchr(const void *s, int c, size_t n) {\n"
       "  const unsigned char *p = (const unsigned char *)s + n;\n"
       "  unsigned char uc = (unsigned char)c;\n"
       "  while (n-- > 0) { if (*--p == uc) return (void *)p; }\n"
       "  return (void *)0;\n}\n"
       "#undef memrchr\n#define memrchr __cdd_memrchr\n#endif\n"),
      ("#ifndef __CDD_STRCHRNUL_DEFINED\n#define __CDD_STRCHRNUL_DEFINED\n"
       "__CDD_STR_INL char *__cdd_strchrnul(const char *s, int c) {\n"
       "  char ch = (char)c;\n"
       "  while (*s != '\\0' && *s != ch) s++;\n"
       "  return (char *)s;\n}\n"
       "#undef strchrnul\n#define strchrnul __cdd_strchrnul\n#endif\n"),
      ("#ifndef __CDD_STPCPY_DEFINED\n#define __CDD_STPCPY_DEFINED\n"
       "__CDD_STR_INL char *__cdd_stpcpy(char *d, const char *s) {\n"
       "  size_t n = strlen(s);\n  memcpy(d, s, n + 1);\n  return d + n;\n}\n"
       "#undef stpcpy\n#define stpcpy __cdd_stpcpy\n#endif\n"),
      ("#ifndef __CDD_STPNCPY_DEFINED\n#define __CDD_STPNCPY_DEFINED\n"
       "__CDD_STR_INL char *__cdd_stpncpy(char *d, const char *s, size_t n) {\n"
       "  size_t l = strlen(s);\n"
       "  if (l > n) { memcpy(d, s, n); return d + n; }\n"
       "  memcpy(d, s, l);\n  memset(d + l, 0, n - l);\n  return d + l;\n}\n"
       "#undef stpncpy\n#define stpncpy __cdd_stpncpy\n#endif\n"),
      ("#ifndef __CDD_STRSIGNAL_DEFINED\n#define __CDD_STRSIGNAL_DEFINED\n"
       "__CDD_STR_INL char *__cdd_strsignal(int sig) {\n"
       "  return sig > 0 ? (char *)\"Signal\" : (char *)\"Unknown signal\";\n"
       "}\n#undef strsignal\n#define strsignal __cdd_strsignal\n#endif\n")};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  int has_pstr_inc = 0;
  uint32_t decl_mask = 0;
  uint32_t used_mask = 0;
  size_t i;
  size_t gi;
  cdd_c_error_t rc;

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_inc = 0;
      rc = msvc_tok_contains_str(t, "posix-strings.h", &has_inc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_inc)
        has_pstr_inc = 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *dp = (const char *)t->start;
      size_t p = 0;
      size_t ns = 0;
      size_t ne;
      rc = c_low_skip_hspace(dp, 1, t->length, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(dp, p + 6, t->length, &ns);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ne = ns;
      while (ne < t->length && C_LOW_IS_ID_CHAR(dp[ne]))
        ne++;
      for (gi = 0; gi < 6; gi++) {
        size_t gl = strlen(k_gnu_strs[gi]);
        if (ne - ns == gl && memcmp(dp + ns, k_gnu_strs[gi], gl) == 0) {
          decl_mask |= ((uint32_t)1u << (unsigned int)gi);
        }
      }
      continue;
    }
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    for (gi = 0; gi < 6; gi++) {
      size_t gl = strlen(k_gnu_strs[gi]);
      if (t->length == gl && memcmp(t->start, k_gnu_strs[gi], gl) == 0) {
        size_t pk = 0;
        size_t nk = 0;
        size_t bp;
        int is_member = 0;
        int has_ty_pfx = 0;
        rc = c_low_prev_nz(toks, i, &pk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, i + 1, n, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pk > 0) {
          const cdd_token_t *pt = &toks[pk - 1];
          is_member =
              (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
               pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
               (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0));
        }
        if (is_member)
          break;
        bp = pk;
        while (bp > 0) {
          int is_cvr = 0;
          if (toks[bp - 1].length == 0 || toks[bp - 1].kind == CDD_TOKEN_STAR) {
            bp--;
            continue;
          }
          rc = c_low_is_cvr_qual_tok(&toks[bp - 1], &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cvr) {
            bp--;
            continue;
          }
          break;
        }
        if (bp > 0) {
          const cdd_token_t *bt = &toks[bp - 1];
          int is_ctrl = 0;
          int is_ty = 0;
          rc = msvc_is_non_decl_stmt_kw(bt, &is_ctrl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_ctrl) {
            rc = msvc_is_c_type_kw(bt, &is_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_ty || bt->kind == CDD_TOKEN_IDENTIFIER)
              has_ty_pfx = 1;
          }
        }
        if (has_ty_pfx && nk < n &&
            (toks[nk].kind == CDD_TOKEN_LPAREN ||
             toks[nk].kind == CDD_TOKEN_SEMICOLON ||
             toks[nk].kind == CDD_TOKEN_ASSIGN ||
             toks[nk].kind == CDD_TOKEN_COMMA ||
             toks[nk].kind == CDD_TOKEN_RPAREN ||
             toks[nk].kind == CDD_TOKEN_LBRACKET)) {
          decl_mask |= ((uint32_t)1u << (unsigned int)gi);
        } else {
          used_mask |= ((uint32_t)1u << (unsigned int)gi);
        }
        break;
      }
    }
  }

  used_mask &= ~decl_mask;
  if (used_mask == 0 || (with_awm && has_pstr_inc))
    return CDD_C_SUCCESS;

  {
    struct c_low_strbuf_t sb;
    const char *pooled = NULL;
    size_t olen;
    memset(&sb, 0, sizeof(sb));
    if (with_awm) {
      rc = c_low_sb_append(&sb, "#include \"posix-strings.h\"\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else {
      rc = c_low_sb_append(
          &sb,
          "#include <stddef.h>\n#include <string.h>\n"
          "#ifndef __CDD_STR_INL\n"
          "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
          "#define __CDD_STR_INL static __inline\n"
          "#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L\n"
          "#define __CDD_STR_INL static inline\n"
          "#elif defined(__GNUC__)\n"
          "#define __CDD_STR_INL static __inline__\n"
          "#else\n"
          "#define __CDD_STR_INL static\n"
          "#endif\n#endif\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      for (gi = 0; gi < 6; gi++) {
        if ((used_mask & ((uint32_t)1u << (unsigned int)gi)) != 0) {
          rc = c_low_sb_append(&sb, k_gnu_shims[gi]);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
        }
      }
    }
    rc = c_low_sb_append_len(&sb, (const char *)toks[0].start, toks[0].length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    olen = sb.len;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return replace_token_with_text(tree, &toks[0], toks[0].kind, pooled, olen);
  }
}

/**
 * @brief Indexes top-level function definitions `[start_tok, body_lb_tok,
 * end_tok]` across `tree->base_tokens` with preprocessor-conditional brace
 * balancing.
 *
 * @param[in] tree Owning CST tree.
 * @param[in,out] io_fns Dynamic array of indexed function spans.
 * @param[in,out] io_num Number of indexed functions.
 * @param[in,out] io_cap Allocated capacity of `*io_fns`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_index_top_level_fns(
    const cdd_cst_tree_t *tree, struct msvc_fn_range_t **io_fns, size_t *io_num,
    size_t *io_cap) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  struct msvc_pp_bd_t fn_pp;
  int fpd = 0;
  size_t fstmt_s = 0;
  size_t cur_fn_s = 0;
  size_t cur_body_lb = 0;
  size_t cur_lp_idx = 0;
  int saw_lp = 0;
  int in_fn = 0;
  size_t i;
  cdd_c_error_t rc;

  *io_num = 0;
  memset(&fn_pp, 0, sizeof(fn_pp));
  for (i = 0; i < total; i++) {
    enum cdd_token_kind_t fk = toks[i].kind;
    int prev_fbd = fn_pp.bd;
    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&fn_pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fk >= CDD_TOKEN_PREPROC_INCLUDE && fk <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (fn_pp.bd == 0 && fpd == 0 && !saw_lp)
        fstmt_s = i + 1;
    } else if (fk == CDD_TOKEN_LPAREN) {
      if (fn_pp.bd == 0 && fpd == 0 && !saw_lp) {
        saw_lp = 1;
        cur_lp_idx = i;
      }
      fpd++;
    } else if (fk == CDD_TOKEN_RPAREN && fpd > 0) {
      fpd--;
    } else if (fk == CDD_TOKEN_SEMICOLON && fn_pp.bd == 0 && fpd == 0) {
      fstmt_s = i + 1;
      saw_lp = 0;
    } else if (fk == CDD_TOKEN_LBRACE && prev_fbd == 0) {
      if (saw_lp &&
          !(cur_lp_idx > fstmt_s && toks[cur_lp_idx - 1].length == 7 &&
            memcmp(toks[cur_lp_idx - 1].start, "GLOBALS", 7) == 0)) {
        cur_fn_s = fstmt_s;
        cur_body_lb = i;
        in_fn = 1;
      }
    } else if (fk == CDD_TOKEN_RBRACE && prev_fbd > 0 && fn_pp.bd == 0) {
      if (in_fn) {
        size_t hk;
        int fn_is_static = 0;
        size_t n_idx = *io_num;
        rc = msvc_vec_ensure_cap((void **)io_fns, n_idx, io_cap,
                                 sizeof(**io_fns));
        if (rc != CDD_C_SUCCESS)
          return rc;
        (*io_fns)[n_idx].start_tok = cur_fn_s;
        (*io_fns)[n_idx].body_lb_tok = cur_body_lb;
        (*io_fns)[n_idx].end_tok = i;
        (*io_fns)[n_idx].name[0] = '\0';
        for (hk = cur_fn_s; hk < cur_body_lb; hk++) {
          if (toks[hk].length == 6 &&
              memcmp(toks[hk].start, "static", 6) == 0) {
            fn_is_static = 1;
            break;
          }
        }
        (*io_fns)[n_idx].is_static = fn_is_static;
        if (cur_lp_idx > cur_fn_s &&
            toks[cur_lp_idx - 1].kind == CDD_TOKEN_IDENTIFIER &&
            toks[cur_lp_idx - 1].length < 64) {
          const cdd_token_t *nt = &toks[cur_lp_idx - 1];
          memcpy((*io_fns)[n_idx].name, nt->start, nt->length);
          (*io_fns)[n_idx].name[nt->length] = '\0';
        }
        *io_num = n_idx + 1;
        in_fn = 0;
      }
      fstmt_s = i + 1;
      saw_lp = 0;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `word[0..wlen)` onto `buf` separated by a single space when
 * `*io_pos > 0` and sufficient capacity remains.
 *
 * @param[in,out] buf Destination character buffer.
 * @param[in] cap Total capacity of `buf`.
 * @param[in,out] io_pos Current NUL-terminated length in `buf`.
 * @param[in] word Source character bytes.
 * @param[in] wlen Number of bytes in `word`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_append_word_buf(char *buf, size_t cap,
                                                     size_t *io_pos,
                                                     const uint8_t *word,
                                                     size_t wlen) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Looks up a symbol of exact `expected_kind` in `scope` (filtering out
 * same-namespace symbols of different kinds, e.g. `VARIABLE` vs `TYPEDEF`).
 *
 * @param[in] scope Lexical scope chain to search.
 * @param[in] name Null-terminated identifier name.
 * @param[in] expected_kind Required `cdd_cst_symbol_kind_t`.
 * @param[out] out_sym Receives matching symbol pointer, or `NULL` if none.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_exact_sym(
    const cdd_cst_scope_t *scope, const char *name,
    enum cdd_cst_symbol_kind_t expected_kind, cdd_cst_symbol_t **out_sym) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Locates the `(`..`)` span and top-level `;` separators of a `for`
 * header starting at `for_tok` (`toks[for_tok]` is `for`).
 *
 * @param[in] toks Base token array.
 * @param[in] for_tok Token index of `for`.
 * @param[in] limit Exclusive upper bound token index.
 * @param[out] out_lp Receives index of opening `(` (or 0 if invalid).
 * @param[out] out_rp Receives index of matching `)` (or `limit`).
 * @param[out] out_semi1 Receives index of first top-level `;` (or 0).
 * @param[out] out_semi2 Receives index of second top-level `;` (or 0).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_find_for_header_semis(
    const cdd_token_t *toks, size_t for_tok, size_t limit, size_t *out_lp,
    size_t *out_rp, size_t *out_semi1, size_t *out_semi2) {
  size_t flp = 0;
  size_t frp = limit;
  int fpd = 0;
  size_t fk;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Checks if `toks[hk]` is a control-header keyword (`if`, `while`,
 * `switch`, or `for`) whose `( ... )` precedes an inner statement.
 *
 * @param[in] toks Base token array.
 * @param[in] st_s Candidate statement start index.
 * @param[in] rp_idx Closing `)` index.
 * @param[out] out_is_hdr Set to 1 if `st_s` begins a parenthesized header.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_paren_ctrl_hdr(const cdd_token_t *toks,
                                                       size_t st_s,
                                                       size_t rp_idx,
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

/**
 * @brief Non-destructively prepends `prefix` onto the first non-empty token and
 * appends `suffix` onto the last non-empty token in `[s..e_excl)`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[in] prefix Null-terminated prefix string.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_wrap_nz_span(cdd_cst_tree_t *tree,
                                                  size_t s, size_t e_excl,
                                                  const char *prefix,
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

/**
 * @brief Extracted formal parameter declarator metadata for a C function
 * definition.
 */
struct msvc_fn_param_decl_t {
  size_t name_tok;   /**< Token index of the parameter identifier */
  int is_reg;        /**< 1 if declared with `register` storage class */
  int is_decayed_fn; /**< 1 if function-type param `int fn(int)` without `(*)`
                      */
};

/**
 * @brief Extracts named formal parameters from function definition `fn`
 * (`fn->start_tok .. fn->body_lb_tok`).
 *
 * @param[in] toks Base token array.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] fn Function range descriptor.
 * @param[out] out_params Output buffer receiving named parameter descriptors.
 * @param[in] max_params Capacity of `out_params`.
 * @param[out] out_num Number of named parameters extracted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_extract_fn_param_decls(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_fn_range_t *fn, struct msvc_fn_param_decl_t *out_params,
    size_t max_params, size_t *out_num) {
  static const char *const k_non_names[] = {
      "void",         "char",     "short",    "int",       "long",
      "float",        "double",   "signed",   "unsigned",  "_Bool",
      "bool",         "const",    "volatile", "restrict",  "__restrict",
      "__restrict__", "register", "struct",   "union",     "enum",
      "size_t",       "ssize_t",  "SSIZE_T",  "ptrdiff_t", "intptr_t",
      "uintptr_t",    "int8_t",   "uint8_t",  "int16_t",   "uint16_t",
      "int32_t",      "uint32_t", "int64_t",  "uint64_t",  "wchar_t",
      "wint_t",       "char16_t", "char32_t", "__int64"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t rp = 0;
  size_t lp = 0;
  size_t pk = 0;
  int pd;
  size_t seg_s;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
        int eq_reg = 0;
        if (toks[sk].length == 0)
          continue;
        nz_cnt++;
        rc = c_low_tok_eq(&toks[sk], "register", &eq_reg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_reg)
          is_reg = 1;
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
        } else if (spd == 0 && !is_decayed_fn &&
                   toks[sk].kind == CDD_TOKEN_IDENTIFIER) {
          int is_kw = 0;
          int prev_agg = 0;
          rc = msvc_tok_in_words(&toks[sk], k_non_names,
                                 sizeof(k_non_names) / sizeof(k_non_names[0]),
                                 &is_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_kw && sk > ps) {
            rc = msvc_tok_in_words(&toks[sk - 1], k_agg_kws, 3, &prev_agg);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!is_kw && !prev_agg)
            plain_name = sk;
        }
      }

      if (*out_num >= max_params)
        break;
      if (fptr_name != 0) {
        out_params[*out_num].name_tok = fptr_name;
        out_params[*out_num].is_reg = is_reg;
        out_params[*out_num].is_decayed_fn = 0;
        (*out_num)++;
      } else if (plain_name != 0 && nz_cnt >= 2) {
        size_t nk = 0;
        int is_td_only = 0;
        rc = c_low_next_nz(toks, plain_name + 1, pe, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nk < pe && toks[nk].kind == CDD_TOKEN_STAR) {
          is_td_only = 1;
        } else if (toks[plain_name].length < 96) {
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
          (*out_num)++;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Descriptor for a single variable declarator parsed from a C
 * declaration statement.
 */
struct msvc_local_var_decl_t {
  size_t id_tok;       /**< Token index of declared variable identifier */
  size_t eq_tok;       /**< Token index of `=` if initialized, else 0 */
  size_t init_end_tok; /**< Exclusive end token index of initializer expr */
  int ptr_stars;       /**< Number of leading `*` pointer indirections */
  int is_arr_or_fn;    /**< 1 if array `[...]` or function/fn-ptr declarator */
};

/**
 * @brief Parses candidate C statement `toks[st_s..st_semi]` (`toks[st_semi]` is
 * `;`) to determine if it is a declaration statement and extracts any declared
 * variable identifiers and scalar initializers.
 *
 * @param[in] toks Base token array.
 * @param[in] cur_sc Enclosing lexical scope for typedef vs variable lookup.
 * @param[in] st_s Inclusive start token index of statement.
 * @param[in] st_semi Index of terminating `;` token.
 * @param[out] out_is_decl Set to 1 if `toks[st_s..st_semi]` is a declaration.
 * @param[out] out_is_ext_or_td Set to 1 if `typedef` or `extern` declaration.
 * @param[out] out_base_ty Receives clean base type specifier string.
 * @param[in] base_ty_cap Capacity of `out_base_ty`.
 * @param[out] out_decls Output array of extracted variable declarators.
 * @param[in] max_decls Capacity of `out_decls`.
 * @param[out] out_num_decls Number of variable declarators written.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_stmt_var_decls(
    const cdd_token_t *toks, const cdd_cst_scope_t *cur_sc, size_t st_s,
    size_t st_semi, int *out_is_decl, int *out_is_ext_or_td, char *out_base_ty,
    size_t base_ty_cap, struct msvc_local_var_decl_t *out_decls,
    size_t max_decls, size_t *out_num_decls) {
  static const char *const k_storage_quals[] = {
      "const",        "volatile", "restrict",   "__restrict",
      "__restrict__", "static",   "register",   "auto",
      "inline",       "__inline", "__inline__", "_Atomic"};
  static const char *const k_builtin_specs[] = {
      "void",     "char",     "short",     "int",      "long",      "float",
      "double",   "signed",   "unsigned",  "_Bool",    "bool",      "size_t",
      "ssize_t",  "SSIZE_T",  "ptrdiff_t", "intptr_t", "uintptr_t", "int8_t",
      "uint8_t",  "int16_t",  "uint16_t",  "int32_t",  "uint32_t",  "int64_t",
      "uint64_t", "wchar_t",  "wint_t",    "char16_t", "char32_t",  "__int64",
      "intmax_t", "uintmax_t"};
  static const char *const k_asm_kws[] = {"asm", "__asm", "__asm__"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t s0 = 0;
  size_t s1 = 0;
  int is_td = 0;
  int is_ctrl = 0;
  int is_asm = 0;
  int is_ds = 0;
  int is_sq = 0;
  int is_dspec = 0;
  int looks_decl = 0;
  size_t spec_end;
  size_t bpos = 0;
  int got_user_ty = 0;
  int saw_builtin_ty = 0;
  size_t seg_s;
  size_t k;
  int nd;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  *out_is_ext_or_td = 0;
  out_base_ty[0] = '\0';
  *out_num_decls = 0;

  rc = c_low_next_nz(toks, st_s, st_semi + 1, &s0);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (toks[s0].kind > CDD_TOKEN_IDENTIFIER) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_tok_eq(&toks[s0], "typedef", &is_td);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_td) {
    *out_is_decl = 1;
    *out_is_ext_or_td = 1;
    return CDD_C_SUCCESS;
  }
  rc = msvc_is_non_decl_stmt_kw(&toks[s0], &is_ctrl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_tok_in_words(&toks[s0], k_asm_kws, 3, &is_asm);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ctrl || is_asm)
    return CDD_C_SUCCESS;

  rc = c_low_next_nz(toks, s0 + 1, st_semi + 1, &s1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (s1 < st_semi && toks[s1].kind == CDD_TOKEN_COLON)
    return CDD_C_SUCCESS;

  rc = msvc_is_decl_starter_kw(&toks[s0], &is_ds);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_ds) {
    rc = msvc_tok_in_words(&toks[s0], k_storage_quals,
                           sizeof(k_storage_quals) / sizeof(k_storage_quals[0]),
                           &is_sq);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = c_low_tok_eq(&toks[s0], "__declspec", &is_dspec);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ds || is_sq || is_dspec) {
    looks_decl = 1;
  } else if (s1 < st_semi) {
    if (toks[s1].kind == CDD_TOKEN_IDENTIFIER) {
      looks_decl = 1;
    } else if (toks[s1].kind == CDD_TOKEN_STAR) {
      size_t after_star = s1 + 1;
      for (;;) {
        int is_cvr = 0;
        rc = c_low_next_nz(toks, after_star, st_semi + 1, &after_star);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (toks[after_star].kind == CDD_TOKEN_STAR) {
          after_star++;
          continue;
        }
        rc = c_low_is_cvr_qual_tok(&toks[after_star], &is_cvr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_cvr)
          break;
        after_star++;
      }
      if (toks[after_star].kind == CDD_TOKEN_IDENTIFIER) {
        size_t after_id = 0;
        rc = c_low_next_nz(toks, after_star + 1, st_semi + 1, &after_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (toks[after_id].kind == CDD_TOKEN_ASSIGN ||
            toks[after_id].kind == CDD_TOKEN_LBRACKET) {
          looks_decl = 1;
        } else if ((toks[after_id].kind == CDD_TOKEN_SEMICOLON ||
                    toks[after_id].kind == CDD_TOKEN_COMMA) &&
                   toks[s0].length < 96) {
          char tnm[96];
          cdd_cst_symbol_t *vsym = NULL;
          memcpy(tnm, toks[s0].start, toks[s0].length);
          tnm[toks[s0].length] = '\0';
          rc = msvc_lookup_exact_sym(cur_sc, tnm, CDD_CST_SYMBOL_VARIABLE,
                                     &vsym);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (vsym == NULL) {
            looks_decl = 1;
          }
        }
      }
    }
  }
  if (!looks_decl)
    return CDD_C_SUCCESS;

  *out_is_decl = 1;

  /* Scan declaration specifiers up to first declarator */
  spec_end = s0;
  while (spec_end < st_semi) {
    const cdd_token_t *tk = &toks[spec_end];
    int is_ext_kw = 0;
    int is_td_kw = 0;
    int is_dsp = 0;
    int is_at = 0;
    int is_q = 0;
    int is_agg_kw = 0;
    int is_bi = 0;
    if (tk->length == 0) {
      spec_end++;
      continue;
    }
    rc = c_low_tok_eq(tk, "extern", &is_ext_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_ext_kw) {
      *out_is_ext_or_td = 1;
      spec_end++;
      continue;
    }
    rc = c_low_tok_eq(tk, "typedef", &is_td_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_td_kw) {
      *out_is_ext_or_td = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_tok_eq(tk, "__declspec", &is_dsp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_tok_eq(tk, "_Atomic", &is_at);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_dsp || is_at) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t drp = nx;
        rc = c_low_find_matching_delim(toks, nx, st_semi, &drp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        spec_end = drp + 1;
        continue;
      }
      spec_end = nx;
      continue;
    }
    rc = msvc_tok_in_words(tk, k_storage_quals,
                           sizeof(k_storage_quals) / sizeof(k_storage_quals[0]),
                           &is_q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_q) {
      spec_end++;
      continue;
    }
    if (got_user_ty)
      break;
    rc = msvc_tok_in_words(tk, k_agg_kws, 3, &is_agg_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_agg_kw) {
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      got_user_ty = 1;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &spec_end);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (toks[spec_end].kind == CDD_TOKEN_IDENTIFIER) {
        rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos,
                                  toks[spec_end].start, toks[spec_end].length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &spec_end);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (toks[spec_end].kind == CDD_TOKEN_LBRACE) {
        size_t arb = spec_end;
        rc = c_low_find_matching_rbrace(toks, spec_end, st_semi, &arb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        spec_end = arb + 1;
      }
      continue;
    }
    rc = msvc_tok_in_words(tk, k_builtin_specs,
                           sizeof(k_builtin_specs) / sizeof(k_builtin_specs[0]),
                           &is_bi);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_bi) {
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      saw_builtin_ty = 1;
      spec_end++;
      continue;
    }
    if (!saw_builtin_ty && tk->kind == CDD_TOKEN_IDENTIFIER) {
      size_t nx = 0;
      int nx_bi = 0;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = msvc_tok_in_words(
          &toks[nx], k_builtin_specs,
          sizeof(k_builtin_specs) / sizeof(k_builtin_specs[0]), &nx_bi);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!nx_bi) {
        rc = msvc_tok_in_words(&toks[nx], k_agg_kws, 3, &nx_bi);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (nx_bi) {
        spec_end++;
        continue;
      }
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      got_user_ty = 1;
      spec_end++;
      continue;
    }
    break;
  }

  if (out_base_ty[0] == '\0') {
    CDD_SNPRINTF(out_base_ty, base_ty_cap, "int");
  }
  if (spec_end >= st_semi)
    return CDD_C_SUCCESS;

  /* Parse comma-separated declarators in `[spec_end .. st_semi]` */
  seg_s = spec_end;
  nd = 0;
  for (k = spec_end; k <= st_semi; k++) {
    if (k < st_semi) {
      int delta;
      if (toks[k].length == 0)
        continue;
      delta = C_LOW_TOK_NEST_DELTA(toks[k].kind);
      if (delta > 0) {
        nd++;
        continue;
      }
      if (delta < 0) {
        nd -= (nd > 0);
        continue;
      }
    }
    if (k == st_semi || (nd == 0 && toks[k].kind == CDD_TOKEN_COMMA)) {
      size_t ds = seg_s;
      size_t de = k;
      size_t eq_i = 0;
      size_t decl_end = k;
      int stars = 0;
      int is_arr_fn = 0;
      int is_fn_proto = 0;
      size_t id_i = 0;
      int dpd = 0;
      size_t dk;
      seg_s = k + 1;

      for (dk = ds; dk < de; dk++) {
        int delta;
        if (toks[dk].length == 0)
          continue;
        delta = C_LOW_TOK_NEST_DELTA(toks[dk].kind);
        if (delta > 0) {
          dpd++;
        } else if (delta < 0) {
          dpd -= (dpd > 0);
        } else if (dpd == 0 && toks[dk].kind == CDD_TOKEN_ASSIGN) {
          eq_i = dk;
          decl_end = dk;
          break;
        }
      }

      dpd = 0;
      for (dk = ds; dk < decl_end; dk++) {
        if (toks[dk].length == 0)
          continue;
        if (dpd == 0 && toks[dk].kind == CDD_TOKEN_STAR) {
          stars++;
        } else if (toks[dk].kind == CDD_TOKEN_LPAREN) {
          if (dpd == 0 && id_i != 0) {
            is_fn_proto = 1;
            break;
          }
          if (dpd == 0) {
            size_t fk = 0;
            rc = c_low_next_nz(toks, dk + 1, decl_end + 1, &fk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (toks[fk].kind == CDD_TOKEN_STAR) {
              is_arr_fn = 1;
              fk++;
              for (;;) {
                int is_cvr = 0;
                rc = c_low_next_nz(toks, fk, decl_end + 1, &fk);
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
                id_i = fk;
            }
          }
          dpd++;
        } else if (toks[dk].kind == CDD_TOKEN_LBRACKET) {
          is_arr_fn = 1;
          dpd++;
        } else if (C_LOW_TOK_NEST_DELTA(toks[dk].kind) < 0) {
          dpd -= (dpd > 0);
        } else if ((dpd == 0 || (dpd == 1 && !is_arr_fn)) &&
                   toks[dk].kind == CDD_TOKEN_IDENTIFIER) {
          int is_q = 0;
          rc = msvc_tok_in_words(
              &toks[dk], k_storage_quals,
              sizeof(k_storage_quals) / sizeof(k_storage_quals[0]), &is_q);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_q && id_i == 0)
            id_i = dk;
        }
      }

      if (!is_fn_proto && id_i != 0 && *out_num_decls < max_decls) {
        out_decls[*out_num_decls].id_tok = id_i;
        out_decls[*out_num_decls].eq_tok = eq_i;
        out_decls[*out_num_decls].init_end_tok = de;
        out_decls[*out_num_decls].ptr_stars = stars;
        out_decls[*out_num_decls].is_arr_or_fn = is_arr_fn;
        (*out_num_decls)++;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Renames identifier token `toks[decl_tok]` and all lexical variable
 * references to `old_nm` within `(decl_tok .. scope_end)` to `new_nm`, and
 * updates the corresponding `cdd_cst_symbol_t` name in `sem_env`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] sem_env Active semantic scope environment.
 * @param[in] decl_tok Declaration identifier token index.
 * @param[in] scope_end Exclusive end token index of the variable's scope.
 * @param[in] old_nm Previous NUL-terminated variable identifier.
 * @param[in] new_nm Replacement NUL-terminated variable identifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_apply_shadow_rename(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env, size_t decl_tok,
    size_t scope_end, const char *old_nm, const char *new_nm) {
  static const char *const k_agg_two[] = {"struct", "union"};
  static const char *const k_skip_prev[] = {"struct", "union", "enum", "goto"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t old_l = strlen(old_nm);
  size_t new_l = strlen(new_nm);
  const char *pooled = NULL;
  cdd_cst_scope_t *dsc = sem_env->global_scope;
  cdd_cst_symbol_t *sym;
  size_t k;
  int pend_agg = 0;
  int agg_bd = -1;
  int cur_bd = 0;
  int tern_d = 0;
  cdd_c_error_t rc;

  rc = cdd_pool_string_safe(tree, new_nm, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[decl_tok], &dsc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (sym = dsc->symbols; sym != NULL; sym = sym->next) {
    if (sym->kind == CDD_CST_SYMBOL_VARIABLE &&
        strcmp(sym->name, old_nm) == 0) {
      void *raw_s = NULL;
      rc = gnu_malloc(new_l + 1, &raw_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memcpy(raw_s, new_nm, new_l + 1);
      C_CDD_FREE(sym->name);
      sym->name = (char *)raw_s;
      break;
    }
  }

  rc = replace_token_with_text(tree, &toks[decl_tok], CDD_TOKEN_IDENTIFIER,
                               pooled, new_l);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = decl_tok + 1; k < scope_end; k++) {
    cdd_token_t *tk = &toks[k];
    int is_su = 0;
    if (tk->length == 0)
      continue;
    rc = msvc_tok_in_words(tk, k_agg_two, 2, &is_su);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_su) {
      if (agg_bd < 0)
        pend_agg = 1;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (pend_agg) {
        agg_bd = cur_bd;
        pend_agg = 0;
      }
      cur_bd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      pend_agg = 0;
      cur_bd -= (cur_bd > 0);
      if (agg_bd >= 0 && cur_bd <= agg_bd)
        agg_bd = -1;
      continue;
    }
    if (tk->length == 1 && tk->start[0] == '?') {
      tern_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_COLON && tern_d > 0) {
      tern_d--;
      continue;
    }
    if (tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_STAR ||
        tk->kind == CDD_TOKEN_LPAREN || tk->kind == CDD_TOKEN_RPAREN ||
        tk->kind == CDD_TOKEN_ASSIGN || tk->kind == CDD_TOKEN_COMMA) {
      pend_agg = 0;
    }
    if (agg_bd >= 0 || tk->kind != CDD_TOKEN_IDENTIFIER ||
        tk->length != old_l || memcmp(tk->start, old_nm, old_l) != 0) {
      continue;
    }
    {
      size_t pk = 0;
      size_t nk = 0;
      const cdd_token_t *pt;
      int skip_p = 0;
      rc = c_low_prev_nz(toks, k, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, k + 1, scope_end + 1, &nk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      pt = &toks[pk - 1];
      if (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW)
        continue;
      rc = msvc_tok_in_words(pt, k_skip_prev, 4, &skip_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (skip_p)
        continue;
      if (tern_d == 0 && toks[nk].kind == CDD_TOKEN_COLON) {
        continue;
      }
      rc = replace_token_with_text(tree, tk, CDD_TOKEN_IDENTIFIER, pooled,
                                   new_l);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if file-scope variable `gname` is visible at `fn_start_tok`
 * (either from an included header or declared at file scope before
 * `fn_start_tok`).
 *
 * @param[in] toks Base token array.
 * @param[in] fn_start_tok Start token index of the function.
 * @param[in] gname Global variable name.
 * @param[out] out_vis Set to 1 if `gname` is in scope at `fn_start_tok`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_global_var_visible_before(const cdd_token_t *toks, size_t fn_start_tok,
                                  const char *gname, int *out_vis) {
  static const char *const k_crt_stream_syms[] = {"stdin", "stdout", "stderr",
                                                  "errno", "environ"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t gl = strlen(gname);
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;

  *out_vis = 0;
  for (i = 0; i < 5; i++) {
    if (strcmp(gname, k_crt_stream_syms[i]) == 0)
      return CDD_C_SUCCESS;
  }
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < fn_start_tok; i++) {
    int pbd = pp.bd;
    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pbd == 0 && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i].length == gl && memcmp(toks[i].start, gname, gl) == 0) {
      size_t pk = 0;
      int prev_agg = 0;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = msvc_tok_in_words(&toks[pk - 1], k_agg_kws, 3, &prev_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_agg)
        continue;
      *out_vis = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Active local variable entry tracked during lexical shadow renaming.
 */
struct msvc_active_local_t {
  char name[96];    /**< Effective identifier in scope */
  int depth;        /**< Block nesting depth (`0` = function top level) */
  size_t scope_end; /**< Exclusive end token index of enclosing scope */
};

/**
 * @brief Checks if local or `for`-init declaration `decl_tok` shadows an active
 * outer local/parameter or visible file-scope global variable, alpha-renames it
 * to `<base>__cdd_shadow_<N>` if so, and records it in `*io_locals`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] sem_env Semantic scope environment.
 * @param[in] fn_start_tok Start token index of enclosing function.
 * @param[in] decl_tok Declared variable identifier token index.
 * @param[in] cur_depth Active block depth.
 * @param[in] sc_end Exclusive end token index of the variable's scope.
 * @param[in,out] io_seq Monotonic shadow rename sequence counter.
 * @param[in,out] io_locals Dynamic active-local stack.
 * @param[in,out] io_num Number of active locals.
 * @param[in,out] io_cap Capacity of `*io_locals`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_register_or_rename_local(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env, size_t fn_start_tok,
    size_t decl_tok, int cur_depth, size_t sc_end, size_t *io_seq,
    struct msvc_active_local_t **io_locals, size_t *io_num, size_t *io_cap) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  const cdd_token_t *vt = &toks[decl_tok];
  char vnm[96];
  int hides = 0;
  size_t li;
  const cdd_cst_symbol_t *gsym;
  cdd_c_error_t rc;

  if (vt->length >= 64)
    return CDD_C_SUCCESS;
  memcpy(vnm, vt->start, vt->length);
  vnm[vt->length] = '\0';

  for (li = 0; li < *io_num; li++) {
    if ((*io_locals)[li].depth < cur_depth &&
        strcmp((*io_locals)[li].name, vnm) == 0) {
      hides = 1;
      break;
    }
  }
  if (!hides && strstr(vnm, "__cdd_shadow_") == NULL) {
    for (gsym = sem_env->global_scope->symbols; gsym != NULL;
         gsym = gsym->next) {
      if (gsym->kind == CDD_CST_SYMBOL_VARIABLE &&
          strcmp(gsym->name, vnm) == 0) {
        rc = msvc_is_global_var_visible_before(toks, fn_start_tok, vnm, &hides);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (hides)
          break;
      }
    }
  }
  if (hides) {
    char base_nm[64];
    char new_nm[128];
    const char *sh_p = strstr(vnm, "__cdd_shadow_");
    size_t bl = sh_p ? (size_t)(sh_p - vnm) : strlen(vnm);
    memcpy(base_nm, vnm, bl);
    base_nm[bl] = '\0';
    (*io_seq)++;
    CDD_SNPRINTF(new_nm, sizeof(new_nm), "%s__cdd_shadow_%lu", base_nm,
                 (unsigned long)(*io_seq));
    rc = msvc_apply_shadow_rename(tree, sem_env, decl_tok, sc_end, vnm, new_nm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    CDD_SNPRINTF(vnm, sizeof(vnm), "%.95s", new_nm);
  }
  rc = msvc_vec_ensure_cap((void **)io_locals, *io_num, io_cap,
                           sizeof(**io_locals));
  if (rc != CDD_C_SUCCESS)
    return rc;
  CDD_SNPRINTF((*io_locals)[*io_num].name, sizeof((*io_locals)[0].name), "%s",
               vnm);
  (*io_locals)[*io_num].depth = cur_depth;
  (*io_locals)[*io_num].scope_end = sc_end;
  (*io_num)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Alpha-renames inner local variables and parameters shadowing outer
 * locals (`C4456`), formal parameters (`C4457`), or file-scope variables
 * (`C4459`) to `<name>__cdd_shadow_<N>` (`7.6.7`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in,out] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_alpha_rename_shadowed_vars(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, cdd_cst_scope_env_t *sem_env) {
  size_t shadow_seq = 0;
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (num_fns == 0)
    return CDD_C_SUCCESS;

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    const cdd_token_t *toks = tree->base_tokens->tokens;
    struct msvc_fn_param_decl_t params[32];
    size_t num_params = 0;
    struct msvc_active_local_t *locals = NULL;
    size_t num_locals = 0;
    size_t cap_locals = 0;
    size_t scope_ends[64];
    int cur_depth = 0;
    int agg_depth = -1;
    int pd = 0;
    size_t st_s;
    size_t pi;
    size_t i;

    scope_ends[0] = fn->end_tok;
    rc =
        msvc_extract_fn_param_decls(toks, sem_env, fn, params, 32, &num_params);
    if (rc != CDD_C_SUCCESS)
      return rc;

    for (pi = 0; pi < num_params; pi++) {
      rc = msvc_register_or_rename_local(
          tree, sem_env, fn->start_tok, params[pi].name_tok, 0, fn->end_tok,
          &shadow_seq, &locals, &num_locals, &cap_locals);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(locals);
        return rc;
      }
    }

    st_s = fn->body_lb_tok + 1;
    for (i = fn->body_lb_tok + 1; i < fn->end_tok; i++) {
      const cdd_token_t *t;
      int is_pp = 0;
      int is_for_kw = 0;
      int is_do_kw = 0;
      toks = tree->base_tokens->tokens;
      t = &toks[i];
      if (t->length == 0)
        continue;

      /* Expire any `for`-header scopes whose statement range ended at `i` */
      while (cur_depth > 0 && i >= scope_ends[cur_depth]) {
        while (num_locals > 0 && locals[num_locals - 1].depth == cur_depth)
          num_locals--;
        if (agg_depth == cur_depth)
          agg_depth = -1;
        cur_depth--;
      }

      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(locals);
        return rc;
      }
      if (is_pp) {
        if (pd == 0)
          st_s = i + 1;
        continue;
      }

      if (pd == 0 && agg_depth < 0) {
        rc = c_low_tok_eq(t, "for", &is_for_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
      }
      if (is_for_kw) {
        size_t flp = 0;
        size_t frp = fn->end_tok;
        size_t semi1 = 0;
        size_t semi2 = 0;
        rc = msvc_find_for_header_semis(toks, i, fn->end_tok, &flp, &frp,
                                        &semi1, &semi2);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (semi1 > flp + 1 && cur_depth + 1 < 64) {
          cdd_cst_scope_t *fsc = sem_env->global_scope;
          struct msvc_local_var_decl_t fdecls[16];
          size_t nfdecls = 0;
          int fis_decl = 0;
          int fis_ext = 0;
          char fbty[128];
          size_t body_end = frp + 1;
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[flp + 1],
                                         &fsc);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(locals);
            return rc;
          }
          rc = msvc_parse_stmt_var_decls(toks, fsc, flp + 1, semi1, &fis_decl,
                                         &fis_ext, fbty, sizeof(fbty), fdecls,
                                         16, &nfdecls);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(locals);
            return rc;
          }
          if (nfdecls > 0) {
            size_t di;
            rc = c_low_find_stmt_end(toks, frp + 1, fn->end_tok, &body_end);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
            cur_depth++;
            scope_ends[cur_depth] = body_end;
            for (di = 0; di < nfdecls; di++) {
              rc = msvc_register_or_rename_local(
                  tree, sem_env, fn->start_tok, fdecls[di].id_tok, cur_depth,
                  body_end, &shadow_seq, &locals, &num_locals, &cap_locals);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(locals);
                return rc;
              }
            }
          }
          i = frp;
          st_s = frp + 1;
          continue;
        }
      }

      if (t->kind == CDD_TOKEN_LBRACE && pd == 0) {
        int is_enum = 0;
        int is_agg = 0;
        size_t rb = fn->end_tok;
        rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        rc = c_low_find_matching_rbrace(toks, i, fn->end_tok + 1, &rb);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (cur_depth + 1 < 64) {
          cur_depth++;
          scope_ends[cur_depth] = (rb <= fn->end_tok) ? rb : fn->end_tok;
          if (is_agg && agg_depth < 0)
            agg_depth = cur_depth;
        }
        st_s = i + 1;
        continue;
      }
      if (t->kind == CDD_TOKEN_RBRACE && pd == 0) {
        st_s = i + 1;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        if (pd > 0) {
          pd--;
          if (pd == 0) {
            int is_hdr = 0;
            rc = msvc_is_paren_ctrl_hdr(toks, st_s, i, &is_hdr);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
            if (is_hdr)
              st_s = i + 1;
          }
        }
        continue;
      }
      if (pd == 0) {
        rc = c_low_tok_eq(t, "do", &is_do_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (t->kind == CDD_TOKEN_KEYWORD_ELSE || is_do_kw) {
          st_s = i + 1;
          continue;
        }
      }
      if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
        continue;

      if (agg_depth < 0 && i > st_s) {
        cdd_cst_scope_t *cur_sc = sem_env->global_scope;
        struct msvc_local_var_decl_t decls[16];
        size_t ndecls = 0;
        int is_decl = 0;
        int is_ext = 0;
        char bty[128];
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[st_s],
                                       &cur_sc);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        rc = msvc_parse_stmt_var_decls(toks, cur_sc, st_s, i, &is_decl, &is_ext,
                                       bty, sizeof(bty), decls, 16, &ndecls);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (is_decl && !is_ext) {
          size_t di;
          size_t sc_end = scope_ends[cur_depth];
          for (di = 0; di < ndecls; di++) {
            rc = msvc_register_or_rename_local(
                tree, sem_env, fn->start_tok, decls[di].id_tok, cur_depth,
                sc_end, &shadow_seq, &locals, &num_locals, &cap_locals);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
          }
        }
      }
      st_s = i + 1;
    }
    C_CDD_FREE(locals);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `do <stmt> while (0)` in both C tokens and `#define` macro
 * bodies to `C4127`-clean `while ((0, 0))` on `--target-msvc=legacy`
 * (`_MSC_VER < 1910`, `7.6.7`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lower_legacy_do_while_zero(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int is_legacy = (config != NULL &&
                   (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                    (config->msvc_ver > 0 && config->msvc_ver < 1910)));
  cdd_token_t *toks;
  size_t total;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!is_legacy)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;
  for (i = 0; i < total; i++) {
    int is_do = 0;
    if (toks[i].length == 0)
      continue;
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)toks[i].start;
      size_t len = toks[i].length;
      int saw_do = 0;
      int changed = 0;
      size_t k = 0;
      struct c_low_strbuf_t sb;
      memset(&sb, 0, sizeof(sb));
      while (k < len) {
        if (s[k] == '"' || s[k] == '\'') {
          size_t qe = k;
          rc = c_low_scan_quoted(s, k, len, &qe);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append_len(&sb, s + k, qe - k);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k = qe;
          continue;
        }
        if (C_LOW_IS_ID_START(s[k])) {
          size_t ie = k + 1;
          while (ie < len && C_LOW_IS_ID_CHAR(s[ie]))
            ie++;
          if (ie - k == 2 && memcmp(s + k, "do", 2) == 0) {
            saw_do = 1;
          } else if (saw_do && ie - k == 5 && memcmp(s + k, "while", 5) == 0) {
            size_t p = ie;
            rc = c_low_skip_hspace(s, ie, len, &p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (p < len && s[p] == '(') {
              size_t zp = p + 1;
              rc = c_low_skip_hspace(s, p + 1, len, &zp);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              if (zp < len && s[zp] == '0') {
                size_t rp = zp + 1;
                rc = c_low_skip_hspace(s, zp + 1, len, &rp);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                if (rp < len && s[rp] == ')') {
                  rc = c_low_sb_append(&sb, "while ((0, 0))");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                  }
                  changed = 1;
                  k = rp + 1;
                  continue;
                }
              }
            }
          }
          rc = c_low_sb_append_len(&sb, s + k, ie - k);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k = ie;
          continue;
        }
        rc = c_low_sb_append_len(&sb, s + k, 1);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        k++;
      }
      if (changed) {
        const char *pooled = NULL;
        size_t olen = sb.len;
        rc = cdd_pool_string_safe(tree, sb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = c_low_sb_free(&sb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i], toks[i].kind, pooled, olen);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = c_low_sb_free(&sb);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    rc = c_low_tok_eq(&toks[i], "do", &is_do);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_do) {
      size_t bs = 0;
      size_t be = total;
      size_t w_i = total;
      rc = c_low_next_nz(toks, i + 1, total, &bs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (bs < total && toks[bs].kind == CDD_TOKEN_LBRACE) {
        size_t rb = total;
        rc = c_low_find_matching_rbrace(toks, bs, total, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rb < total)
          be = rb + 1;
      } else if (bs < total) {
        rc = c_low_find_stmt_end(toks, bs, total, &be);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = c_low_next_nz(toks, be, total, &w_i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (w_i < total) {
        int is_w = 0;
        rc = c_low_tok_eq(&toks[w_i], "while", &is_w);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_w) {
          size_t lp = 0;
          size_t zt = 0;
          size_t rp = 0;
          int is_z = 0;
          rc = c_low_next_nz(toks, w_i + 1, total, &lp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, lp + 1, total, &zt);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, zt + 1, total, &rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp < total) {
            rc = c_low_tok_eq(&toks[zt], "0", &is_z);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (is_z && toks[lp].kind == CDD_TOKEN_LPAREN &&
              toks[rp].kind == CDD_TOKEN_RPAREN) {
            rc = replace_token_with_text(tree, &toks[zt], CDD_TOKEN_OTHER,
                                         "(0, 0)", 6);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classified C scalar/pointer type rank & signedness descriptor for
 * `/W4 /WX` warning-clean expression passes (`7.6.2`–`7.6.6`).
 */
struct msvc_scalar_type_t {
  int kind;        /**< 0=unknown/agg/void, 1=int, 2=float, 3=ptr */
  int rank;        /**< 5=bool,10=8b,20=16b,40=32b,45=long,60=64b,100..120=fp */
  int is_unsigned; /**< 1 if unsigned integer scalar, else 0 */
  int is_wint;     /**< 1 if surface typedef is `wint_t` */
  char surface[96]; /**< Clean unqualified surface C type string for casts */
};

/**
 * @brief Strips leading C qualifiers/storage specifiers from `raw_ty` and
 * resolves `out_info` (`kind`, `rank`, `is_unsigned`, `surface`) across
 * built-in scalar types and `scope` typedef chains.
 *
 * @param[in] scope Active lexical scope.
 * @param[in] raw_ty Raw type string from `sem_env` or `cdd_cst_eval_*`.
 * @param[out] out_info Populated scalar/pointer type classification.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_classify_type_str(const cdd_cst_scope_t *scope, const char *raw_ty,
                       struct msvc_scalar_type_t *out_info) {
  static const struct {
    const char *name;
    int kind;
    int rank;
    int is_u;
  } k_scalars[] = {{"long double", 2, 120, 0},
                   {"double", 2, 110, 0},
                   {"float", 2, 100, 0},
                   {"size_t", 1, 60, 1},
                   {"uintptr_t", 1, 60, 1},
                   {"uint64_t", 1, 60, 1},
                   {"u_int64_t", 1, 60, 1},
                   {"uintmax_t", 1, 60, 1},
                   {"unsigned long long", 1, 60, 1},
                   {"unsigned long long int", 1, 60, 1},
                   {"long long unsigned", 1, 60, 1},
                   {"long long unsigned int", 1, 60, 1},
                   {"unsigned __int64", 1, 60, 1},
                   {"ULONGLONG", 1, 60, 1},
                   {"DWORD64", 1, 60, 1},
                   {"ULONG_PTR", 1, 60, 1},
                   {"DWORD_PTR", 1, 60, 1},
                   {"SIZE_T", 1, 60, 1},
                   {"ptrdiff_t", 1, 60, 0},
                   {"ssize_t", 1, 60, 0},
                   {"SSIZE_T", 1, 60, 0},
                   {"intptr_t", 1, 60, 0},
                   {"idx_t", 1, 60, 0},
                   {"int64_t", 1, 60, 0},
                   {"intmax_t", 1, 60, 0},
                   {"off64_t", 1, 60, 0},
                   {"regoff_t", 1, 60, 0},
                   {"time_t", 1, 60, 0},
                   {"long long", 1, 60, 0},
                   {"long long int", 1, 60, 0},
                   {"signed long long", 1, 60, 0},
                   {"signed long long int", 1, 60, 0},
                   {"__int64", 1, 60, 0},
                   {"signed __int64", 1, 60, 0},
                   {"LONGLONG", 1, 60, 0},
                   {"LONG_PTR", 1, 60, 0},
                   {"INT_PTR", 1, 60, 0},
                   {"unsigned long", 1, 45, 1},
                   {"unsigned long int", 1, 45, 1},
                   {"long unsigned", 1, 45, 1},
                   {"long unsigned int", 1, 45, 1},
                   {"u_long", 1, 45, 1},
                   {"ULONG", 1, 45, 1},
                   {"DWORD", 1, 45, 1},
                   {"long", 1, 45, 0},
                   {"long int", 1, 45, 0},
                   {"signed long", 1, 45, 0},
                   {"signed long int", 1, 45, 0},
                   {"LONG", 1, 45, 0},
                   {"off_t", 1, 45, 0},
                   {"unsigned int", 1, 40, 1},
                   {"unsigned", 1, 40, 1},
                   {"uint32_t", 1, 40, 1},
                   {"u_int32_t", 1, 40, 1},
                   {"u_int", 1, 40, 1},
                   {"char32_t", 1, 40, 1},
                   {"uid_t", 1, 40, 1},
                   {"gid_t", 1, 40, 1},
                   {"id_t", 1, 40, 1},
                   {"mode_t", 1, 40, 1},
                   {"UINT", 1, 40, 1},
                   {"wctype_t", 1, 40, 1},
                   {"int", 1, 40, 0},
                   {"signed", 1, 40, 0},
                   {"signed int", 1, 40, 0},
                   {"int32_t", 1, 40, 0},
                   {"pid_t", 1, 40, 0},
                   {"socklen_t", 1, 40, 0},
                   {"sig_atomic_t", 1, 40, 0},
                   {"INT", 1, 40, 0},
                   {"BOOL", 1, 40, 0},
                   {"wint_t", 1, 20, 1},
                   {"unsigned short", 1, 20, 1},
                   {"unsigned short int", 1, 20, 1},
                   {"short unsigned", 1, 20, 1},
                   {"short unsigned int", 1, 20, 1},
                   {"uint16_t", 1, 20, 1},
                   {"u_int16_t", 1, 20, 1},
                   {"char16_t", 1, 20, 1},
                   {"wchar_t", 1, 20, 1},
                   {"USHORT", 1, 20, 1},
                   {"WORD", 1, 20, 1},
                   {"short", 1, 20, 0},
                   {"short int", 1, 20, 0},
                   {"signed short", 1, 20, 0},
                   {"signed short int", 1, 20, 0},
                   {"int16_t", 1, 20, 0},
                   {"SHORT", 1, 20, 0},
                   {"unsigned char", 1, 10, 1},
                   {"uint8_t", 1, 10, 1},
                   {"u_int8_t", 1, 10, 1},
                   {"char8_t", 1, 10, 1},
                   {"UCHAR", 1, 10, 1},
                   {"BYTE", 1, 10, 1},
                   {"char", 1, 10, 0},
                   {"signed char", 1, 10, 0},
                   {"int8_t", 1, 10, 0},
                   {"CHAR", 1, 10, 0},
                   {"_Bool", 1, 5, 1},
                   {"bool", 1, 5, 1},
                   {"BOOLEAN", 1, 5, 1}};
  static const char *const k_quals[] = {
      "const",    "volatile",   "restrict", "__restrict", "__restrict__",
      "static",   "extern",     "register", "auto",       "inline",
      "__inline", "__inline__", "_Atomic"};
  char cur_buf[256];
  const char *cur = raw_ty;
  int hops;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_info, 0, sizeof(*out_info));

  for (hops = 0; hops < 8; hops++) {
    size_t pos = 0;
    size_t out_l = 0;
    size_t slen = strlen(cur);
    size_t mi;
    cdd_cst_symbol_t *tsym = NULL;

    cur_buf[0] = '\0';
    rc = c_low_skip_hspace(cur, 0, slen, &pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (pos < slen) {
      size_t ws = pos;
      size_t wl;
      int is_q = 0;
      size_t qi;
      if (!C_LOW_IS_ID_START(cur[pos])) {
        while (pos < slen && !C_LOW_IS_ID_START(cur[pos]) && cur[pos] != ' ') {
          pos++;
        }
        rc = msvc_append_word_buf(cur_buf, sizeof(cur_buf), &out_l,
                                  (const uint8_t *)(cur + ws), pos - ws);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        while (pos < slen && C_LOW_IS_ID_CHAR(cur[pos]))
          pos++;
        wl = pos - ws;
        for (qi = 0; qi < sizeof(k_quals) / sizeof(k_quals[0]); qi++) {
          if (strlen(k_quals[qi]) == wl &&
              memcmp(cur + ws, k_quals[qi], wl) == 0) {
            is_q = 1;
            break;
          }
        }
        if (!is_q) {
          rc = msvc_append_word_buf(cur_buf, sizeof(cur_buf), &out_l,
                                    (const uint8_t *)(cur + ws), wl);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      rc = c_low_skip_hspace(cur, pos, slen, &pos);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (hops == 0) {
      CDD_SNPRINTF(out_info->surface, sizeof(out_info->surface), "%.95s",
                   cur_buf);
    }
    if (strcmp(cur_buf, "wint_t") == 0)
      out_info->is_wint = 1;

    if (strchr(cur_buf, '*') != NULL) {
      out_info->kind = 3;
      return CDD_C_SUCCESS;
    }
    if (strncmp(cur_buf, "enum ", 5) == 0) {
      out_info->kind = 1;
      out_info->rank = 40;
      return CDD_C_SUCCESS;
    }
    for (mi = 0; mi < sizeof(k_scalars) / sizeof(k_scalars[0]); mi++) {
      if (strcmp(cur_buf, k_scalars[mi].name) == 0) {
        out_info->kind = k_scalars[mi].kind;
        out_info->rank = k_scalars[mi].rank;
        out_info->is_unsigned = k_scalars[mi].is_u;
        return CDD_C_SUCCESS;
      }
    }

    rc = msvc_lookup_exact_sym(scope, cur_buf, CDD_CST_SYMBOL_TYPEDEF, &tsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tsym != NULL) {
      cur = tsym->type_str;
      continue;
    }
    break;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates the scalar/pointer classification of expression span
 * `toks[es..ee)` with standard-library return-type enrichment (`strlen` ->
 * `size_t`, `strtod` -> `double`, `getline` -> `ssize_t`), pointer-subtraction
 * `p1 - p2` -> `ptrdiff_t`, and ISO C integer promotion on narrow `char`/
 * `short` arithmetic (`c1 + c2` -> `int`).
 *
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] es Inclusive start token index of expression.
 * @param[in] ee Exclusive end token index of expression.
 * @param[out] out_info Populated scalar/pointer type classification.
 * @param[out] out_is_const_nonneg Set to 1 if non-negative literal or boolean.
 * @param[out] out_is_neg_lit Set to 1 if negative integer literal (`-1`, `-2`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_eval_span_scalar_type(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, size_t es, size_t ee,
    struct msvc_scalar_type_t *out_info, int *out_is_const_nonneg,
    int *out_is_neg_lit) {
  static const struct {
    const char *fn;
    const char *ret;
  } k_crt_rets[] = {{"strlen", "size_t"},
                    {"strnlen", "size_t"},
                    {"strspn", "size_t"},
                    {"strcspn", "size_t"},
                    {"mbrlen", "size_t"},
                    {"mbrtowc", "size_t"},
                    {"wcrtomb", "size_t"},
                    {"mbstowcs", "size_t"},
                    {"wcstombs", "size_t"},
                    {"fread", "size_t"},
                    {"fwrite", "size_t"},
                    {"strftime", "size_t"},
                    {"strtod", "double"},
                    {"atof", "double"},
                    {"strtof", "float"},
                    {"strtol", "long"},
                    {"atol", "long"},
                    {"ftell", "long"},
                    {"strtoul", "unsigned long"},
                    {"strtoll", "long long"},
                    {"atoll", "long long"},
                    {"strtoull", "unsigned long long"},
                    {"getline", "ssize_t"},
                    {"getdelim", "ssize_t"}};
  size_t us = es;
  size_t ue = ee;
  const cdd_token_t *stack_ptrs[64];
  const cdd_token_t **ptrs = stack_ptrs;
  void *heap_ptrs = NULL;
  size_t n_ptrs = 0;
  size_t k;
  cdd_cst_scope_t *cur_sc = sem_env->global_scope;
  char ety[160];
  int is_tn = 0;
  int is_sz_kw = 0;
  int has_top_rel_or_bool = 0;
  int has_top_arith = 0;
  size_t top_bin_idx = 0;
  size_t top_bin_rhs_s = 0;
  char top_bin_ch = '\0';
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_info, 0, sizeof(*out_info));
  *out_is_const_nonneg = 0;
  *out_is_neg_lit = 0;

  rc = msvc_unwrap_outer_parens(toks, &us, &ue);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, us, ue, &us);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_prev_nz(toks, ue, &ue);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (us >= ue)
    return CDD_C_SUCCESS;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[us], &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = us; k < ue; k++) {
    if (toks[k].length > 0)
      n_ptrs++;
  }
  if (n_ptrs > 64) {
    rc = gnu_malloc(n_ptrs * sizeof(const cdd_token_t *), &heap_ptrs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    ptrs = (const cdd_token_t **)heap_ptrs;
  }
  n_ptrs = 0;
  for (k = us; k < ue; k++) {
    if (toks[k].length > 0)
      ptrs[n_ptrs++] = &toks[k];
  }

  /* Detect non-negative integer/char constants & negative integer sentinels */
  if (n_ptrs == 1 && ptrs[0]->kind == CDD_TOKEN_CHAR) {
    *out_is_const_nonneg = 1;
  } else if (n_ptrs == 1 && ptrs[0]->kind == CDD_TOKEN_NUMBER &&
             memchr(ptrs[0]->start, '.', ptrs[0]->length) == NULL &&
             memchr(ptrs[0]->start, 'e', ptrs[0]->length) == NULL &&
             memchr(ptrs[0]->start, 'E', ptrs[0]->length) == NULL) {
    *out_is_const_nonneg = 1;
  } else if (n_ptrs == 2 && ptrs[0]->kind == CDD_TOKEN_MINUS &&
             ptrs[1]->kind == CDD_TOKEN_NUMBER &&
             memchr(ptrs[1]->start, '.', ptrs[1]->length) == NULL) {
    *out_is_neg_lit = 1;
  }

  if (ptrs[0]->length == 1 && ptrs[0]->start[0] == '!') {
    *out_is_const_nonneg = 1;
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }

  /* Synthetic cast-prefixed token from earlier LLP64 or Section 7.6 pass */
  if (ptrs[0]->length > 3 && ptrs[0]->start[0] == '(') {
    const char *p0 = (const char *)ptrs[0]->start;
    if (strncmp(p0, "(0U - (", 7) == 0) {
      C_CDD_FREE(heap_ptrs);
      return msvc_classify_type_str(cur_sc, "unsigned int", out_info);
    }
    {
      size_t skip_lp = (p0[1] == '(') ? 2 : 1;
      const char *rp_c =
          (const char *)memchr(p0 + skip_lp, ')', ptrs[0]->length - skip_lp);
      if (rp_c != NULL) {
        CDD_SNPRINTF(ety, sizeof(ety), "%.*s", (int)(rp_c - (p0 + skip_lp)),
                     p0 + skip_lp);
        C_CDD_FREE(heap_ptrs);
        return msvc_classify_type_str(cur_sc, ety, out_info);
      }
    }
  }

  /* Check direct call to standard CRT function (`strlen(s)`, `strtod(...)`) */
  if (n_ptrs >= 3 && ptrs[0]->kind == CDD_TOKEN_IDENTIFIER &&
      ptrs[1]->kind == CDD_TOKEN_LPAREN &&
      ptrs[n_ptrs - 1]->kind == CDD_TOKEN_RPAREN && ptrs[0]->length < 96) {
    int pd = 0;
    int single_call = 1;
    size_t ci;
    for (ci = 1; ci < n_ptrs; ci++) {
      pd += C_LOW_TOK_NEST_DELTA(ptrs[ci]->kind);
      if (pd == 0 && ci + 1 < n_ptrs) {
        single_call = 0;
        break;
      }
    }
    if (single_call) {
      cdd_cst_symbol_t *fsym = NULL;
      char fnm[96];
      memcpy(fnm, ptrs[0]->start, ptrs[0]->length);
      fnm[ptrs[0]->length] = '\0';
      rc = msvc_lookup_exact_sym(cur_sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(heap_ptrs);
        return rc;
      }
      if (fsym == NULL) {
        size_t ri;
        for (ri = 0; ri < sizeof(k_crt_rets) / sizeof(k_crt_rets[0]); ri++) {
          if (strcmp(fnm, k_crt_rets[ri].fn) == 0) {
            C_CDD_FREE(heap_ptrs);
            return msvc_classify_type_str(cur_sc, k_crt_rets[ri].ret, out_info);
          }
        }
      }
    }
  }

  /* Inspect top-level operators for boolean results, binary `-` pointer diff,
     propagated binary types, and ISO C narrow-integer promotion */
  {
    int pd = 0;
    size_t ti;
    size_t nz_idx = 0;
    if (ptrs[0]->kind == CDD_TOKEN_TILDE || ptrs[0]->kind == CDD_TOKEN_PLUS ||
        ptrs[0]->kind == CDD_TOKEN_MINUS) {
      has_top_arith = 1;
    }
    for (ti = us; ti < ue; ti++) {
      const cdd_token_t *tk = &toks[ti];
      char ch;
      int delta;
      if (tk->length == 0)
        continue;
      ch = (tk->length == 1) ? (char)tk->start[0] : '\0';
      delta = C_LOW_TOK_NEST_DELTA(tk->kind);
      if (delta > 0) {
        pd++;
      } else if (delta < 0) {
        pd -= (pd > 0);
      } else if (pd == 0) {
        size_t nxi = 0;
        char nx_ch = '\0';
        rc = c_low_next_nz(toks, ti + 1, ue, &nxi);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(heap_ptrs);
          return rc;
        }
        if (nxi < ue && toks[nxi].length == 1 &&
            toks[nxi].leading_trivia == NULL) {
          nx_ch = (char)toks[nxi].start[0];
        }
        if (tk->kind == CDD_TOKEN_EQ || tk->kind == CDD_TOKEN_NEQ ||
            ((ch == '&' || ch == '|') && nx_ch == ch)) {
          has_top_rel_or_bool = 1;
          if (nx_ch == ch)
            ti = nxi;
        } else if (tk->kind == CDD_TOKEN_LT || tk->kind == CDD_TOKEN_GT) {
          if (nx_ch == ch) {
            has_top_arith = 1;
            top_bin_idx = ti;
            top_bin_rhs_s = nxi + 1;
            top_bin_ch = ch;
            ti = nxi;
          } else {
            has_top_rel_or_bool = 1;
            if (nx_ch == '=')
              ti = nxi;
          }
        } else if ((ch == '+' || ch == '-') && nx_ch == ch) {
          ti = nxi;
        } else if (ch != '\0' && strchr("+-*/%&|^", ch) != NULL && nz_idx > 0 &&
                   nx_ch != '=') {
          enum cdd_token_kind_t pk = ptrs[nz_idx - 1]->kind;
          if (pk == CDD_TOKEN_IDENTIFIER || pk == CDD_TOKEN_NUMBER ||
              pk == CDD_TOKEN_CHAR || pk == CDD_TOKEN_STRING ||
              pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_RBRACKET) {
            has_top_arith = 1;
            top_bin_idx = ti;
            top_bin_rhs_s = ti + 1;
            top_bin_ch = ch;
          }
        }
      }
      nz_idx++;
    }
  }

  if (has_top_rel_or_bool) {
    *out_is_const_nonneg = 1;
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }

  /* Recursive binary arithmetic evaluation */
  if (top_bin_idx > us && top_bin_rhs_s < ue) {
    struct msvc_scalar_type_t lty;
    struct msvc_scalar_type_t rty;
    int lnn = 0;
    int lneg = 0;
    int rnn = 0;
    int rneg = 0;
    rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, us,
                                    top_bin_idx, &lty, &lnn, &lneg);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (top_bin_ch == '<' || top_bin_ch == '>') {
      C_CDD_FREE(heap_ptrs);
      if (lty.rank < 40) {
        return msvc_classify_type_str(cur_sc, "int", out_info);
      }
      *out_info = lty;
      return CDD_C_SUCCESS;
    }
    rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                    top_bin_rhs_s, ue, &rty, &rnn, &rneg);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (lty.kind == 3 && rty.kind == 3 && top_bin_ch == '-') {
      C_CDD_FREE(heap_ptrs);
      return msvc_classify_type_str(cur_sc, "ptrdiff_t", out_info);
    }
    if (lty.kind == 3 && (top_bin_ch == '+' || top_bin_ch == '-')) {
      *out_info = lty;
      C_CDD_FREE(heap_ptrs);
      return CDD_C_SUCCESS;
    }
    if (rty.kind == 3 && top_bin_ch == '+') {
      *out_info = rty;
      C_CDD_FREE(heap_ptrs);
      return CDD_C_SUCCESS;
    }
    if ((lty.kind == 1 || lty.kind == 2) && (rty.kind == 1 || rty.kind == 2)) {
      C_CDD_FREE(heap_ptrs);
      if (lty.kind == 2 || rty.kind == 2) {
        *out_info = (lty.rank >= rty.rank) ? lty : rty;
        return CDD_C_SUCCESS;
      }
      if (lty.rank < 40 && rty.rank < 40) {
        return msvc_classify_type_str(cur_sc, "int", out_info);
      }
      if (lty.rank > rty.rank) {
        *out_info = lty;
      } else if (rty.rank > lty.rank) {
        *out_info = rty;
      } else {
        *out_info = lty.is_unsigned ? lty : rty;
      }
      return CDD_C_SUCCESS;
    }
  }

  rc = c_low_tok_eq(ptrs[0], "sizeof", &is_sz_kw);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(heap_ptrs);
    return rc;
  }
  if (is_sz_kw) {
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "size_t", out_info);
  }

  ety[0] = '\0';
  rc = cdd_cst_eval_token_ptrs_type(sem_env, cur_sc, ptrs, n_ptrs,
                                    CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                    &is_tn);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(heap_ptrs);
    return rc;
  }

  if (n_ptrs == 1 && ptrs[0]->kind == CDD_TOKEN_IDENTIFIER &&
      ptrs[0]->length < 96) {
    static const char *const k_long_tys[] = {
        "long", "long int", "unsigned long", "unsigned long int"};
    char vnm[96];
    cdd_cst_symbol_t *vsym = NULL;
    int has_vsym = 0;
    int is_lty = 0;
    size_t li;
    memcpy(vnm, ptrs[0]->start, ptrs[0]->length);
    vnm[ptrs[0]->length] = '\0';
    rc = msvc_lookup_exact_sym(cur_sc, vnm, CDD_CST_SYMBOL_VARIABLE, &vsym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    has_vsym = (vsym != NULL);
    for (li = 0; li < 4; li++) {
      if (strcmp(ety, k_long_tys[li]) == 0)
        is_lty = 1;
    }
    if (!has_vsym || is_lty) {
      int wk = 0;
      rc =
          msvc_lookup_var_int_width(toks, fn_ranges, num_fns, us, ptrs[0], &wk);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(heap_ptrs);
        return rc;
      }
      if (wk == 4) {
        CDD_SNPRINTF(ety, sizeof(ety), "uintptr_t");
      } else if (wk == 5) {
        CDD_SNPRINTF(ety, sizeof(ety), "intptr_t");
      } else if (!has_vsym && wk >= 3) {
        static const char *const k_wk_tys[] = {
            "size_t", "uintptr_t", "intptr_t", "uint64_t", "intptr_t"};
        CDD_SNPRINTF(ety, sizeof(ety), "%s", k_wk_tys[wk - 3]);
      }
    }
  }

  C_CDD_FREE(heap_ptrs);
  rc = msvc_classify_type_str(cur_sc, ety, out_info);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (has_top_arith && out_info->kind == 1 && out_info->rank < 40) {
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` terminates a bitwise (`&`, `|`, `^`) or
 * relational operand at depth 0.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Token index to inspect.
 * @param[in] stop_rel Non-zero to also stop at `==`, `!=`, `<`, `>`, `<=`,
 * `>=`.
 * @param[out] out_bnd Set to 1 if boundary token.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_expr_prec_bound(const cdd_token_t *toks,
                                                        size_t total,
                                                        size_t idx,
                                                        int stop_rel,
                                                        int *out_bnd) {
  static const char *const k_stmt_kws[] = {"return", "case", "else", "do",
                                           "goto"};
  const cdd_token_t *tk = &toks[idx];
  char ch = (tk->length == 1) ? (char)tk->start[0] : '\0';
  int is_pp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_bnd = 0;
  rc = c_low_is_pp_tok(tk, &is_pp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_pp || tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_COMMA ||
      tk->kind == CDD_TOKEN_ASSIGN || tk->kind == CDD_TOKEN_COLON ||
      ch == '?') {
    *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->kind <= CDD_TOKEN_IDENTIFIER) {
    return msvc_tok_in_words(tk, k_stmt_kws, 5, out_bnd);
  }
  if (ch == '|' || ch == '^') {
    *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (ch == '&') {
    int is_d_amp = ((idx + 1 < total && toks[idx + 1].length == 1 &&
                     toks[idx + 1].start[0] == '&' &&
                     tk->offset + 1 == toks[idx + 1].offset) ||
                    (idx > 0 && toks[idx - 1].length == 1 &&
                     toks[idx - 1].start[0] == '&' &&
                     toks[idx - 1].offset + 1 == tk->offset));
    if (is_d_amp) {
      *out_bnd = 1;
      return CDD_C_SUCCESS;
    }
    {
      int is_u = 0;
      rc = msvc_is_unary_amp(toks, idx, NULL, &is_u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_u)
        *out_bnd = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tk->kind == CDD_TOKEN_LT || tk->kind == CDD_TOKEN_GT) {
    int is_shift = ((idx + 1 < total && toks[idx + 1].kind == tk->kind) ||
                    (idx > 0 && toks[idx - 1].kind == tk->kind));
    if (stop_rel && !is_shift)
      *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (stop_rel && (tk->kind == CDD_TOKEN_EQ || tk->kind == CDD_TOKEN_NEQ)) {
    *out_bnd = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parenthesizes `C4554` / `-Wparentheses` operator-precedence hazards
 * (`<lhs> & <mask> == 0` -> `((<lhs> & <mask>) == 0)`, `0 == <lhs> & <mask>` ->
 * `0 == (<lhs> & <mask>)`, bitwise `|`/`^` with unparenthesized `==`/`!=`,
 * and shift `<<`/`>>` with unparenthesized `+`/`-`, `7.6.4`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_bitwise_eq_precedence(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 1; i + 2 < total; i++) {
    char ch;
    int is_pp = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_is_pp_tok(&toks[i], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    /* 1. Shift `<<` / `>>` with unparenthesized RHS `+` / `-` (`v << 1 + 2`) */
    if ((toks[i].kind == CDD_TOKEN_LT || toks[i].kind == CDD_TOKEN_GT) &&
        toks[i + 1].kind == toks[i].kind &&
        toks[i + 1].leading_trivia == NULL &&
        !(toks[i + 2].kind == CDD_TOKEN_ASSIGN &&
          toks[i + 2].leading_trivia == NULL)) {
      size_t rs = i + 2;
      size_t re = rs;
      int pd = 0;
      int has_add = 0;
      int seen_atom = 0;
      for (;;) {
        int delta;
        rc = c_low_next_nz(toks, re, total, &re);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (re >= total)
          break;
        delta = C_LOW_TOK_NEST_DELTA(toks[re].kind);
        if (delta > 0) {
          pd++;
          seen_atom = 1;
        } else if (delta < 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, re, 1, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd || toks[re].kind == CDD_TOKEN_LT ||
              toks[re].kind == CDD_TOKEN_GT) {
            break;
          }
          if ((toks[re].kind == CDD_TOKEN_PLUS ||
               toks[re].kind == CDD_TOKEN_MINUS) &&
              seen_atom &&
              !(re + 1 < total && toks[re + 1].kind == toks[re].kind &&
                toks[re].offset + 1 == toks[re + 1].offset)) {
            has_add = 1;
            seen_atom = 0;
          } else if (toks[re].kind == CDD_TOKEN_IDENTIFIER ||
                     toks[re].kind == CDD_TOKEN_NUMBER ||
                     toks[re].kind == CDD_TOKEN_CHAR) {
            seen_atom = 1;
          }
        }
        re++;
      }
      if (has_add) {
        rc = msvc_wrap_nz_span(tree, rs, re, "(", ")");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = re - 1;
        continue;
      }
    }

    /* 2. Binary `&`, `|`, `^` vs `==` / `!=` (`value & 1 == 0`) */
    ch = (toks[i].length == 1) ? (char)toks[i].start[0] : '\0';
    if (ch == '&' || ch == '|' || ch == '^') {
      size_t lhs_s = i;
      size_t rhs_e = i + 1;
      size_t lhs_eq_i = 0;
      size_t rhs_eq_i = 0;
      int pd = 0;
      if (toks[i + 1].kind == CDD_TOKEN_ASSIGN &&
          toks[i].offset + 1 == toks[i + 1].offset) {
        continue;
      }
      if ((ch == '&' || ch == '|') &&
          ((toks[i + 1].length == 1 && toks[i + 1].start[0] == ch &&
            toks[i].offset + 1 == toks[i + 1].offset) ||
           (toks[i - 1].length == 1 && toks[i - 1].start[0] == ch &&
            toks[i - 1].offset + 1 == toks[i].offset))) {
        continue;
      }
      if (ch == '&') {
        int is_u = 0;
        rc = msvc_is_unary_amp(toks, i, sem_env, &is_u);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_u)
          continue;
      }

      while (lhs_s > 0) {
        size_t p = lhs_s - 1;
        int delta;
        if (toks[p].length == 0) {
          lhs_s--;
          continue;
        }
        delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
        if (delta < 0) {
          pd++;
        } else if (delta > 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, p, 0, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd)
            break;
          if ((toks[p].kind == CDD_TOKEN_EQ || toks[p].kind == CDD_TOKEN_NEQ) &&
              lhs_eq_i == 0) {
            lhs_eq_i = p;
          }
        }
        lhs_s--;
      }

      pd = 0;
      while (rhs_e < total) {
        int delta;
        if (toks[rhs_e].length == 0) {
          rhs_e++;
          continue;
        }
        delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
        if (delta > 0) {
          pd++;
        } else if (delta < 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, rhs_e, 0, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd)
            break;
          if ((toks[rhs_e].kind == CDD_TOKEN_EQ ||
               toks[rhs_e].kind == CDD_TOKEN_NEQ) &&
              rhs_eq_i == 0) {
            rhs_eq_i = rhs_e;
          }
        }
        rhs_e++;
      }

      if (lhs_s < i && rhs_e > i + 1) {
        if (lhs_eq_i == 0 && rhs_eq_i > i + 1 && rhs_eq_i + 1 < rhs_e) {
          size_t pk = 0;
          size_t nk = 0;
          int has_outer_p = 0;
          rc = c_low_prev_nz(toks, lhs_s, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, rhs_e, total, &nk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pk > 0 && nk < total && toks[pk - 1].kind == CDD_TOKEN_LPAREN &&
              toks[nk].kind == CDD_TOKEN_RPAREN) {
            has_outer_p = 1;
          }
          if (has_outer_p) {
            rc = msvc_wrap_nz_span(tree, lhs_s, rhs_eq_i, "(", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = msvc_wrap_nz_span(tree, lhs_s, rhs_eq_i, "((", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = msvc_wrap_nz_span(tree, rhs_eq_i + 1, rhs_e, "", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rhs_e - 1;
        } else if (lhs_eq_i > lhs_s && rhs_eq_i == 0) {
          rc = msvc_wrap_nz_span(tree, lhs_eq_i + 1, rhs_e, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        } else if (lhs_eq_i > lhs_s) {
          rc = msvc_wrap_nz_span(tree, lhs_s, i, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_wrap_nz_span(tree, i + 1, rhs_e, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a complete C unary/cast/postfix operand starting at `start_idx`
 * (including chained prefix casts `-(size_t)align` and `-sizeof(T)`).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] start_idx Inclusive start index of unary operand.
 * @param[out] out_end Exclusive end token index of unary operand.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_scan_full_unary_operand(
    const cdd_token_t *toks, size_t total, const cdd_cst_scope_env_t *sem_env,
    size_t start_idx, size_t *out_end) {
  size_t k = start_idx;
  cdd_cst_scope_t *cur_sc = sem_env->global_scope;
  cdd_c_error_t rc;

  for (;;) {
    int is_sz = 0;
    rc = c_low_next_nz(toks, k, total, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (k >= total)
      break;
    if ((toks[k].length == 1 &&
         strchr("&!*+-~", (char)toks[k].start[0]) != NULL)) {
      k++;
      continue;
    }
    rc = c_low_tok_eq(&toks[k], "sizeof", &is_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_sz) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, k + 1, total, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < total && toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t rp = nx;
        rc = c_low_find_matching_delim(toks, nx, total, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < total && rp > nx + 1) {
          char cty[128];
          int is_tn = 0;
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[nx],
                                         &cur_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, &toks[nx + 1],
                                        rp - nx - 1, CDD_CST_TYPE_MODE_EXACT,
                                        cty, sizeof(cty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_tn) {
            size_t af = 0;
            rc = c_low_next_nz(toks, rp + 1, total, &af);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (af >= total || toks[af].kind != CDD_TOKEN_LBRACE) {
              *out_end = rp + 1;
              return CDD_C_SUCCESS;
            }
          }
        }
      }
      k = nx;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      size_t rp = k;
      rc = c_low_find_matching_delim(toks, k, total, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp < total && rp > k + 1) {
        char cty[128];
        int is_tn = 0;
        rc =
            msvc_find_scope_for_token(sem_env->global_scope, &toks[k], &cur_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, &toks[k + 1], rp - k - 1,
                                      CDD_CST_TYPE_MODE_EXACT, cty, sizeof(cty),
                                      &is_tn);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_tn) {
          size_t nx = 0;
          rc = c_low_next_nz(toks, rp + 1, total, &nx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nx < total && toks[nx].kind != CDD_TOKEN_LBRACE) {
            k = nx;
            continue;
          }
        }
      }
    }
    break;
  }

  if (k < total) {
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      size_t rp = k;
      rc = c_low_find_matching_delim(toks, k, total, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = (rp < total) ? (rp + 1) : total;
    } else if (toks[k].kind == CDD_TOKEN_IDENTIFIER ||
               toks[k].kind == CDD_TOKEN_NUMBER ||
               toks[k].kind == CDD_TOKEN_CHAR ||
               toks[k].kind == CDD_TOKEN_STRING) {
      k++;
    }
  }

  while (k < total) {
    size_t nx = 0;
    rc = c_low_next_nz(toks, k, total, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx >= total)
      break;
    if (toks[nx].kind == CDD_TOKEN_DOT || toks[nx].kind == CDD_TOKEN_ARROW) {
      size_t mi = 0;
      rc = c_low_next_nz(toks, nx + 1, total, &mi);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (mi < total && toks[mi].kind == CDD_TOKEN_IDENTIFIER) {
        k = mi + 1;
        continue;
      }
      break;
    }
    if (toks[nx].kind == CDD_TOKEN_LPAREN ||
        toks[nx].kind == CDD_TOKEN_LBRACKET) {
      size_t cl = nx;
      rc = c_low_find_matching_delim(toks, nx, total, &cl);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = (cl < total) ? (cl + 1) : total;
      continue;
    }
    if (nx + 1 < total &&
        (toks[nx].kind == CDD_TOKEN_PLUS || toks[nx].kind == CDD_TOKEN_MINUS) &&
        toks[nx + 1].kind == toks[nx].kind &&
        toks[nx].offset + 1 == toks[nx + 1].offset) {
      k = nx + 2;
      continue;
    }
    break;
  }

  *out_end = (k > start_idx) ? k : (start_idx + 1);
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites unary `-u` on unsigned integer expressions (`unsigned int`,
 * `unsigned long`, `unsigned long long`, `size_t`, `uintptr_t`, `uint32_t`,
 * `uint64_t`, `char32_t`, `wint_t`) to `(0U - (u))` / `((<utype>)0 - (u))`
 * (`C4146`, `7.6.2`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_unsigned_unary_neg(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_unary_kws[] = {"return", "case", "sizeof", "else",
                                            "do"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i + 1 < total; i++) {
    size_t pk = 0;
    int is_unary = 1;
    size_t op_s = 0;
    size_t op_e = 0;
    struct msvc_scalar_type_t op_ty;
    int c_nn = 0;
    int neg_l = 0;

    if (toks[i].length == 0 || toks[i].kind != CDD_TOKEN_MINUS)
      continue;
    if ((toks[i + 1].kind == CDD_TOKEN_MINUS ||
         toks[i + 1].kind == CDD_TOKEN_ASSIGN) &&
        toks[i].offset + 1 == toks[i + 1].offset) {
      i++;
      continue;
    }

    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk > 0) {
      const cdd_token_t *pt = &toks[pk - 1];
      if (pt->kind == CDD_TOKEN_NUMBER || pt->kind == CDD_TOKEN_CHAR ||
          pt->kind == CDD_TOKEN_STRING || pt->kind == CDD_TOKEN_RBRACKET) {
        is_unary = 0;
      } else if (pk >= 2 &&
                 (pt->kind == CDD_TOKEN_PLUS || pt->kind == CDD_TOKEN_MINUS) &&
                 toks[pk - 2].kind == pt->kind &&
                 toks[pk - 2].offset + 1 == pt->offset) {
        is_unary = 0;
      } else if (pt->kind <= CDD_TOKEN_IDENTIFIER) {
        rc = msvc_tok_in_words(pt, k_unary_kws, 5, &is_unary);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (pt->kind == CDD_TOKEN_RPAREN) {
        size_t clp = pk - 1;
        int cpd = 1;
        is_unary = 0;
        while (clp > 0 && cpd > 0) {
          clp--;
          if (toks[clp].length == 0)
            continue;
          if (toks[clp].kind == CDD_TOKEN_RPAREN)
            cpd++;
          else if (toks[clp].kind == CDD_TOKEN_LPAREN)
            cpd--;
        }
        if (cpd == 0 && clp + 1 < pk - 1) {
          size_t b4 = 0;
          int is_hdr_kw = 0;
          int after_call = 0;
          rc = c_low_prev_nz(toks, clp, &b4);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (b4 > 0 && toks[b4 - 1].kind <= CDD_TOKEN_IDENTIFIER) {
            static const char *const k_hdrs[] = {"if", "while", "for",
                                                 "switch"};
            int is_ukw = 0;
            rc = msvc_tok_in_words(&toks[b4 - 1], k_hdrs, 4, &is_hdr_kw);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_hdr_kw) {
              rc = msvc_tok_in_words(&toks[b4 - 1], k_unary_kws, 5, &is_ukw);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_ukw)
                after_call = 1;
            }
          }
          if (is_hdr_kw) {
            is_unary = 1;
          } else if (!after_call) {
            cdd_cst_scope_t *csc = sem_env->global_scope;
            char cty[128];
            int is_tn = 0;
            rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[clp],
                                           &csc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_cst_eval_tokens_type(
                sem_env, csc, &toks[clp + 1], (pk - 1) - (clp + 1),
                CDD_CST_TYPE_MODE_EXACT, cty, sizeof(cty), &is_tn);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_tn)
              is_unary = 1;
          }
        }
      }
    }
    if (!is_unary)
      continue;

    rc = c_low_next_nz(toks, i + 1, total, &op_s);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (op_s >= total)
      break;
    rc = msvc_scan_full_unary_operand(toks, total, sem_env, op_s, &op_e);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, op_s,
                                    op_e, &op_ty, &c_nn, &neg_l);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (op_ty.kind == 1 && op_ty.is_unsigned &&
        (op_ty.rank >= 40 || op_ty.is_wint)) {
      char pfx[140];
      const char *pooled = NULL;
      if (strcmp(op_ty.surface, "unsigned int") == 0 ||
          strcmp(op_ty.surface, "unsigned") == 0) {
        CDD_SNPRINTF(pfx, sizeof(pfx), "(0U - (");
      } else {
        CDD_SNPRINTF(pfx, sizeof(pfx), "((%s)0 - (", op_ty.surface);
      }
      rc = cdd_pool_string_safe(tree, pfx, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &toks[i], CDD_TOKEN_OTHER, pooled,
                                   strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = msvc_wrap_nz_span(tree, op_s, op_e, "", "))");
      if (rc != CDD_C_SUCCESS)
        return rc;
      i = op_e - 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Eliminates `C4018` / `C4389` / `-Wsign-compare` signed/unsigned
 * comparison mismatches by casting negative sentinels (`ml == -1` ->
 * `ml == (size_t)-1`) and inserting ISO C usual-arithmetic-conversion casts on
 * mixed signed/unsigned comparisons (`7.6.6`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_signed_unsigned_comparisons(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));

  for (i = 1; i + 1 < total; i++) {
    size_t op_s = 0;
    size_t op_e = 0;
    size_t lhs_s;
    size_t rhs_e;
    int pd;
    int is_pp = 0;
    struct msvc_scalar_type_t l_ty;
    struct msvc_scalar_type_t r_ty;
    int l_nn = 0;
    int l_neg = 0;
    int r_nn = 0;
    int r_neg = 0;

    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd <= 0)
      continue;
    rc = c_low_is_pp_tok(&toks[i], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    if (toks[i].kind == CDD_TOKEN_EQ || toks[i].kind == CDD_TOKEN_NEQ) {
      op_s = i;
      op_e = i + 1;
    } else if (toks[i].kind == CDD_TOKEN_LT || toks[i].kind == CDD_TOKEN_GT) {
      if ((toks[i + 1].kind == toks[i].kind &&
           toks[i + 1].leading_trivia == NULL) ||
          (toks[i - 1].kind == toks[i].kind &&
           toks[i].leading_trivia == NULL)) {
        continue;
      }
      op_s = i;
      op_e = (toks[i + 1].kind == CDD_TOKEN_ASSIGN) ? (i + 2) : (i + 1);
    } else {
      continue;
    }

    lhs_s = op_s;
    pd = 0;
    for (;;) {
      size_t p = lhs_s - 1;
      int delta;
      if (toks[p].length == 0) {
        lhs_s--;
        continue;
      }
      delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
      if (delta < 0) {
        pd++;
      } else if (delta > 0) {
        if (pd == 0)
          break;
        pd--;
      } else if (pd == 0) {
        int bnd = 0;
        rc = msvc_is_expr_prec_bound(toks, total, p, 1, &bnd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bnd)
          break;
      }
      lhs_s--;
    }

    rhs_e = op_e;
    pd = 0;
    while (rhs_e < total) {
      int delta;
      if (toks[rhs_e].length == 0) {
        rhs_e++;
        continue;
      }
      delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
      if (delta > 0) {
        pd++;
      } else if (delta < 0) {
        if (pd == 0)
          break;
        pd--;
      } else if (pd == 0) {
        int bnd = 0;
        rc = msvc_is_expr_prec_bound(toks, total, rhs_e, 1, &bnd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bnd)
          break;
      }
      rhs_e++;
    }

    if (lhs_s >= op_s || rhs_e <= op_e)
      continue;

    rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, lhs_s,
                                    op_s, &l_ty, &l_nn, &l_neg);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, op_e,
                                    rhs_e, &r_ty, &r_nn, &r_neg);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (l_ty.kind != 1 || r_ty.kind != 1)
      continue;

    if (l_ty.is_unsigned && (l_ty.rank >= 40 || l_ty.is_wint) && r_neg) {
      char cpfx[112];
      CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)", l_ty.surface);
      rc = msvc_wrap_nz_span(tree, op_e, rhs_e, cpfx, "");
      if (rc != CDD_C_SUCCESS)
        return rc;
      i = rhs_e - 1;
      continue;
    }
    if (r_ty.is_unsigned && (r_ty.rank >= 40 || r_ty.is_wint) && l_neg) {
      char cpfx[112];
      CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)", r_ty.surface);
      rc = msvc_wrap_nz_span(tree, lhs_s, op_s, cpfx, "");
      if (rc != CDD_C_SUCCESS)
        return rc;
      i = rhs_e - 1;
      continue;
    }

    if (l_ty.rank < 40) {
      l_ty.rank = 40;
      l_ty.is_unsigned = 0;
    }
    if (r_ty.rank < 40) {
      r_ty.rank = 40;
      r_ty.is_unsigned = 0;
    }
    if (l_ty.is_unsigned != r_ty.is_unsigned) {
      const struct msvc_scalar_type_t *u_ty = l_ty.is_unsigned ? &l_ty : &r_ty;
      const struct msvc_scalar_type_t *s_ty = l_ty.is_unsigned ? &r_ty : &l_ty;
      int s_nn = l_ty.is_unsigned ? r_nn : l_nn;
      size_t u_s = l_ty.is_unsigned ? lhs_s : op_e;
      size_t u_e = l_ty.is_unsigned ? op_s : rhs_e;
      size_t s_s = l_ty.is_unsigned ? op_e : lhs_s;
      size_t s_e = l_ty.is_unsigned ? rhs_e : op_s;
      if (!s_nn) {
        if (u_ty->rank == 40 && s_ty->rank == 45) {
          rc = msvc_wrap_nz_span(tree, u_s, u_e, "(unsigned long)(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_wrap_nz_span(tree, s_s, s_e, "(unsigned long)(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        } else if (u_ty->rank >= s_ty->rank) {
          char cpfx[116];
          CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", u_ty->surface);
          rc = msvc_wrap_nz_span(tree, s_s, s_e, cpfx, ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Determines whether converting source expression `src_ty` to target
 * scalar type `dst_ty` requires an explicit `(TargetType)(expr)` cast under
 * MSVC `/W4 /WX` & `/RTCc` (`C4244`, `C4267`, `C4245`, `7.6.5`).
 *
 * @param[in] dst_ty Target scalar type classification.
 * @param[in] src_ty Source expression scalar type classification.
 * @param[in] src_nn 1 if source is a non-negative integer/char/boolean value.
 * @param[in] src_neg 1 if source is a negative integer literal (`-1`, `-2`).
 * @param[out] out_need Set to 1 if explicit `(TargetType)` cast is required.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_needs_narrowing_cast(const struct msvc_scalar_type_t *dst_ty,
                          const struct msvc_scalar_type_t *src_ty, int src_nn,
                          int src_neg, int *out_need) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_need = 0;
  if ((dst_ty->kind != 1 && dst_ty->kind != 2) ||
      (src_ty->kind != 1 && src_ty->kind != 2) || dst_ty->rank <= 5) {
    return CDD_C_SUCCESS;
  }
  if (dst_ty->kind == 1 && dst_ty->is_unsigned && src_neg) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 2 && dst_ty->kind == 1) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 2 && src_ty->rank > dst_ty->rank) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 1 && dst_ty->kind == 1 && !src_nn &&
      ((src_ty->rank >= 60 && dst_ty->rank <= 45) ||
       (dst_ty->rank <= 20 && src_ty->rank > dst_ty->rank))) {
    *out_need = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inserts `(TargetType)(init)` narrowing casts on scalar variable
 * initializers in `decls[0..ndecls)`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] cur_sc Active lexical scope.
 * @param[in] bty Base type specifier string.
 * @param[in] decls Extracted variable declarators.
 * @param[in] ndecls Number of declarators in `decls`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_cast_decl_initializers(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const cdd_cst_scope_t *cur_sc, const char *bty,
    const struct msvc_local_var_decl_t *decls, size_t ndecls) {
  struct msvc_scalar_type_t dst_ty;
  size_t di;
  cdd_c_error_t rc;

  rc = msvc_classify_type_str(cur_sc, bty, &dst_ty);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (di = 0; di < ndecls; di++) {
    if (decls[di].eq_tok > 0 && decls[di].ptr_stars == 0 &&
        !decls[di].is_arr_or_fn) {
      const cdd_token_t *toks = tree->base_tokens->tokens;
      size_t is_s = 0;
      size_t is_e = decls[di].init_end_tok;
      rc = c_low_next_nz(toks, decls[di].eq_tok + 1, is_e, &is_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_s < is_e && toks[is_s].kind != CDD_TOKEN_LBRACE) {
        struct msvc_scalar_type_t src_ty;
        int snn = 0;
        int sneg = 0;
        int need_c = 0;
        rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, is_s,
                                        is_e, &src_ty, &snn, &sneg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg, &need_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (need_c) {
          char cpfx[116];
          CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
          rc = msvc_wrap_nz_span(tree, is_s, is_e, cpfx, ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up the formal parameter type string for argument index
 * `arg_idx` of direct call target `fn_nm` via `sem_env` (accounting for LLP64
 * parameter widening) or standard C / MSVC `<io.h>` signatures.
 *
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] fn_nm Called function identifier.
 * @param[in] arg_idx Zero-based argument index.
 * @param[out] out_pty Destination buffer for parameter type string (`""` if
 * untyped/variadic).
 * @param[in] pty_cap Capacity of `out_pty`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_call_param_type(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, const char *fn_nm,
    size_t arg_idx, char *out_pty, size_t pty_cap) {
  static const struct {
    const char *fn;
    size_t idx;
    const char *pty;
  } k_crt_params[] = {{"_read", 0, "int"},      {"_read", 2, "unsigned int"},
                      {"_write", 0, "int"},     {"_write", 2, "unsigned int"},
                      {"posix_read", 0, "int"}, {"posix_write", 0, "int"},
                      {"exit", 0, "int"},       {"_exit", 0, "int"},
                      {"putchar", 0, "int"},    {"isalpha", 0, "int"},
                      {"isdigit", 0, "int"},    {"isspace", 0, "int"},
                      {"isalnum", 0, "int"},    {"isupper", 0, "int"},
                      {"islower", 0, "int"},    {"isxdigit", 0, "int"},
                      {"isprint", 0, "int"},    {"iscntrl", 0, "int"},
                      {"toupper", 0, "int"},    {"tolower", 0, "int"},
                      {"fputc", 0, "int"},      {"putc", 0, "int"},
                      {"ungetc", 0, "int"},     {"strchr", 1, "int"},
                      {"strrchr", 1, "int"},    {"memchr", 1, "int"},
                      {"memset", 1, "int"}};
  const cdd_cst_symbol_t *sym;
  size_t ci;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  out_pty[0] = '\0';
  for (sym = sem_env->global_scope->symbols; sym != NULL; sym = sym->next) {
    if (sym->kind == CDD_CST_SYMBOL_FUNCTION && strcmp(sym->name, fn_nm) == 0 &&
        sym->fields != NULL) {
      const cdd_cst_field_info_t *fld = sym->fields;
      size_t fi = 0;
      while (fld != NULL && fi < arg_idx) {
        fld = fld->next;
        fi++;
      }
      if (fld != NULL) {
        CDD_SNPRINTF(out_pty, pty_cap, "%s", fld->type_str);
        for (ci = 0; ci < num_fns; ci++) {
          if (strcmp(fn_ranges[ci].name, fn_nm) == 0) {
            struct msvc_fn_param_decl_t pds[32];
            size_t npds = 0;
            rc = msvc_extract_fn_param_decls(toks, sem_env, &fn_ranges[ci], pds,
                                             32, &npds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (arg_idx < npds) {
              int wk = 0;
              rc = msvc_classify_decl_int_width(
                  toks, fn_ranges[ci].start_tok, pds[arg_idx].name_tok + 1,
                  &toks[pds[arg_idx].name_tok], 0, &wk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (wk == 4) {
                CDD_SNPRINTF(out_pty, pty_cap, "uintptr_t");
              } else if (wk == 5) {
                CDD_SNPRINTF(out_pty, pty_cap, "intptr_t");
              }
            }
            break;
          }
        }
      }
      return CDD_C_SUCCESS;
    }
  }
  for (ci = 0; ci < sizeof(k_crt_params) / sizeof(k_crt_params[0]); ci++) {
    if (k_crt_params[ci].idx == arg_idx &&
        strcmp(k_crt_params[ci].fn, fn_nm) == 0) {
      CDD_SNPRINTF(out_pty, pty_cap, "%s", k_crt_params[ci].pty);
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inserts explicit `(TargetType)(expr)` casts on narrowing scalar
 * initializers, `return` statements, simple assignments, compound assignments,
 * and typed call arguments (`C4244`, `C4267`, `C4245` & `/RTCc`, `7.6.5`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_cast_narrowing_conversions(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_non_call_ids[] = {
      "if",       "while",   "for",     "switch",     "return",  "sizeof",
      "_Alignof", "alignof", "defined", "__declspec", "__assume"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    cdd_token_t *toks = tree->base_tokens->tokens;
    struct msvc_scalar_type_t ret_ty;
    int agg_bd = -1;
    int cur_bd = 0;
    int pd = 0;
    size_t st_s = fn->body_lb_tok + 1;
    size_t i;

    memset(&ret_ty, 0, sizeof(ret_ty));
    if (fn->name[0] != '\0') {
      const cdd_cst_symbol_t *fsym;
      for (fsym = sem_env->global_scope->symbols; fsym != NULL;
           fsym = fsym->next) {
        if (fsym->kind == CDD_CST_SYMBOL_FUNCTION &&
            strcmp(fsym->name, fn->name) == 0) {
          rc = msvc_classify_type_str(sem_env->global_scope, fsym->type_str,
                                      &ret_ty);
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        }
      }
    }

    for (i = fn->body_lb_tok + 1; i < fn->end_tok; i++) {
      const cdd_token_t *t;
      int is_pp = 0;
      int is_for_kw = 0;
      int is_do_kw = 0;
      toks = tree->base_tokens->tokens;
      t = &toks[i];
      if (t->length == 0)
        continue;

      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp) {
        if (pd == 0)
          st_s = i + 1;
        continue;
      }

      if (pd == 0 && agg_bd < 0) {
        rc = c_low_tok_eq(t, "for", &is_for_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_for_kw) {
        size_t flp = 0;
        size_t frp = fn->end_tok;
        size_t semi1 = 0;
        size_t semi2 = 0;
        rc = msvc_find_for_header_semis(toks, i, fn->end_tok, &flp, &frp,
                                        &semi1, &semi2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (semi1 > flp + 1) {
          cdd_cst_scope_t *fsc = sem_env->global_scope;
          struct msvc_local_var_decl_t fdecls[16];
          size_t nfdecls = 0;
          int fis_decl = 0;
          int fis_ext = 0;
          char fbty[128];
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[flp + 1],
                                         &fsc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_parse_stmt_var_decls(toks, fsc, flp + 1, semi1, &fis_decl,
                                         &fis_ext, fbty, sizeof(fbty), fdecls,
                                         16, &nfdecls);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nfdecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             fsc, fbty, fdecls, nfdecls);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = frp;
            st_s = frp + 1;
            continue;
          }
        }
      }

      if (t->kind == CDD_TOKEN_LBRACE && pd == 0) {
        int is_enum = 0;
        int is_agg = 0;
        rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_agg && agg_bd < 0)
          agg_bd = cur_bd;
        cur_bd++;
        st_s = i + 1;
        continue;
      }
      if (t->kind == CDD_TOKEN_RBRACE && pd == 0) {
        cur_bd -= (cur_bd > 0);
        if (agg_bd >= 0 && cur_bd <= agg_bd)
          agg_bd = -1;
        st_s = i + 1;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        if (pd > 0) {
          pd--;
          if (pd == 0) {
            int is_hdr = 0;
            rc = msvc_is_paren_ctrl_hdr(toks, st_s, i, &is_hdr);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_hdr)
              st_s = i + 1;
          }
        }
        continue;
      }
      if (pd == 0) {
        rc = c_low_tok_eq(t, "do", &is_do_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (t->kind == CDD_TOKEN_KEYWORD_ELSE || is_do_kw) {
          st_s = i + 1;
          continue;
        }
      }
      if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
        continue;

      if (agg_bd < 0 && i > st_s) {
        size_t s0 = 0;
        cdd_cst_scope_t *cur_sc = sem_env->global_scope;
        struct msvc_local_var_decl_t decls[16];
        size_t ndecls = 0;
        int is_decl = 0;
        int is_ext = 0;
        int is_ret = 0;
        char bty[128];

        rc = c_low_next_nz(toks, st_s, i + 1, &s0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[s0],
                                       &cur_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_tok_eq(&toks[s0], "return", &is_ret);
        if (rc != CDD_C_SUCCESS)
          return rc;

        if (is_ret) {
          size_t rs = 0;
          rc = c_low_next_nz(toks, s0 + 1, i, &rs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rs < i && (ret_ty.kind == 1 || ret_ty.kind == 2)) {
            struct msvc_scalar_type_t src_ty;
            int snn = 0;
            int sneg = 0;
            int need_c = 0;
            rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                            rs, i, &src_ty, &snn, &sneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc =
                msvc_needs_narrowing_cast(&ret_ty, &src_ty, snn, sneg, &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_c) {
              char cpfx[116];
              CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", ret_ty.surface);
              rc = msvc_wrap_nz_span(tree, rs, i, cpfx, ")");
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          st_s = i + 1;
          continue;
        }

        rc = msvc_parse_stmt_var_decls(toks, cur_sc, s0, i, &is_decl, &is_ext,
                                       bty, sizeof(bty), decls, 16, &ndecls);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_decl) {
          if (!is_ext && ndecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             cur_sc, bty, decls, ndecls);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          st_s = i + 1;
          continue;
        }

        /* Simple & compound assignments inside executable statement `[s0..i)`
         */
        {
          size_t ak;
          for (ak = s0 + 1; ak + 1 <= i; ak++) {
            size_t op_tok = ak;
            char comp_ch = '\0';
            size_t lhs_s;
            size_t rhs_e;
            int apd;
            struct msvc_scalar_type_t dst_ty;
            struct msvc_scalar_type_t src_ty;
            int dnn = 0;
            int dneg = 0;
            int snn = 0;
            int sneg = 0;
            int need_c = 0;

            toks = tree->base_tokens->tokens;
            if (toks[ak].length == 0 || toks[ak].kind != CDD_TOKEN_ASSIGN)
              continue;
            if (toks[ak - 1].offset + 1 == toks[ak].offset) {
              const cdd_token_t *pt = &toks[ak - 1];
              char pch = (char)pt->start[0];
              if (pt->kind == CDD_TOKEN_LT || pt->kind == CDD_TOKEN_GT) {
                continue;
              }
              if (strchr("+-*/%&|^", pch) != NULL) {
                comp_ch = pch;
                op_tok = ak - 1;
              }
            }

            lhs_s = op_tok;
            apd = 0;
            while (lhs_s > s0) {
              size_t p_nx = 0;
              size_t p;
              int delta;
              rc = c_low_prev_nz(toks, lhs_s, &p_nx);
              if (rc != CDD_C_SUCCESS)
                return rc;
              p = p_nx - 1;
              delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
              if (delta < 0) {
                apd++;
              } else if (delta > 0) {
                if (apd == 0)
                  break;
                apd--;
              } else if (apd == 0) {
                char lch =
                    (toks[p].length == 1) ? (char)toks[p].start[0] : '\0';
                if (toks[p].kind == CDD_TOKEN_COMMA ||
                    toks[p].kind == CDD_TOKEN_COLON ||
                    toks[p].kind == CDD_TOKEN_ASSIGN || lch == '?') {
                  break;
                }
              }
              lhs_s = p;
            }

            rhs_e = ak + 1;
            apd = 0;
            while (rhs_e < i) {
              int delta;
              if (toks[rhs_e].length == 0) {
                rhs_e++;
                continue;
              }
              delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
              if (delta > 0) {
                apd++;
              } else if (delta < 0) {
                if (apd == 0)
                  break;
                apd--;
              } else if (apd == 0 && toks[rhs_e].kind == CDD_TOKEN_COMMA) {
                break;
              }
              rhs_e++;
            }

            if (lhs_s >= op_tok || rhs_e <= ak + 1)
              continue;

            rc =
                msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                           lhs_s, op_tok, &dst_ty, &dnn, &dneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc =
                msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                           ak + 1, rhs_e, &src_ty, &snn, &sneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (dst_ty.kind == 1 && dst_ty.rank == 45 &&
                (strcmp(src_ty.surface, "intptr_t") == 0 ||
                 strcmp(src_ty.surface, "uintptr_t") == 0)) {
              int lhs_slot = 0;
              size_t lk;
              for (lk = lhs_s; lk < op_tok; lk++) {
                if (toks[lk].kind == CDD_TOKEN_DOT ||
                    toks[lk].kind == CDD_TOKEN_ARROW ||
                    toks[lk].kind == CDD_TOKEN_LBRACKET) {
                  lhs_slot = 1;
                  break;
                }
              }
              if (lhs_slot)
                continue;
            }
            rc =
                msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg, &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!need_c)
              continue;

            if (comp_ch == '\0') {
              char cpfx[116];
              CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
              rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, cpfx, ")");
              if (rc != CDD_C_SUCCESS)
                return rc;
              ak = rhs_e - 1;
            } else {
              int lhs_has_se = 0;
              size_t lk;
              for (lk = lhs_s; lk < op_tok; lk++) {
                if (toks[lk].kind == CDD_TOKEN_LPAREN) {
                  lhs_has_se = 1;
                } else if (lk + 1 < op_tok &&
                           (toks[lk].kind == CDD_TOKEN_PLUS ||
                            toks[lk].kind == CDD_TOKEN_MINUS) &&
                           toks[lk + 1].kind == toks[lk].kind &&
                           toks[lk].offset + 1 == toks[lk + 1].offset) {
                  lhs_has_se = 1;
                }
              }
              if (!lhs_has_se) {
                char *lhs_dup = NULL;
                struct c_low_strbuf_t csb;
                const char *pooled = NULL;
                char op_sfx[3];
                rc = c_low_slice_text_dup(toks, lhs_s, op_tok, &lhs_dup);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                op_sfx[0] = comp_ch;
                op_sfx[1] = (toks[ak].trailing_trivia == NULL) ? ' ' : '\0';
                op_sfx[2] = '\0';
                memset(&csb, 0, sizeof(csb));
                rc = c_low_sb_append_n(&csb, 6, "= (", dst_ty.surface, ")((",
                                       lhs_dup, ") ", op_sfx);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(lhs_dup);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(lhs_dup);
                rc = cdd_pool_string_safe(tree, csb.data, &pooled);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_free(&csb);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = msvc_replace_token_span(tree, op_tok, ak, pooled);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, "(", "))");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ak = rhs_e - 1;
              } else {
                char cpfx[116];
                CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
                rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, cpfx, ")");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ak = rhs_e - 1;
              }
            }
          }
        }
      }
      st_s = i + 1;
    }

    /* Typed function call arguments inside `(fn->body_lb_tok .. fn->end_tok)`
     */
    for (i = fn->body_lb_tok + 1; i + 2 < fn->end_tok; i++) {
      int is_skip_id = 0;
      size_t pk = 0;
      size_t lp = 0;
      size_t rp;
      char fn_nm[96];
      size_t cur_as;
      size_t ak;
      int apd;
      size_t arg_idx = 0;

      toks = tree->base_tokens->tokens;
      if (toks[i].length == 0 || toks[i].kind != CDD_TOKEN_IDENTIFIER ||
          toks[i].length >= sizeof(fn_nm)) {
        continue;
      }
      rc = msvc_tok_in_words(&toks[i], k_non_call_ids,
                             sizeof(k_non_call_ids) / sizeof(k_non_call_ids[0]),
                             &is_skip_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_skip_id)
        continue;

      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      {
        int prev_agg = 0;
        if (toks[pk - 1].kind == CDD_TOKEN_DOT ||
            toks[pk - 1].kind == CDD_TOKEN_ARROW) {
          continue;
        }
        rc = msvc_tok_in_words(&toks[pk - 1], k_agg_kws, 3, &prev_agg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (prev_agg)
          continue;
      }

      rc = c_low_next_nz(toks, i + 1, fn->end_tok, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp >= fn->end_tok || toks[lp].kind != CDD_TOKEN_LPAREN)
        continue;
      rp = lp;
      rc = c_low_find_matching_delim(toks, lp, fn->end_tok, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp >= fn->end_tok || rp == lp + 1)
        continue;

      memcpy(fn_nm, toks[i].start, toks[i].length);
      fn_nm[toks[i].length] = '\0';

      cur_as = lp + 1;
      apd = 0;
      for (ak = lp + 1; ak <= rp; ak++) {
        if (ak < rp) {
          int delta;
          if (toks[ak].length == 0)
            continue;
          delta = C_LOW_TOK_NEST_DELTA(toks[ak].kind);
          if (delta > 0) {
            apd++;
            continue;
          }
          if (delta < 0) {
            apd -= (apd > 0);
            continue;
          }
        }
        if (ak == rp || (apd == 0 && toks[ak].kind == CDD_TOKEN_COMMA)) {
          size_t as = 0;
          size_t ae = 0;
          char pty[128];
          rc = c_low_next_nz(toks, cur_as, ak, &as);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_prev_nz(toks, ak, &ae);
          if (rc != CDD_C_SUCCESS)
            return rc;
          cur_as = ak + 1;
          if (as < ae) {
            rc = msvc_lookup_call_param_type(toks, fn_ranges, num_fns, sem_env,
                                             fn_nm, arg_idx, pty, sizeof(pty));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (pty[0] != '\0') {
              struct msvc_scalar_type_t dst_ty;
              struct msvc_scalar_type_t src_ty;
              int snn = 0;
              int sneg = 0;
              int need_c = 0;
              rc = msvc_classify_type_str(sem_env->global_scope, pty, &dst_ty);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                              as, ae, &src_ty, &snn, &sneg);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg,
                                             &need_c);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (need_c) {
                char cpfx[116];
                CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
                rc = msvc_wrap_nz_span(tree, as, ae, cpfx, ")");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                toks = tree->base_tokens->tokens;
              }
            }
          }
          arg_idx++;
        }
      }
    }
  }

  /* File-scope scalar variable initializers (`int g = sizeof(T);`) */
  {
    struct msvc_pp_bd_t pp;
    int pd = 0;
    size_t st_s = 0;
    size_t i;
    size_t total = tree->base_tokens->size;
    memset(&pp, 0, sizeof(pp));
    for (i = 0; i < total; i++) {
      const cdd_token_t *toks = tree->base_tokens->tokens;
      const cdd_token_t *t = &toks[i];
      int prev_bd = pp.bd;
      int is_pp = 0;
      if (t->length == 0)
        continue;
      rc = msvc_pp_brace_step(&pp, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_bd != 0 || pp.bd != 0) {
        st_s = i + 1;
        pd = 0;
        continue;
      }
      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp) {
        if (pd == 0)
          st_s = i + 1;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        pd -= (pd > 0);
        continue;
      }
      if (t->kind == CDD_TOKEN_SEMICOLON && pd == 0) {
        if (i > st_s) {
          struct msvc_local_var_decl_t decls[16];
          size_t ndecls = 0;
          int is_decl = 0;
          int is_ext = 0;
          char bty[128];
          rc = msvc_parse_stmt_var_decls(toks, sem_env->global_scope, st_s, i,
                                         &is_decl, &is_ext, bty, sizeof(bty),
                                         decls, 16, &ndecls);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_decl && !is_ext && ndecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             sem_env->global_scope, bty, decls,
                                             ndecls);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        st_s = i + 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites assignment-in-conditional clauses inside `[cond_s..cond_e)`
 * (`(x = expr)` or `x = expr`) to `((x = expr) != 0)` or `!= NULL` (`C4706`,
 * `7.6.3`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] has_null_in_tu 1 if `NULL` is declared/included in the TU.
 * @param[in] cond_s Inclusive start token index of condition expression.
 * @param[in] cond_e Exclusive end token index of condition expression.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_cond_assign_clauses(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, int has_null_in_tu,
    size_t cond_s, size_t cond_e) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t cl_s = cond_s;
  int pd = 0;
  size_t k;
  cdd_c_error_t rc;

  for (k = cond_s; k <= cond_e; k++) {
    int is_split = (k == cond_e);
    size_t next_cl = k;
    if (k < cond_e) {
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
      if (pd == 0 && k + 1 < cond_e && toks[k].length == 1 &&
          (toks[k].start[0] == '&' || toks[k].start[0] == '|') &&
          toks[k + 1].length == 1 && toks[k + 1].start[0] == toks[k].start[0] &&
          toks[k].offset + 1 == toks[k + 1].offset) {
        is_split = 1;
        next_cl = k + 2;
      }
    }
    if (is_split) {
      size_t cs = 0;
      size_t ce = 0;
      rc = c_low_next_nz(toks, cl_s, k, &cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, k, &ce);
      if (rc != CDD_C_SUCCESS)
        return rc;
      cl_s = next_cl;
      if (cs < ce) {
        size_t eq_i = 0;
        int disqualify = 0;
        int cpd = 0;
        size_t ck;
        size_t us = cs;
        size_t ue = ce;
        rc = msvc_unwrap_outer_parens(toks, &us, &ue);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (ck = us; ck < ue; ck++) {
          char cch;
          int delta;
          if (toks[ck].length == 0)
            continue;
          cch = (toks[ck].length == 1) ? (char)toks[ck].start[0] : '\0';
          delta = C_LOW_TOK_NEST_DELTA(toks[ck].kind);
          if (delta > 0) {
            cpd++;
          } else if (delta < 0) {
            cpd -= (cpd > 0);
          } else if (cpd == 0) {
            if (toks[ck].kind == CDD_TOKEN_COMMA ||
                toks[ck].kind == CDD_TOKEN_EQ ||
                toks[ck].kind == CDD_TOKEN_NEQ || cch == '?') {
              disqualify = 1;
              break;
            }
            if (toks[ck].kind == CDD_TOKEN_LT ||
                toks[ck].kind == CDD_TOKEN_GT) {
              int is_sh =
                  ((ck + 1 < ue && toks[ck + 1].kind == toks[ck].kind) ||
                   (ck > us && toks[ck - 1].kind == toks[ck].kind));
              if (!is_sh) {
                disqualify = 1;
                break;
              }
            }
            if ((cch == '&' || cch == '|') && ck + 1 < ue &&
                toks[ck + 1].length == 1 && toks[ck + 1].start[0] == cch &&
                toks[ck].offset + 1 == toks[ck + 1].offset) {
              disqualify = 1;
              break;
            }
            if (toks[ck].kind == CDD_TOKEN_ASSIGN) {
              if (ck > us && toks[ck - 1].offset + 1 == toks[ck].offset &&
                  strchr("+-*/%&|^<>!=", (char)toks[ck - 1].start[0]) != NULL) {
                disqualify = 1;
                break;
              }
              if (eq_i == 0)
                eq_i = ck;
            }
          }
        }
        if (!disqualify && eq_i > us && eq_i + 1 < ue) {
          struct msvc_scalar_type_t lhs_ty;
          int lnn = 0;
          int lneg = 0;
          const char *cmp_sfx;
          char sfx_b[24];
          rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, us,
                                          eq_i, &lhs_ty, &lnn, &lneg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          cmp_sfx = (lhs_ty.kind == 3 && has_null_in_tu) ? " != NULL" : " != 0";
          CDD_SNPRINTF(sfx_b, sizeof(sfx_b), "%s%s", (cs < us) ? "" : ")",
                       cmp_sfx);
          rc = msvc_wrap_nz_span(tree, cs, ce, (cs < us) ? "" : "(", sfx_b);
          if (rc != CDD_C_SUCCESS)
            return rc;
          toks = tree->base_tokens->tokens;
        }
      }
      if (next_cl > k)
        k = next_cl - 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `if ((x = expr))`, `while ((x = expr))`, and
 * `for (...; (x = expr); ...)` assignment conditionals to `!= 0` / `!= NULL`
 * (`C4706`, `7.6.3`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_assignment_in_conditional(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_null_hdrs[] = {
      "stddef.h", "stdlib.h", "stdio.h", "string.h",     "time.h",
      "wchar.h",  "locale.h", "posix-",  "auto-win-msvc"};
  static const char *const k_iw_kws[] = {"if", "while"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  int has_null_in_tu = 0;
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < total && !has_null_in_tu; i++) {
    int eq_null = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_tok_eq(&toks[i], "NULL", &eq_null);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq_null) {
      has_null_in_tu = 1;
    } else if (toks[i].kind == CDD_TOKEN_PREPROC_INCLUDE) {
      size_t hi;
      for (hi = 0; hi < sizeof(k_null_hdrs) / sizeof(k_null_hdrs[0]); hi++) {
        rc = msvc_tok_contains_str(&toks[i], k_null_hdrs[hi], &has_null_in_tu);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_null_in_tu)
          break;
      }
    } else if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = msvc_tok_contains_str(&toks[i], "NULL", &has_null_in_tu);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i + 3 < total; i++) {
    int is_if_while = 0;
    int is_for = 0;
    toks = tree->base_tokens->tokens;
    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd <= 0)
      continue;

    rc = msvc_tok_in_words(&toks[i], k_iw_kws, 2, &is_if_while);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_if_while) {
      size_t lp = 0;
      size_t rp = total;
      rc = c_low_next_nz(toks, i + 1, total, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < total && toks[lp].kind == CDD_TOKEN_LPAREN) {
        rc = c_low_find_matching_delim(toks, lp, total, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < total) {
          rc = msvc_rewrite_cond_assign_clauses(
              tree, fn_ranges, num_fns, sem_env, has_null_in_tu, lp + 1, rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      continue;
    }

    rc = c_low_tok_eq(&toks[i], "for", &is_for);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_for) {
      size_t lp = 0;
      size_t rp = total;
      size_t semi1 = 0;
      size_t semi2 = 0;
      rc = msvc_find_for_header_semis(toks, i, total, &lp, &rp, &semi1, &semi2);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (semi1 > 0 && semi2 > semi1 + 1) {
        rc = msvc_rewrite_cond_assign_clauses(tree, fn_ranges, num_fns, sem_env,
                                              has_null_in_tu, semi1 + 1, semi2);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Silences unreferenced named formal parameters in transformed function
 * definitions (`C4100` / `-Wunused-parameter`, `7.6.1`) without ever using
 * `(void)` discards or altering function prototypes.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_silence_unused_params(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char k_unused_helper[] =
      "#ifndef __CDD_UNUSED_PARAM_DEFINED\n"
      "#define __CDD_UNUSED_PARAM_DEFINED\n"
      "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
      "static __inline void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#elif defined(__GNUC__) || defined(__clang__)\n"
      "static __inline__ void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#else\n"
      "static void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#endif\n"
      "#endif\n";
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  int already_has_helper = 0;
  int need_helper = 0;
  size_t fi;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (num_fns == 0)
    return CDD_C_SUCCESS;

  for (i = 0; i < total && !already_has_helper; i++) {
    if (toks[i].length >= 18) {
      rc = msvc_tok_contains_str(&toks[i], "__CDD_UNUSED_PARAM_DEFINED",
                                 &already_has_helper);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    struct msvc_fn_param_decl_t params[32];
    size_t num_params = 0;
    struct c_low_strbuf_t sb;
    size_t pi;

    toks = tree->base_tokens->tokens;
    rc =
        msvc_extract_fn_param_decls(toks, sem_env, fn, params, 32, &num_params);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (num_params == 0)
      continue;

    memset(&sb, 0, sizeof(sb));
    for (pi = 0; pi < num_params; pi++) {
      const cdd_token_t *pt = &toks[params[pi].name_tok];
      char pnm[96];
      size_t plen = pt->length;
      int used = 0;
      size_t k;
      if (plen >= sizeof(pnm))
        continue;
      memcpy(pnm, pt->start, plen);
      pnm[plen] = '\0';

      for (k = fn->body_lb_tok + 1; k < fn->end_tok && !used; k++) {
        if (toks[k].length == 0)
          continue;
        if (toks[k].kind == CDD_TOKEN_IDENTIFIER && toks[k].length == plen &&
            memcmp(toks[k].start, pnm, plen) == 0) {
          size_t pk = 0;
          rc = c_low_prev_nz(toks, k, &pk);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (toks[pk - 1].kind != CDD_TOKEN_DOT &&
              toks[pk - 1].kind != CDD_TOKEN_ARROW) {
            used = 1;
          }
        } else if (toks[k].kind != CDD_TOKEN_STRING &&
                   toks[k].kind != CDD_TOKEN_CHAR && toks[k].length > plen) {
          const char *ts = (const char *)toks[k].start;
          size_t tlen = toks[k].length;
          size_t sp;
          for (sp = 0; sp + plen <= tlen && !used; sp++) {
            int hw = 0;
            rc = c_low_has_word_at(ts, tlen, sp, pnm, &hw);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (hw && !(sp > 0 && ts[sp - 1] == '.') &&
                !(sp > 1 && ts[sp - 2] == '-' && ts[sp - 1] == '>')) {
              used = 1;
            }
          }
        }
      }

      if (!used) {
        int by_val = (params[pi].is_reg || params[pi].is_decayed_fn);
        if (!by_val)
          need_helper = 1;
        rc = c_low_sb_append_n(&sb, 3, by_val ? "if (" : "__cdd_unused_param(&",
                               pnm, by_val ? " != 0) {} " : "); ");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
    }

    if (sb.len > 0) {
      size_t cur = fn->body_lb_tok + 1;
      size_t ins_tok = fn->end_tok;
      int pp_d = 0;

      rc = c_low_next_nz(toks, cur, fn->end_tok, &cur);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      while (cur < fn->end_tok) {
        size_t s0 = cur;
        size_t semi;
        int lpd = 0;
        int lbd = 0;
        int is_pp = 0;
        cdd_cst_scope_t *csc = sem_env->global_scope;
        struct msvc_local_var_decl_t dmy_d[1];
        size_t dmy_n = 0;
        int is_decl = 0;
        int is_ext = 0;
        char bty[64];

        if (toks[s0].kind == CDD_TOKEN_PREPROC_IFDEF ||
            toks[s0].kind == CDD_TOKEN_PREPROC_IFNDEF) {
          pp_d++;
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }
        if (toks[s0].kind == CDD_TOKEN_PREPROC_ENDIF) {
          pp_d -= (pp_d > 0);
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }
        rc = c_low_is_pp_tok(&toks[s0], &is_pp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (is_pp) {
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }

        semi = s0;
        while (semi < fn->end_tok) {
          if (toks[semi].length == 0) {
            semi++;
            continue;
          }
          if (toks[semi].kind == CDD_TOKEN_LBRACE) {
            if (semi == s0)
              break;
            lbd++;
          } else if (toks[semi].kind == CDD_TOKEN_RBRACE) {
            lbd -= (lbd > 0);
          } else if (C_LOW_TOK_NEST_DELTA(toks[semi].kind) > 0) {
            lpd++;
          } else if (C_LOW_TOK_NEST_DELTA(toks[semi].kind) < 0) {
            lpd -= (lpd > 0);
          } else if (lpd == 0 && lbd == 0 &&
                     toks[semi].kind == CDD_TOKEN_SEMICOLON) {
            break;
          }
          semi++;
        }
        if (semi >= fn->end_tok || toks[semi].kind != CDD_TOKEN_SEMICOLON) {
          ins_tok = s0;
          break;
        }
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[s0], &csc);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = msvc_parse_stmt_var_decls(toks, csc, s0, semi, &is_decl, &is_ext,
                                       bty, sizeof(bty), dmy_d, 1, &dmy_n);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (!is_decl) {
          ins_tok = s0;
          break;
        }
        rc = c_low_next_nz(toks, semi + 1, fn->end_tok, &cur);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        while (pp_d > 0 && toks[cur].kind == CDD_TOKEN_PREPROC_ENDIF) {
          pp_d--;
          rc = c_low_next_nz(toks, cur + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
        }
      }

      rc = c_low_prepend_tok(tree, &toks[ins_tok], sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (need_helper && !already_has_helper) {
    size_t t0 = 0;
    size_t t1 = 0;
    toks = tree->base_tokens->tokens;
    total = tree->base_tokens->size;
    rc = c_low_next_nz(toks, 0, total, &t0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_next_nz(toks, t0 + 1, total, &t1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[t0].kind == CDD_TOKEN_PREPROC_PRAGMA) {
      int is_once = 0;
      rc = msvc_tok_contains_str(&toks[t0], "once", &is_once);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_once) {
        char hbuf[640];
        CDD_SNPRINTF(hbuf, sizeof(hbuf), "\n%s", k_unused_helper);
        return c_low_append_tok(tree, &toks[t0], hbuf);
      }
    }
    if ((toks[t0].kind == CDD_TOKEN_PREPROC_IFNDEF ||
         toks[t0].kind == CDD_TOKEN_PREPROC_IFDEF) &&
        toks[t1].kind == CDD_TOKEN_PREPROC_DEFINE) {
      char hbuf[640];
      CDD_SNPRINTF(hbuf, sizeof(hbuf), "\n%s", k_unused_helper);
      return c_low_append_tok(tree, &toks[t1], hbuf);
    }
    return c_low_prepend_tok(tree, &toks[t0], k_unused_helper);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Executes Section 7.6 `/W4 /WX` & `-w4 -wx -we` warning-clean lowering
 * passes (`C4456`/`C4457`/`C4459` shadow alpha-renaming, `C4127` legacy
 * `do ... while (0)`, `C4554` bitwise-vs-equality precedence, `C4146` unsigned
 * unary negation, `C4018`/`C4389` signed/unsigned comparisons,
 * `C4244`/`C4267`/`C4245` narrowing casts, `C4706` assignment-in-conditional,
 * and `C4100` unreferenced formal parameters).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @param[in] do_llp64 Non-zero if `--llp64-safe` or `--with-auto-win-msvc`.
 * @param[in,out] sem_env Semantic scope environment.
 * @param[in] fn_ranges Dynamic array of indexed function spans.
 * @param[in] num_fns Number of indexed functions.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_run_w4_clean_passes(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config, int do_llp64,
    cdd_cst_scope_env_t *sem_env, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  cdd_c_error_t rc;

  rc = msvc_alpha_rename_shadowed_vars(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_lower_legacy_do_while_zero(tree, config);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_rewrite_unsigned_unary_neg(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_fix_signed_unsigned_comparisons(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_fix_bitwise_eq_precedence(tree, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (do_llp64) {
    rc = msvc_cast_narrowing_conversions(tree, fn_ranges, num_fns, sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = msvc_fix_assignment_in_conditional(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return msvc_silence_unused_params(tree, fn_ranges, num_fns, sem_env);
}

/**
 * @brief Applies LLP64 pointer-cast widening, Windows SDK typedef/macro
 * collision scoping, `stdout = fdopen(...)` lowering, and BSD `sockaddr.*_len`
 * / `dirent.d_namlen` / `tm_gmtoff` / `tm_zone` / `&tv.tv_sec` lowering on
 * `tree->base_tokens`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
msvc_port_extended_passes(cdd_cst_tree_t *tree,
                          const cdd_transform_config_t *config) {
  static const char *const k_sdk_macros[22] = {
      "ERROR",       "DELETE",  "IN",     "OUT",       "OPTIONAL",
      "LoadString",  "VOID",    "IGNORE", "STRICT",    "DIFFERENCE",
      "TRANSPARENT", "small",   "near",   "far",       "interface",
      "OBJ_BITMAP",  "min",     "max",    "SSIZE_MAX", "TRUE",
      "FALSE",       "PIPE_BUF"};
  static const char *const k_sdk_renames[17] = {
      "WORD", "HFILE", "DWORD", "BOOL",   "BOOLEAN", "BYTE",
      "CHAR", "UCHAR", "SHORT", "USHORT", "INT",     "UINT",
      "LONG", "ULONG", "FLOAT", "INPUT",  "eof"};
  int with_awm =
      (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0);
  int do_llp64 =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE)) != 0);
  int do_bsd =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT)) != 0);
  int do_sdk_hygiene =
      (with_awm ||
       (config && (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                   config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
                   config->target_profile == CDD_TARGET_PROFILE_WATCOM)));
  int needs_stdint = 0;
  int needs_iptr_abs = 0;
  int needs_bsd_tm = 0;
  int needs_tv_timep = 0;
  int needs_fmt64 = 0;
  int has_compat_macro = 0;
  uint64_t guarded_td_mask = 0;
  uint64_t guarded_macro_mask = 0;
  uint64_t tu_defined_macro_mask = 0;
  uint64_t tu_defined_td_mask = 0;
  size_t top_stmt_tok = 0;
  int top_bd = 0;
  int top_pd = 0;
  int in_enum_body = 0;
  int enum_bd = 0;
  int in_decl_stmt = 0;
  char(*fn_td_names)[64] = NULL;
  size_t num_fn_tds = 0;
  size_t cap_fn_tds = 0;
  struct msvc_tt_field_t *tt_fields = NULL;
  size_t num_tt_fields = 0;
  size_t cap_tt_fields = 0;
  char(*arr_or_ptr_fields)[48] = NULL;
  size_t num_arr_ptr_fields = 0;
  size_t cap_arr_ptr_fields = 0;
  struct msvc_fn_range_t *fn_ranges = NULL;
  size_t num_fns = 0;
  size_t cap_fns = 0;
  struct msvc_tainted_var_t *tainted_vars = NULL;
  size_t num_tainted_vars = 0;
  size_t cap_tainted_vars = 0;
  struct msvc_tainted_fld_t *tainted_flds = NULL;
  size_t num_tainted_flds = 0;
  size_t cap_tainted_flds = 0;
  struct msvc_static_ptr_param_t *static_ptr_params = NULL;
  size_t num_static_ptr_params = 0;
  size_t cap_static_ptr_params = 0;
  cdd_cst_scope_env_t *sem_env = NULL;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  rc = msvc_rename_tu_local_safe_crt_syms(tree);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (!do_sdk_hygiene) {
    static const char *const k_sdk_hdrs[] = {"windows.h", "windef.h", "winnt.h",
                                             "io.h"};
    for (i = 0; i < tree->base_tokens->size && !do_sdk_hygiene; i++) {
      const cdd_token_t *itk = &tree->base_tokens->tokens[i];
      if (itk->kind == CDD_TOKEN_PREPROC_INCLUDE && itk->length < 128) {
        char ibuf[132];
        size_t hi;
        memcpy(ibuf, itk->start, itk->length);
        ibuf[itk->length] = '\0';
        for (hi = 0; hi < 4; hi++) {
          if (strstr(ibuf, k_sdk_hdrs[hi]) != NULL) {
            do_sdk_hygiene = 1;
            break;
          }
        }
      }
    }
  }

  if (!do_llp64 && !do_bsd && !do_sdk_hygiene)
    goto inject_gnu_strs;

  if (do_llp64 || do_sdk_hygiene) {
    rc = cdd_cst_build_semantic_info_ex(
        tree, config ? config->include_dirs : NULL,
        config ? config->num_include_dirs : 0, &sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;

    /* Index top-level function token spans `[start_tok, end_tok]` with
       preprocessor-conditional brace balancing so pointer taint on locals/
       parameters never leaks across distinct functions or `#if`/`#else` arms.
     */
    rc = msvc_index_top_level_fns(tree, &fn_ranges, &num_fns, &cap_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (do_llp64) {

    /* Pre-scan `GLOBALS( ... )` field declarations, `#define` `(void *)(long)`
       pointer casts, struct array/pointer fields, and pointer-annotated
       `struct` `long` fields (`lib.h`). */
    {
      int s_bd = 0;
      int in_struct = 0;
      int fld_has_ptr_or_arr = 0;
      const cdd_token_t *last_fld_id = NULL;
      for (i = 0; i < tree->base_tokens->size; i++) {
        cdd_token_t *ptk = &tree->base_tokens->tokens[i];
        if (ptk->kind == CDD_TOKEN_PREPROC_DEFINE && ptk->length > 14) {
          rc = msvc_rewrite_define_llp64_casts(tree, ptk, &needs_stdint);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (ptk->kind == CDD_TOKEN_IDENTIFIER && ptk->length == 7 &&
                   memcmp(ptk->start, "GLOBALS", 7) == 0 &&
                   i + 2 < tree->base_tokens->size &&
                   tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t gk = i + 2;
          int gpd = 1;
          size_t decl_s = gk;
          while (gk < tree->base_tokens->size) {
            enum cdd_token_kind_t gkind = tree->base_tokens->tokens[gk].kind;
            if (gkind == CDD_TOKEN_LPAREN)
              gpd++;
            else if (gkind == CDD_TOKEN_RPAREN) {
              gpd--;
              if (gpd == 0)
                break;
            } else if (gpd == 1 && gkind == CDD_TOKEN_SEMICOLON) {
              int base_sz = 0;
              int base_64 = 0;
              int saw_star = 0;
              size_t dk;
              if (decl_s < gk) {
                static const char *const k_g64_tys[] = {
                    "intptr_t", "uintptr_t", "ptrdiff_t", "ssize_t", "SSIZE_T"};
                const cdd_token_t *bt = &tree->base_tokens->tokens[decl_s];
                if (bt->length == 6 && memcmp(bt->start, "size_t", 6) == 0) {
                  base_sz = 1;
                  base_64 = 1;
                } else {
                  rc = msvc_tok_in_words(bt, k_g64_tys, 5, &base_64);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              for (dk = decl_s + 1; dk <= gk; dk++) {
                const cdd_token_t *dt = &tree->base_tokens->tokens[dk];
                if (dt->kind == CDD_TOKEN_STAR) {
                  saw_star = 1;
                } else if ((dt->kind == CDD_TOKEN_COMMA ||
                            dt->kind == CDD_TOKEN_SEMICOLON) &&
                           dk > decl_s + 1) {
                  const cdd_token_t *nm_t = &tree->base_tokens->tokens[dk - 1];
                  if (nm_t->kind == CDD_TOKEN_IDENTIFIER &&
                      nm_t->length < sizeof(tt_fields[0].name)) {
                    rc =
                        msvc_vec_ensure_cap((void **)&tt_fields, num_tt_fields,
                                            &cap_tt_fields, sizeof(*tt_fields));
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    memcpy(tt_fields[num_tt_fields].name, nm_t->start,
                           nm_t->length);
                    tt_fields[num_tt_fields].name[nm_t->length] = '\0';
                    tt_fields[num_tt_fields].is_ptr = saw_star;
                    tt_fields[num_tt_fields].is_size_t = (!saw_star && base_sz);
                    tt_fields[num_tt_fields].is_iptr_or_sz =
                        (!saw_star && base_64);
                    num_tt_fields++;
                  }
                  saw_star = 0;
                }
              }
              decl_s = gk + 1;
            }
            gk++;
          }
        } else if ((ptk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                    (ptk->length == 5 &&
                     memcmp(ptk->start, "union", 5) == 0)) &&
                   i + 2 < tree->base_tokens->size &&
                   (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACE ||
                    tree->base_tokens->tokens[i + 2].kind ==
                        CDD_TOKEN_LBRACE)) {
          in_struct = 1;
        } else if (ptk->kind == CDD_TOKEN_LBRACE) {
          s_bd++;
          fld_has_ptr_or_arr = 0;
          last_fld_id = NULL;
        } else if (ptk->kind == CDD_TOKEN_RBRACE) {
          s_bd--;
          if (s_bd == 0)
            in_struct = 0;
          fld_has_ptr_or_arr = 0;
          last_fld_id = NULL;
        } else if (in_struct && s_bd >= 1) {
          int is_ll_f = 0;
          if (ptk->kind == CDD_TOKEN_STAR || ptk->kind == CDD_TOKEN_LBRACKET) {
            fld_has_ptr_or_arr = 1;
            if (ptk->kind == CDD_TOKEN_LBRACKET) {
              while (i + 1 < tree->base_tokens->size &&
                     tree->base_tokens->tokens[i + 1].kind !=
                         CDD_TOKEN_RBRACKET) {
                i++;
              }
            }
          } else if (ptk->kind == CDD_TOKEN_IDENTIFIER) {
            int is_ptd_f = 0;
            rc = msvc_is_opaque_ptr_typedef_name(ptk, &is_ptd_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (is_ptd_f)
              fld_has_ptr_or_arr = 1;
            else
              last_fld_id = ptk;
          } else if (ptk->kind == CDD_TOKEN_COMMA ||
                     ptk->kind == CDD_TOKEN_SEMICOLON) {
            if (fld_has_ptr_or_arr && last_fld_id != NULL &&
                last_fld_id->length < 48) {
              rc = msvc_vec_ensure_cap((void **)&arr_or_ptr_fields,
                                       num_arr_ptr_fields, &cap_arr_ptr_fields,
                                       sizeof(*arr_or_ptr_fields));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              memcpy(arr_or_ptr_fields[num_arr_ptr_fields], last_fld_id->start,
                     last_fld_id->length);
              arr_or_ptr_fields[num_arr_ptr_fields][last_fld_id->length] = '\0';
              num_arr_ptr_fields++;
            }
            fld_has_ptr_or_arr = 0;
            last_fld_id = NULL;
          }
          if (s_bd == 1 && ptk->length == 4 &&
              memcmp(ptk->start, "long", 4) == 0 &&
              i + 2 < tree->base_tokens->size &&
              tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER &&
              tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_SEMICOLON) {
            rc = msvc_is_long_long_tok(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, &is_ll_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (!is_ll_f) {
              const cdd_trivia_t *trv =
                  (i + 3 < tree->base_tokens->size)
                      ? tree->base_tokens->tokens[i + 3].leading_trivia
                      : tree->base_tokens->tokens[i + 2].trailing_trivia;
              int mentions_ptr = 0;
              for (; trv != NULL; trv = trv->next) {
                if (i + 3 < tree->base_tokens->size &&
                    trv->kind == TRIVIA_NEWLINE)
                  break;
                if (trv->length >= 7) {
                  size_t tk_c;
                  for (tk_c = 0; tk_c + 7 <= trv->length; tk_c++) {
                    if (memcmp(trv->start + tk_c, "pointer", 7) == 0) {
                      mentions_ptr = 1;
                      break;
                    }
                  }
                  if (mentions_ptr)
                    break;
                }
              }
              if (mentions_ptr) {
                needs_stdint = 1;
                rc = msvc_add_tainted_fld(&tainted_flds, &num_tainted_flds,
                                          &cap_tainted_flds,
                                          &tree->base_tokens->tokens[i + 1], 0);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (tree->base_tokens->tokens[i - 1].length == 8 &&
                    memcmp(tree->base_tokens->tokens[i - 1].start, "unsigned",
                           8) == 0) {
                  rc = msvc_replace_token_span(tree, i - 1, i, "uintptr_t");
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                } else {
                  rc = replace_token_with_text(tree, ptk, CDD_TOKEN_IDENTIFIER,
                                               "intptr_t", 8);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
            }
          }
        }
      }
    }
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (do_sdk_hygiene) {
      if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        guarded_macro_mask = tu_defined_macro_mask;
        top_stmt_tok = i + 1;
      } else if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                 t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
        if (t->kind == CDD_TOKEN_PREPROC_DEFINE && t->length >= 10) {
          const char *dp = (const char *)t->start;
          size_t dk = 1;
          size_t id_s;
          size_t id_l;
          size_t mi;
          while (dp[dk] == ' ' || dp[dk] == '\t')
            dk++;
          dk += 6;
          while (dk < t->length && (dp[dk] == ' ' || dp[dk] == '\t'))
            dk++;
          id_s = dk;
          while (dk < t->length &&
                 (isalnum((unsigned char)dp[dk]) || dp[dk] == '_')) {
            dk++;
          }
          id_l = dk - id_s;
          for (mi = 0; mi < 22; mi++) {
            size_t ml = strlen(k_sdk_macros[mi]);
            if (id_l == ml && memcmp(dp + id_s, k_sdk_macros[mi], ml) == 0) {
              tu_defined_macro_mask |= ((uint64_t)1 << mi);
              if ((guarded_macro_mask & ((uint64_t)1 << mi)) == 0) {
                char pbuf[1536];
                const char *pp = NULL;
                if (t->length < sizeof(pbuf) - 32) {
                  guarded_macro_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(pbuf, sizeof(pbuf), "#undef %s\n%.*s",
                               k_sdk_macros[mi], (int)t->length, dp);
                  rc = cdd_pool_string_safe(tree, pbuf, &pp);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc =
                      replace_token_with_text(tree, t, t->kind, pp, strlen(pp));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
          for (mi = 0; mi < 17; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (id_l == rl && memcmp(dp + id_s, k_sdk_renames[mi], rl) == 0) {
              tu_defined_td_mask |= ((uint64_t)1 << mi);
              break;
            }
          }
        }
        if (top_bd == 0 && top_pd == 0)
          top_stmt_tok = i + 1;
      } else {
        if (with_awm && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
            memcmp(t->start, "extern", 6) == 0 &&
            i + 5 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].length == 4 &&
            memcmp(tree->base_tokens->tokens[i + 1].start, "char", 4) == 0 &&
            tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 4].length == 7 &&
            memcmp(tree->base_tokens->tokens[i + 4].start, "environ", 7) == 0 &&
            tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_SEMICOLON) {
          rc = msvc_replace_token_span(
              tree, i, i + 5,
              "\n#if !defined(_MSC_VER) && !defined(environ)\nextern char "
              "**environ;\n#endif\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i += 5;
          continue;
        }
        if (t->kind == CDD_TOKEN_IDENTIFIER) {
          size_t mi;
          int is_ty_kw_s = 0;
          if (t->length == 4 && memcmp(t->start, "enum", 4) == 0) {
            in_enum_body = 1;
            enum_bd = top_bd;
          }
          if (top_pd == 0 && !in_decl_stmt) {
            rc = msvc_is_c_type_kw(t, &is_ty_kw_s);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (is_ty_kw_s ||
                (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) ||
                (t->length == 6 && memcmp(t->start, "static", 6) == 0) ||
                (t->length == 6 && memcmp(t->start, "extern", 6) == 0)) {
              in_decl_stmt = 1;
            }
          }
          for (mi = 0; mi < 22; mi++) {
            size_t ml = strlen(k_sdk_macros[mi]);
            if (mi >= 19 && !(in_enum_body && top_bd == enum_bd + 1))
              continue;
            if ((guarded_macro_mask & ((uint64_t)1 << mi)) == 0 &&
                t->length == ml &&
                memcmp(t->start, k_sdk_macros[mi], ml) == 0) {
              int is_decl = 0;
              rc = msvc_is_user_c_decl(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, in_enum_body,
                                       enum_bd, top_bd, top_pd, in_decl_stmt,
                                       &is_decl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (is_decl) {
                size_t anchor =
                    (top_stmt_tok < i &&
                     tree->base_tokens->tokens[top_stmt_tok].length > 0)
                        ? top_stmt_tok
                        : i;
                cdd_token_t *at = &tree->base_tokens->tokens[anchor];
                char ubuf[512];
                const char *pu = NULL;
                in_decl_stmt = 1;
                if (at->length < sizeof(ubuf) - 40) {
                  guarded_macro_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(ubuf, sizeof(ubuf), "\n#undef %s\n%.*s",
                               k_sdk_macros[mi], (int)at->length,
                               (const char *)at->start);
                  rc = cdd_pool_string_safe(tree, ubuf, &pu);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = replace_token_with_text(tree, at, at->kind, pu,
                                               strlen(pu));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
          /* `<winnt.h>`/`<windef.h>` typedef & `<io.h>` `eof` collisions on
             non-`typedef` user C declarations (`enum`, variables, functions) */
          for (mi = 0; mi < 17; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (mi == 16 &&
                !(top_pd == 0 &&
                  (top_bd == 0 || (in_enum_body && top_bd == enum_bd + 1))))
              continue;
            if ((guarded_td_mask & ((uint64_t)1 << mi)) == 0 &&
                (tu_defined_td_mask & ((uint64_t)1 << mi)) == 0 &&
                t->length == rl &&
                memcmp(t->start, k_sdk_renames[mi], rl) == 0) {
              int is_decl = 0;
              rc = msvc_is_user_c_decl(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, in_enum_body,
                                       enum_bd, top_bd, top_pd, in_decl_stmt,
                                       &is_decl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (is_decl) {
                size_t anchor =
                    (top_stmt_tok < i &&
                     tree->base_tokens->tokens[top_stmt_tok].length > 0)
                        ? top_stmt_tok
                        : i;
                cdd_token_t *at = &tree->base_tokens->tokens[anchor];
                char tdbuf[512];
                const char *ptd = NULL;
                in_decl_stmt = 1;
                if (at->length < sizeof(tdbuf) - 64) {
                  guarded_td_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(tdbuf, sizeof(tdbuf),
                               "\n#undef %s\n#define %s __awm_tu_%s\n%.*s",
                               k_sdk_renames[mi], k_sdk_renames[mi],
                               k_sdk_renames[mi], (int)at->length,
                               (const char *)at->start);
                  rc = cdd_pool_string_safe(tree, tdbuf, &ptd);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = replace_token_with_text(tree, at, at->kind, ptd,
                                               strlen(ptd));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
        } else if (t->kind == CDD_TOKEN_KEYWORD_INT ||
                   t->kind == CDD_TOKEN_KEYWORD_STRUCT) {
          if (top_pd == 0)
            in_decl_stmt = 1;
        }
        if (t->kind == CDD_TOKEN_LPAREN) {
          top_pd++;
        } else if (t->kind == CDD_TOKEN_RPAREN && top_pd > 0) {
          top_pd--;
        } else if (t->kind == CDD_TOKEN_LBRACE) {
          top_bd++;
          if (!in_enum_body)
            in_decl_stmt = 0;
        } else if (t->kind == CDD_TOKEN_RBRACE) {
          top_bd--;
          if (in_enum_body && top_bd <= enum_bd)
            in_enum_body = 0;
          if (top_pd == 0)
            in_decl_stmt = 0;
          if (top_bd == 0 && top_pd == 0)
            top_stmt_tok = i + 1;
        } else if (t->kind == CDD_TOKEN_SEMICOLON && top_pd == 0) {
          in_decl_stmt = 0;
          if (top_bd == 0) {
            in_enum_body = 0;
            top_stmt_tok = i + 1;
          }
        }
      }
    }

    /* 1. Windows SDK typedef/macro collision scoping (`WORD`, `HFILE`, `DWORD`,
          `BOOL`, `BOOLEAN`, `BYTE`, `CHAR`, `SHORT`, `INT`, `LONG`, `eof`)
          and function-pointer `typedef void *Name;` lowering */
    if (do_sdk_hygiene && t->length == 7 &&
        memcmp(t->start, "typedef", 7) == 0) {
      size_t k = i + 1;
      int bd = 0;
      while (k < tree->base_tokens->size) {
        if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACE &&
                 bd > 0)
          bd--;
        else if (bd == 0 &&
                 tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON)
          break;
        k++;
      }
      if (k > i + 1 && k < tree->base_tokens->size) {
        const cdd_token_t *alias_t = &tree->base_tokens->tokens[k - 1];
        /* Track `typedef Ret (*Name)(Params);` across `#if` branches and lower
           alternate `#else typedef void *Name;` shims (`wepoll.c`) to ISO C
           function-pointer `typedef void (*Name)(void);` (avoids MSVC C4152).
         */
        if (with_awm && k >= i + 8 &&
            tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN &&
            tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i + 4].length < 64 &&
            tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_LPAREN) {
          rc = msvc_vec_ensure_cap((void **)&fn_td_names, num_fn_tds,
                                   &cap_fn_tds, sizeof(*fn_td_names));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          memcpy(fn_td_names[num_fn_tds],
                 tree->base_tokens->tokens[i + 4].start,
                 tree->base_tokens->tokens[i + 4].length);
          fn_td_names[num_fn_tds][tree->base_tokens->tokens[i + 4].length] =
              '\0';
          num_fn_tds++;
        } else if (with_awm && k == i + 4 &&
                   tree->base_tokens->tokens[i + 1].length == 4 &&
                   memcmp(tree->base_tokens->tokens[i + 1].start, "void", 4) ==
                       0 &&
                   tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
                   alias_t->kind == CDD_TOKEN_IDENTIFIER &&
                   alias_t->length < 64) {
          char cand_td[64];
          size_t fi;
          memcpy(cand_td, alias_t->start, alias_t->length);
          cand_td[alias_t->length] = '\0';
          for (fi = 0; fi < num_fn_tds; fi++) {
            if (strcmp(fn_td_names[fi], cand_td) == 0) {
              char fn_repl[128];
              CDD_SNPRINTF(fn_repl, sizeof(fn_repl),
                           "typedef void (*%s)(void);", cand_td);
              rc = msvc_replace_token_span(tree, i, k, fn_repl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              i = k;
              in_decl_stmt = 0;
              if (top_bd == 0)
                top_stmt_tok = k + 1;
              break;
            }
          }
          if (i == k)
            continue;
        }
        {
          size_t ti_s;
          for (ti_s = 0; ti_s < 17; ti_s++) {
            size_t sl = strlen(k_sdk_renames[ti_s]);
            if ((guarded_td_mask & ((uint64_t)1 << ti_s)) == 0 &&
                (tu_defined_td_mask & ((uint64_t)1 << ti_s)) == 0 &&
                alias_t->length == sl &&
                memcmp(alias_t->start, k_sdk_renames[ti_s], sl) == 0) {
              char tdbuf[512];
              const char *ptd = NULL;
              guarded_td_mask |= ((uint64_t)1 << ti_s);
              CDD_SNPRINTF(tdbuf, sizeof(tdbuf),
                           "\n#undef %s\n#define %s __awm_tu_%s\n%.*s",
                           k_sdk_renames[ti_s], k_sdk_renames[ti_s],
                           k_sdk_renames[ti_s], (int)t->length,
                           (const char *)t->start);
              rc = cdd_pool_string_safe(tree, tdbuf, &ptd);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = replace_token_with_text(tree, t, t->kind, ptd, strlen(ptd));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              break;
            }
          }
        }
      }
    }
  }

  if (do_sdk_hygiene) {
    rc = msvc_sanitize_preproc_defines(tree, &has_compat_macro);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* 2. `[fclose(std*);] std* = fdopen(fd, mode); [if (std* == NULL)]`
          (`usr.bin/write/write.c`) */
    if (with_awm && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 5 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 2].length == 6 &&
        memcmp(tree->base_tokens->tokens[i + 2].start, "fdopen", 6) == 0 &&
        tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_LPAREN) {
      int std_fd = -1;
      if (t->length == 6 && memcmp(t->start, "stdout", 6) == 0)
        std_fd = 1;
      else if (t->length == 5 && memcmp(t->start, "stdin", 5) == 0)
        std_fd = 0;
      else if (t->length == 6 && memcmp(t->start, "stderr", 6) == 0)
        std_fd = 2;
      if (std_fd >= 0) {
        size_t lp = i + 3;
        size_t rp = lp + 1;
        size_t comma_i = 0;
        int pd = 1;
        /* Keep UCRT `stdout` `FILE *` open if preceded by `fclose(std*);` */
        if (i >= 5 &&
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_SEMICOLON &&
            tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[i - 3].length == t->length &&
            memcmp(tree->base_tokens->tokens[i - 3].start, t->start,
                   t->length) == 0 &&
            tree->base_tokens->tokens[i - 4].kind == CDD_TOKEN_LPAREN &&
            tree->base_tokens->tokens[i - 5].length == 6 &&
            memcmp(tree->base_tokens->tokens[i - 5].start, "fclose", 6) == 0) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i - 5],
                                       CDD_TOKEN_IDENTIFIER, "fflush", 6);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if (pd == 1 && comma_i == 0 &&
                     tree->base_tokens->tokens[rp].kind == CDD_TOKEN_COMMA) {
            comma_i = rp;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size && comma_i > lp + 1) {
          char fd_expr[128];
          char repl[224];
          rc = msvc_slice_tokens(tree->base_tokens->tokens, lp + 1, comma_i,
                                 fd_expr, sizeof(fd_expr));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (rp + 7 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON &&
              tree->base_tokens->tokens[rp + 2].kind == CDD_TOKEN_KEYWORD_IF &&
              tree->base_tokens->tokens[rp + 3].kind == CDD_TOKEN_LPAREN &&
              tree->base_tokens->tokens[rp + 4].length == t->length &&
              memcmp(tree->base_tokens->tokens[rp + 4].start, t->start,
                     t->length) == 0 &&
              tree->base_tokens->tokens[rp + 5].kind == CDD_TOKEN_EQ &&
              tree->base_tokens->tokens[rp + 6].length == 4 &&
              memcmp(tree->base_tokens->tokens[rp + 6].start, "NULL", 4) == 0 &&
              tree->base_tokens->tokens[rp + 7].kind == CDD_TOKEN_RPAREN) {
            CDD_SNPRINTF(repl, sizeof(repl), "if (posix_dup2(%s, %d) < 0)",
                         fd_expr, std_fd);
            rc = msvc_replace_token_span(tree, i, rp + 7, repl);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            i = rp + 7;
            continue;
          }
          CDD_SNPRINTF(repl, sizeof(repl), "posix_dup2(%s, %d)", fd_expr,
                       std_fd);
          rc = msvc_replace_token_span(tree, i, rp, repl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i = rp;
          continue;
        }
      }
    }

    /* 3. LLP64 `sizeof(<long_spec>) == 8` and full-expression
          `(<long_spec>)<ptr_expr>` & `(<long_spec> *)&<agg>` widening */
    if (do_llp64 && t->length == 6 && memcmp(t->start, "sizeof", 6) == 0 &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t sk;
      for (sk = i + 2; sk < tree->base_tokens->size && sk <= i + 5; sk++) {
        if (tree->base_tokens->tokens[sk].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[sk].kind == CDD_TOKEN_LPAREN ||
            tree->base_tokens->tokens[sk].kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tree->base_tokens->tokens[sk].length == 4 &&
            memcmp(tree->base_tokens->tokens[sk].start, "long", 4) == 0) {
          size_t ss_s = 0;
          size_t ss_e = 0;
          int ss_u = 0;
          int ss_ll = 0;
          rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                         tree->base_tokens->size, sk, &ss_s,
                                         &ss_e, &ss_u, &ss_ll);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!ss_ll && ss_s == i + 2 && ss_e + 2 < tree->base_tokens->size &&
              tree->base_tokens->tokens[ss_e + 1].kind == CDD_TOKEN_RPAREN &&
              tree->base_tokens->tokens[ss_e + 2].kind == CDD_TOKEN_EQ) {
            rc = msvc_replace_token_span(tree, ss_s, ss_e, "void *");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
          break;
        }
      }
    }

    /* `(<long_spec> *)&<aggregate>` pointer-slot cursor initialization
       (`toybox` `lib/args.c` `long *nextarg = (long *)&this;`) */
    if (do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 5 < tree->base_tokens->size) {
      int is_ulp_cast = 0;
      int is_slp_cast = 0;
      size_t rp_p = 0;
      size_t pk;
      for (pk = i + 1; pk <= i + 4; pk++) {
        if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[pk].kind == CDD_TOKEN_LPAREN ||
            tree->base_tokens->tokens[pk].kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tree->base_tokens->tokens[pk].length == 4 &&
            memcmp(tree->base_tokens->tokens[pk].start, "long", 4) == 0) {
          size_t ps_s = 0;
          size_t ps_e = 0;
          int ps_u = 0;
          int ps_ll = 0;
          rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                         tree->base_tokens->size, pk, &ps_s,
                                         &ps_e, &ps_u, &ps_ll);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!ps_ll && ps_s == i + 1 && ps_e + 3 < tree->base_tokens->size &&
              tree->base_tokens->tokens[ps_e + 1].kind == CDD_TOKEN_STAR &&
              tree->base_tokens->tokens[ps_e + 2].kind == CDD_TOKEN_RPAREN) {
            rp_p = ps_e + 2;
            if (ps_u)
              is_ulp_cast = 1;
            else
              is_slp_cast = 1;
          }
          break;
        }
      }
      if ((is_slp_cast || is_ulp_cast) &&
          tree->base_tokens->tokens[rp_p + 1].length == 1 &&
          tree->base_tokens->tokens[rp_p + 1].start[0] == '&' && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_ASSIGN &&
          tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_IDENTIFIER) {
        struct msvc_var_scope_t p_sc;
        int can_w_p = 0;
        rc = msvc_resolve_var_scope(
            tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
            num_fns, i - 2, &tree->base_tokens->tokens[i - 2], &p_sc);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = msvc_can_widen_var_with_static(
            tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
            num_fns, sem_env, &tree->base_tokens->tokens[i - 2], &p_sc, 1,
            &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
            &static_ptr_params, &num_static_ptr_params, &cap_static_ptr_params,
            &can_w_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (can_w_p) {
          needs_stdint = 1;
          rc = msvc_replace_token_span(tree, i + 1, rp_p - 1,
                                       is_ulp_cast ? "uintptr_t *"
                                                   : "intptr_t *");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = msvc_add_tainted_var(
              &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
              &tree->base_tokens->tokens[i - 2], p_sc.fn_id, p_sc.blk_start,
              p_sc.blk_end, 1);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i = rp_p;
          continue;
        }
      }
    }

    if (do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 3 < tree->base_tokens->size) {
      int is_ulong_cast = 0;
      int is_slong_cast = 0;
      size_t rp_c = 0;
      {
        size_t ck;
        for (ck = i + 1; ck < tree->base_tokens->size && ck <= i + 4; ck++) {
          if (tree->base_tokens->tokens[ck].kind == CDD_TOKEN_RPAREN ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_LPAREN ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_STAR ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_SEMICOLON) {
            break;
          }
          if (tree->base_tokens->tokens[ck].length == 4 &&
              memcmp(tree->base_tokens->tokens[ck].start, "long", 4) == 0) {
            size_t cs_s = 0;
            size_t cs_e = 0;
            int cs_u = 0;
            int cs_ll = 0;
            rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                           tree->base_tokens->size, ck, &cs_s,
                                           &cs_e, &cs_u, &cs_ll);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (!cs_ll && cs_s == i + 1 && cs_e + 2 < tree->base_tokens->size &&
                tree->base_tokens->tokens[cs_e + 1].kind == CDD_TOKEN_RPAREN) {
              rp_c = cs_e + 1;
              if (cs_u)
                is_ulong_cast = 1;
              else
                is_slong_cast = 1;
            }
            break;
          }
        }
      }
      if (is_ulong_cast || is_slong_cast) {
        const cdd_token_t *op_t = &tree->base_tokens->tokens[rp_c + 1];
        size_t op_end = rp_c + 2;
        int operand_is_ptr = 0;

        rc = msvc_scan_cast_operand_end(tree->base_tokens->tokens,
                                        tree->base_tokens->size, rp_c + 1,
                                        &op_end);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        if ((op_t->length == 1 && op_t->start[0] == '&') ||
            op_t->kind == CDD_TOKEN_STRING) {
          operand_is_ptr = 1;
        }
        if (!operand_is_ptr) {
          rc = msvc_in_void_ptr_cast_ctx(tree->base_tokens->tokens, i,
                                         &operand_is_ptr);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            op_t->length == 4 && memcmp(op_t->start, "NULL", 4) == 0 &&
            op_end == rp_c + 2) {
          operand_is_ptr = 1;
        }
        /* `TT.<field>` from Toybox `GLOBALS(...)` */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            op_t->length == 2 && memcmp(op_t->start, "TT", 2) == 0 &&
            rp_c + 3 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_DOT &&
            tree->base_tokens->tokens[rp_c + 3].kind == CDD_TOKEN_IDENTIFIER) {
          const cdd_token_t *ft = &tree->base_tokens->tokens[rp_c + 3];
          size_t gi;
          for (gi = 0; gi < num_tt_fields; gi++) {
            if (strlen(tt_fields[gi].name) == ft->length &&
                memcmp(tt_fields[gi].name, ft->start, ft->length) == 0 &&
                tt_fields[gi].is_ptr) {
              operand_is_ptr = 1;
              break;
            }
          }
        }
        /* Known pointer-returning functions (`dlsym`, `xstrdup`, `dirname`) */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            rp_c + 2 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_LPAREN) {
          rc = msvc_is_known_ptr_fn(op_t, &operand_is_ptr);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        /* Parenthesized assignment `(long)(ff = fn(...))` -> check `ff` */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_LPAREN &&
            rp_c + 3 < op_end &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[rp_c + 3].kind == CDD_TOKEN_ASSIGN) {
          op_t = &tree->base_tokens->tokens[rp_c + 2];
          op_end = rp_c + 3;
        }
        /* Semantic type evaluation across bare symbols, calls, and members */
        if (!operand_is_ptr) {
          cdd_cst_scope_t *cur_sc = sem_env->global_scope;
          char ety[160];
          int etn = 0;
          rc = msvc_find_scope_for_token(sem_env->global_scope, op_t, &cur_sc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          ety[0] = '\0';
          rc = cdd_cst_eval_tokens_type(
              sem_env, cur_sc, op_t,
              (size_t)(&tree->base_tokens->tokens[op_end] - op_t),
              CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety), &etn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!etn && strchr(ety, '*') != NULL) {
            operand_is_ptr = 1;
          }
          /* Fallback for struct array/pointer members (`(long)new->name` where
             `new` is a C++ keyword or unresolved expression) */
          if (!operand_is_ptr && op_t->kind != CDD_TOKEN_STAR &&
              op_end >= rp_c + 4 &&
              (tree->base_tokens->tokens[op_end - 2].kind == CDD_TOKEN_ARROW ||
               tree->base_tokens->tokens[op_end - 2].kind == CDD_TOKEN_DOT)) {
            const cdd_token_t *mft = &tree->base_tokens->tokens[op_end - 1];
            size_t afi;
            for (afi = 0; afi < num_arr_ptr_fields; afi++) {
              if (strlen(arr_or_ptr_fields[afi]) == mft->length &&
                  memcmp(arr_or_ptr_fields[afi], mft->start, mft->length) ==
                      0) {
                operand_is_ptr = 1;
                break;
              }
            }
            if (!operand_is_ptr && op_t->length == 3 &&
                memcmp(op_t->start, "new", 3) == 0 && mft->length == 4 &&
                memcmp(mft->start, "name", 4) == 0) {
              operand_is_ptr = 1;
            }
          }
          if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
              op_t->length < 96 &&
              op_end == (size_t)(op_t - tree->base_tokens->tokens) + 1) {
            char snm[96];
            const cdd_cst_scope_t *sc_it = cur_sc;
            int resolved_sym = 0;
            memcpy(snm, op_t->start, op_t->length);
            snm[op_t->length] = '\0';
            for (; sc_it != NULL && !resolved_sym; sc_it = sc_it->parent) {
              const cdd_cst_symbol_t *it;
              for (it = sc_it->symbols; it != NULL; it = it->next) {
                if (strcmp(it->name, snm) == 0) {
                  if (it->kind == CDD_CST_SYMBOL_FUNCTION) {
                    operand_is_ptr = 1;
                  }
                  resolved_sym = 1;
                  break;
                }
              }
            }
          }
          if (!operand_is_ptr) {
            rc = msvc_is_opaque_or_xhdr_ptr_operand(
                tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
                num_fns, (size_t)(op_t - tree->base_tokens->tokens), op_end,
                &operand_is_ptr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
        if (operand_is_ptr) {
          const char *cast_repl = is_ulong_cast ? "uintptr_t" : "intptr_t";
          needs_stdint = 1;
          /* Record LHS variable/field/pointer-slot tainted by pointer cast
             (or keep 32-bit `long` via `(long)(intptr_t)` when `&<lhs>`
             forbids widening `<lhs>`). */
          {
            size_t bk = i;
            int bpd = 0;
            while (bk > 0) {
              enum cdd_token_kind_t bkind =
                  tree->base_tokens->tokens[bk - 1].kind;
              if (bkind == CDD_TOKEN_SEMICOLON || bkind == CDD_TOKEN_LBRACE ||
                  bkind == CDD_TOKEN_RBRACE) {
                break;
              }
              if (bkind == CDD_TOKEN_RPAREN)
                bpd++;
              else if (bkind == CDD_TOKEN_LPAREN) {
                if (bpd == 0) {
                  if (bk >= 2 && (tree->base_tokens->tokens[bk - 2].kind ==
                                      CDD_TOKEN_IDENTIFIER ||
                                  (tree->base_tokens->tokens[bk - 2].kind >=
                                       CDD_TOKEN_KEYWORD_IF &&
                                   tree->base_tokens->tokens[bk - 2].kind <=
                                       CDD_TOKEN_KEYWORD_SWITCH))) {
                    break;
                  }
                } else {
                  bpd--;
                }
              } else if (bpd == 0 && bkind == CDD_TOKEN_ASSIGN && bk >= 2) {
                size_t le = bk - 1;
                int has_deref = 0;
                /* Unwrap `*(<lhs>) = ...` or `*<lhs> = ...` */
                if (tree->base_tokens->tokens[le - 1].kind ==
                    CDD_TOKEN_RPAREN) {
                  size_t lp_l = le - 1;
                  int lpd = 1;
                  while (lp_l > 0 && lpd > 0) {
                    lp_l--;
                    if (tree->base_tokens->tokens[lp_l].kind ==
                        CDD_TOKEN_RPAREN)
                      lpd++;
                    else if (tree->base_tokens->tokens[lp_l].kind ==
                             CDD_TOKEN_LPAREN)
                      lpd--;
                  }
                  if (lpd == 0 && lp_l > 0 &&
                      tree->base_tokens->tokens[lp_l - 1].kind ==
                          CDD_TOKEN_STAR) {
                    has_deref = 1;
                    le = le - 1;
                  }
                }
                if (!has_deref) {
                  size_t ds = le;
                  while (ds > 0 && (tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_IDENTIFIER ||
                                    tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_DOT ||
                                    tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_ARROW)) {
                    ds--;
                  }
                  if (ds > 0 && tree->base_tokens->tokens[ds - 1].kind ==
                                    CDD_TOKEN_STAR) {
                    has_deref = 1;
                  }
                }
                if (tree->base_tokens->tokens[le - 1].kind ==
                    CDD_TOKEN_IDENTIFIER) {
                  const cdd_token_t *vt = &tree->base_tokens->tokens[le - 1];
                  if (le >= 2 && (tree->base_tokens->tokens[le - 2].kind ==
                                      CDD_TOKEN_DOT ||
                                  tree->base_tokens->tokens[le - 2].kind ==
                                      CDD_TOKEN_ARROW)) {
                    rc = msvc_add_tainted_fld(&tainted_flds, &num_tainted_flds,
                                              &cap_tainted_flds, vt,
                                              has_deref ? 1 : 0);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  } else {
                    struct msvc_var_scope_t lhs_sc;
                    rc = msvc_resolve_var_scope(
                        tree->base_tokens->tokens, tree->base_tokens->size,
                        fn_ranges, num_fns, le - 1, vt, &lhs_sc);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (lhs_sc.found_scope && lhs_sc.is_single_long &&
                        lhs_sc.is_ptr_slot == (has_deref ? 1 : 0)) {
                      int can_w = 0;
                      rc = msvc_can_widen_var_with_static(
                          tree->base_tokens->tokens, tree->base_tokens->size,
                          fn_ranges, num_fns, sem_env, vt, &lhs_sc,
                          has_deref ? 1 : 0, &tainted_vars, &num_tainted_vars,
                          &cap_tainted_vars, &static_ptr_params,
                          &num_static_ptr_params, &cap_static_ptr_params,
                          &can_w);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup;
                      if (can_w) {
                        rc = msvc_add_tainted_var(
                            &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
                            vt, lhs_sc.fn_id, lhs_sc.blk_start, lhs_sc.blk_end,
                            has_deref ? 1 : 0);
                        if (rc != CDD_C_SUCCESS)
                          goto cleanup;
                      } else {
                        cast_repl = lhs_sc.is_unsigned_long
                                        ? "unsigned long)(uintptr_t"
                                        : "long)(intptr_t";
                      }
                    }
                  }
                }
                break;
              }
              bk--;
            }
          }
          rc = msvc_replace_token_span(tree, i + 1, rp_c - 1, cast_repl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i = rp_c;
          continue;
        }
      }
    }

    /* 4. BSD `.sa_len`/`.ss_len`, `->d_namlen`, `.tm_gmtoff`/`.tm_zone`, and
          struct-member POSIX function-pointer macro protection */
    if ((do_bsd || has_compat_macro) &&
        (t->kind == CDD_TOKEN_DOT || t->kind == CDD_TOKEN_ARROW) && i > 0) {
      int is_arrow = (t->kind == CDD_TOKEN_ARROW);
      const cdd_token_t *fld = &tree->base_tokens->tokens[i + 1];
      int is_sa_len = 0;
      int is_namlen =
          (do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 8 &&
           memcmp(fld->start, "d_namlen", 8) == 0);
      int is_tm_gmtoff =
          (do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 9 &&
           memcmp(fld->start, "tm_gmtoff", 9) == 0);
      int is_tm_zone =
          (do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 7 &&
           memcmp(fld->start, "tm_zone", 7) == 0);
      int is_posix_mem_call = 0;

      if (do_bsd) {
        rc = msvc_is_bsd_sa_len_field(fld, &is_sa_len);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if ((with_awm || has_compat_macro) && i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN) {
        rc = msvc_is_posix_macro_member(fld, &is_posix_mem_call);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      /* Designated initializer `{ .sin_len = ..., ... }` removal (`ctl.c`) */
      if (is_sa_len && !is_arrow &&
          (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_LBRACE ||
           tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_COMMA) &&
          i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_ASSIGN) {
        size_t re = i + 3;
        int rpd = 0;
        while (re < tree->base_tokens->size) {
          enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
          if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET ||
              rk == CDD_TOKEN_LBRACE)
            rpd++;
          else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET ||
                   rk == CDD_TOKEN_RBRACE) {
            if (rpd == 0)
              break;
            rpd--;
          } else if (rpd == 0 && rk == CDD_TOKEN_COMMA) {
            re++;
            break;
          }
          re++;
        }
        if (re > i + 3) {
          rc = msvc_replace_token_span(tree, i, re - 1, "");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i = re - 1;
          continue;
        }
      }

      if (is_sa_len || is_namlen || is_tm_gmtoff || is_tm_zone ||
          is_posix_mem_call) {
        size_t ls = i;
        rc = msvc_find_member_lhs_start(tree->base_tokens->tokens, i, &ls);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (ls < i) {
          char lhs_s[160];
          rc = msvc_slice_tokens(tree->base_tokens->tokens, ls, i, lhs_s,
                                 sizeof(lhs_s));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;

          if (is_posix_mem_call) {
            char repl[240];
            CDD_SNPRINTF(repl, sizeof(repl), "(%s%s%.*s)", lhs_s,
                         is_arrow ? "->" : ".", (int)fld->length,
                         (const char *)fld->start);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            i = i + 1;
            continue;
          } else if (is_sa_len && i + 2 < tree->base_tokens->size &&
                     tree->base_tokens->tokens[i + 2].kind ==
                         CDD_TOKEN_ASSIGN) {
            /* `<lhs>.sa_len = <rhs>` -> `((void)(<rhs>))` */
            size_t re = i + 3;
            int rpd = 0;
            while (re < tree->base_tokens->size) {
              enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
              if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
                rpd++;
              else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
                if (rpd == 0)
                  break;
                rpd--;
              } else if (rpd == 0 &&
                         (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA)) {
                break;
              }
              re++;
            }
            if (re > i + 3) {
              char rhs_s[192];
              char repl[256];
              rc = msvc_slice_tokens(tree->base_tokens->tokens, i + 3, re,
                                     rhs_s, sizeof(rhs_s));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              CDD_SNPRINTF(repl, sizeof(repl), "((void)(%s))", rhs_s);
              rc = msvc_replace_token_span(tree, ls, re - 1, repl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              i = re - 1;
              continue;
            }
          } else if (is_sa_len) {
            char repl[320];
            int is_ss =
                (fld->length == 6 && memcmp(fld->start, "ss_len", 6) == 0);
            int is_generic_sa =
                (fld->length == 6 && memcmp(fld->start, "sa_len", 6) == 0);
            if (is_ss || is_generic_sa) {
              const char *fam = is_ss ? "ss_family" : "sa_family";
              const char *op_s = is_arrow ? "->" : ".";
              CDD_SNPRINTF(repl, sizeof(repl),
                           "((((%s)%s%s) == AF_INET6) ? "
                           "(int)sizeof(struct sockaddr_in6) : "
                           "(int)sizeof(struct sockaddr_in))",
                           lhs_s, op_s, fam);
            } else {
              CDD_SNPRINTF(repl, sizeof(repl),
                           is_arrow ? "(sizeof(*(%s)))" : "(sizeof(%s))",
                           lhs_s);
            }
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            i = i + 1;
            continue;
          } else if (is_namlen && !(i + 2 < tree->base_tokens->size &&
                                    tree->base_tokens->tokens[i + 2].kind ==
                                        CDD_TOKEN_ASSIGN)) {
            char repl[256];
            CDD_SNPRINTF(repl, sizeof(repl),
                         is_arrow ? "((size_t)strlen((%s)->d_name))"
                                  : "((size_t)strlen((%s).d_name))",
                         lhs_s);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            i = i + 1;
            continue;
          } else if ((is_tm_gmtoff || is_tm_zone) &&
                     !(i + 2 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[i + 2].kind ==
                           CDD_TOKEN_ASSIGN)) {
            char repl[256];
            needs_bsd_tm = 1;
            CDD_SNPRINTF(repl, sizeof(repl), "%s(%s(%s))",
                         is_tm_gmtoff ? "__awm_bsd_tm_gmtoff"
                                      : "__awm_bsd_tm_zone",
                         is_arrow ? "" : "&", lhs_s);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            i = i + 1;
            continue;
          }
        }
      }
    }

    /* 5. Win64 `&<expr>.tv_sec` / `&<expr>->tv_sec` passed to `time_t *` APIs
          (`xo_syslog.c` `localtime_r(&tv.tv_sec, &tm)`, `getent.c`,
       `readcdf.c`)
     */
    if (do_llp64 && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
        tree->base_tokens->tokens[i + 2].length == 1 &&
        tree->base_tokens->tokens[i + 2].start[0] == '&') {
      int is_tfn = 0;
      rc = msvc_is_timep_fn(t, &is_tfn);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_tfn) {
        size_t ae = i + 3;
        int apd = 0;
        while (ae < tree->base_tokens->size) {
          enum cdd_token_kind_t ak = tree->base_tokens->tokens[ae].kind;
          if (ak == CDD_TOKEN_LPAREN || ak == CDD_TOKEN_LBRACKET)
            apd++;
          else if (ak == CDD_TOKEN_RPAREN || ak == CDD_TOKEN_RBRACKET) {
            if (apd == 0)
              break;
            apd--;
          } else if (apd == 0 && ak == CDD_TOKEN_COMMA) {
            break;
          }
          ae++;
        }
        if (ae >= i + 5 && tree->base_tokens->tokens[ae - 1].length == 6 &&
            memcmp(tree->base_tokens->tokens[ae - 1].start, "tv_sec", 6) == 0 &&
            (tree->base_tokens->tokens[ae - 2].kind == CDD_TOKEN_DOT ||
             tree->base_tokens->tokens[ae - 2].kind == CDD_TOKEN_ARROW)) {
          char tv_s[160];
          char repl[224];
          needs_tv_timep = 1;
          rc = msvc_slice_tokens(tree->base_tokens->tokens, i + 3, ae, tv_s,
                                 sizeof(tv_s));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          CDD_SNPRINTF(repl, sizeof(repl), "__awm_tv_timep((long long)(%s))",
                       tv_s);
          rc = msvc_replace_token_span(tree, i + 2, ae - 1, repl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i = ae - 1;
          continue;
        }
      }
    }
  }

  /* Pre-collect `(void *)<ident>`, `(void *)*<ptr>`, `(void *)*<obj>->fld`,
     and `? (uintptr_t)... : <ident>` pointer taint before format & declaration
     widening passes. */
  if (do_llp64) {
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *t = &tree->base_tokens->tokens[i];
      if (t->length == 0)
        continue;

      /* `labs(<expr_with_intptr>)` -> `__awm_iptr_abs((intptr_t)(<expr>))` */
      if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 4 &&
          memcmp(t->start, "labs", 4) == 0 && i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        int has_iptr = 0;
        while (rp < tree->base_tokens->size) {
          const cdd_token_t *at = &tree->base_tokens->tokens[rp];
          if (at->kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (at->kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if ((at->length == 8 &&
                      memcmp(at->start, "intptr_t", 8) == 0) ||
                     (at->length == 9 &&
                      memcmp(at->start, "uintptr_t", 9) == 0)) {
            has_iptr = 1;
          }
          rp++;
        }
        if (has_iptr && rp < tree->base_tokens->size) {
          needs_stdint = 1;
          needs_iptr_abs = 1;
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__awm_iptr_abs", 14);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }

      /* `(void *)<ident>` / `(void *)*<ident>` / `(void *)*<obj>->fld` */
      if (t->kind == CDD_TOKEN_LPAREN && i + 4 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].length == 4 &&
          memcmp(tree->base_tokens->tokens[i + 1].start, "void", 4) == 0 &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        size_t vs = i + 4;
        size_t ve = vs + 1;
        int v_deref = 0;
        if (tree->base_tokens->tokens[vs].kind == CDD_TOKEN_STAR &&
            vs + 1 < tree->base_tokens->size) {
          v_deref = 1;
          vs++;
        }
        rc = msvc_scan_cast_operand_end(tree->base_tokens->tokens,
                                        tree->base_tokens->size, vs, &ve);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (ve == vs + 1 &&
            tree->base_tokens->tokens[vs].kind == CDD_TOKEN_IDENTIFIER) {
          struct msvc_var_scope_t v_sc;
          rc = msvc_resolve_var_scope(
              tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
              num_fns, vs, &tree->base_tokens->tokens[vs], &v_sc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (v_sc.found_scope && v_sc.is_single_long &&
              v_sc.is_ptr_slot == v_deref) {
            int can_w_v = 0;
            rc = msvc_can_widen_var_with_static(
                tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
                num_fns, sem_env, &tree->base_tokens->tokens[vs], &v_sc,
                v_deref, &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
                &static_ptr_params, &num_static_ptr_params,
                &cap_static_ptr_params, &can_w_v);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (can_w_v) {
              rc = msvc_add_tainted_var(
                  &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
                  &tree->base_tokens->tokens[vs], v_sc.fn_id, v_sc.blk_start,
                  v_sc.blk_end, v_deref);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            } else {
              needs_stdint = 1;
              rc = msvc_replace_token_span(tree, i, i + 3,
                                           v_sc.is_unsigned_long
                                               ? "(void *)(uintptr_t)"
                                               : "(void *)(intptr_t)");
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        } else if (ve >= vs + 3 &&
                   (tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_ARROW ||
                    tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_DOT) &&
                   tree->base_tokens->tokens[ve - 1].kind ==
                       CDD_TOKEN_IDENTIFIER) {
          rc = msvc_add_tainted_fld(
              &tainted_flds, &num_tainted_flds, &cap_tainted_flds,
              &tree->base_tokens->tokens[ve - 1], v_deref);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }

      /* Ternary `? (uintptr_t)... : <ident>` taints `<ident>` (`ls.c` `zprint`)
       */
      if (t->length == 1 && t->start[0] == '?' &&
          i + 4 < tree->base_tokens->size) {
        size_t ck = i + 1;
        int saw_iptr = 0;
        int cpd = 0;
        while (ck < tree->base_tokens->size) {
          const cdd_token_t *ct = &tree->base_tokens->tokens[ck];
          if (ct->kind == CDD_TOKEN_LPAREN)
            cpd++;
          else if (ct->kind == CDD_TOKEN_RPAREN) {
            if (cpd == 0)
              break;
            cpd--;
          } else if (cpd == 0 && ct->kind == CDD_TOKEN_COLON) {
            break;
          }
          if ((ct->length == 8 && memcmp(ct->start, "intptr_t", 8) == 0) ||
              (ct->length == 9 && memcmp(ct->start, "uintptr_t", 9) == 0)) {
            saw_iptr = 1;
          }
          ck++;
        }
        if (saw_iptr && ck + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[ck].kind == CDD_TOKEN_COLON &&
            tree->base_tokens->tokens[ck + 1].kind == CDD_TOKEN_IDENTIFIER) {
          struct msvc_var_scope_t t_sc;
          int can_w_t = 0;
          rc = msvc_resolve_var_scope(
              tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
              num_fns, ck + 1, &tree->base_tokens->tokens[ck + 1], &t_sc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = msvc_can_widen_var_with_static(
              tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges,
              num_fns, sem_env, &tree->base_tokens->tokens[ck + 1], &t_sc, 0,
              &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
              &static_ptr_params, &num_static_ptr_params,
              &cap_static_ptr_params, &can_w_t);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (can_w_t) {
            rc = msvc_add_tainted_var(
                &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
                &tree->base_tokens->tokens[ck + 1], t_sc.fn_id, t_sc.blk_start,
                t_sc.blk_end, 0);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
      }
    }

    /* Propagate 1-hop pointer-width arithmetic taint (`next` -> `end`) */
    rc = msvc_propagate_1hop_llp64_taint(
        tree->base_tokens->tokens, tree->base_tokens->size, fn_ranges, num_fns,
        sem_env, &tainted_vars, &num_tainted_vars, &cap_tainted_vars,
        &static_ptr_params, &num_static_ptr_params, &cap_static_ptr_params);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Promote pointer-tainted `struct`/`union` `long *` and `long` fields
       (including sibling `union { long l; ... }` slots inside a pointer-slot
       struct such as `toybox` `lib/args.c` `struct opts`). */
    if (num_tainted_flds > 0) {
      size_t si = 0;
      while (si < tree->base_tokens->size) {
        const cdd_token_t *stk = &tree->base_tokens->tokens[si];
        if ((stk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (stk->length == 5 && memcmp(stk->start, "union", 5) == 0)) &&
            si + 2 < tree->base_tokens->size &&
            (tree->base_tokens->tokens[si + 1].kind == CDD_TOKEN_LBRACE ||
             tree->base_tokens->tokens[si + 2].kind == CDD_TOKEN_LBRACE)) {
          size_t lb_idx =
              (tree->base_tokens->tokens[si + 1].kind == CDD_TOKEN_LBRACE)
                  ? (si + 1)
                  : (si + 2);
          size_t rb_idx = lb_idx + 1;
          int sbd = 1;
          int struct_has_ptr_slot = 0;
          size_t fk;
          while (rb_idx < tree->base_tokens->size) {
            if (tree->base_tokens->tokens[rb_idx].kind == CDD_TOKEN_LBRACE)
              sbd++;
            else if (tree->base_tokens->tokens[rb_idx].kind ==
                     CDD_TOKEN_RBRACE) {
              sbd--;
              if (sbd == 0)
                break;
            }
            rb_idx++;
          }
          for (fk = lb_idx + 1; fk + 2 < rb_idx; fk++) {
            if (tree->base_tokens->tokens[fk].length == 4 &&
                memcmp(tree->base_tokens->tokens[fk].start, "long", 4) == 0) {
              size_t fs_s = 0;
              size_t fs_e = 0;
              int fs_u = 0;
              int fs_ll = 0;
              rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                             tree->base_tokens->size, fk, &fs_s,
                                             &fs_e, &fs_u, &fs_ll);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!fs_ll && fs_e + 2 < rb_idx &&
                  tree->base_tokens->tokens[fs_e + 1].kind == CDD_TOKEN_STAR &&
                  tree->base_tokens->tokens[fs_e + 2].kind ==
                      CDD_TOKEN_IDENTIFIER) {
                const cdd_token_t *fnm = &tree->base_tokens->tokens[fs_e + 2];
                size_t tfi;
                for (tfi = 0; tfi < num_tainted_flds; tfi++) {
                  if (tainted_flds[tfi].is_ptr_slot &&
                      strlen(tainted_flds[tfi].name) == fnm->length &&
                      memcmp(tainted_flds[tfi].name, fnm->start, fnm->length) ==
                          0) {
                    struct_has_ptr_slot = 1;
                    break;
                  }
                }
              }
            }
          }
          sbd = 1;
          for (fk = lb_idx + 1; fk + 1 < rb_idx; fk++) {
            cdd_token_t *ftk = &tree->base_tokens->tokens[fk];
            if (ftk->kind == CDD_TOKEN_LBRACE) {
              sbd++;
            } else if (ftk->kind == CDD_TOKEN_RBRACE) {
              sbd--;
            } else if (ftk->length == 4 && memcmp(ftk->start, "long", 4) == 0) {
              size_t fs_s = 0;
              size_t fs_e = 0;
              int fs_u = 0;
              int fs_ll = 0;
              rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                             tree->base_tokens->size, fk, &fs_s,
                                             &fs_e, &fs_u, &fs_ll);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!fs_ll && fs_e + 1 < rb_idx) {
                const cdd_token_t *aft = &tree->base_tokens->tokens[fs_e + 1];
                int want_ptr =
                    (aft->kind == CDD_TOKEN_STAR && fs_e + 2 < rb_idx &&
                     tree->base_tokens->tokens[fs_e + 2].kind ==
                         CDD_TOKEN_IDENTIFIER);
                int want_val = (aft->kind == CDD_TOKEN_IDENTIFIER);
                const cdd_token_t *fnm =
                    want_ptr ? &tree->base_tokens->tokens[fs_e + 2] : aft;
                int do_widen = 0;
                if (want_ptr || want_val) {
                  size_t tfi;
                  for (tfi = 0; tfi < num_tainted_flds; tfi++) {
                    if (tainted_flds[tfi].is_ptr_slot == (want_ptr ? 1 : 0) &&
                        strlen(tainted_flds[tfi].name) == fnm->length &&
                        memcmp(tainted_flds[tfi].name, fnm->start,
                               fnm->length) == 0) {
                      do_widen = 1;
                      break;
                    }
                  }
                  if (!do_widen && want_val && struct_has_ptr_slot &&
                      sbd >= 2) {
                    do_widen = 1;
                    rc = msvc_add_tainted_fld(&tainted_flds, &num_tainted_flds,
                                              &cap_tainted_flds, fnm, 0);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
                }
                if (do_widen) {
                  needs_stdint = 1;
                  rc = msvc_replace_token_span(tree, fs_s, fs_e,
                                               fs_u ? "uintptr_t" : "intptr_t");
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  fk = fs_e;
                }
              }
            }
          }
          si = rb_idx + 1;
          continue;
        }
        si++;
      }
    }

    /* Format-specifier LLP64 fixes (`%...l{d,i,u,x,X}` on 64-bit `intptr_t`/
       `size_t`/`time_t` -> `__AWM_PRI*64`, `sscanf` `%lu` -> `%zu`, `TT.<long>`
       `(long)`, and `%02x` signed `char` -> `(unsigned char)`) */
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *t = &tree->base_tokens->tokens[i];
      if (t->length < 4 || t->kind != CDD_TOKEN_STRING)
        continue;
      if (memchr(t->start, '%', t->length) != NULL) {
        int rewrote_ll = 0;
        rc = msvc_port_rewrite_llp64_printf(
            tree, i, fn_ranges, num_fns, sem_env, tt_fields, num_tt_fields,
            tainted_vars, num_tainted_vars, tainted_flds, num_tainted_flds,
            &needs_fmt64, &rewrote_ll);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (!rewrote_ll && t->length >= 5) {
          char sbuf[160];
          if (t->length < sizeof(sbuf) - 4) {
            char *lu_p;
            char *hx_p;
            memcpy(sbuf, t->start, t->length);
            sbuf[t->length] = '\0';
            lu_p = strstr(sbuf, "%lu");
            if (lu_p != NULL && i + 5 < tree->base_tokens->size) {
              /* Check following call arguments up to `)` for `TT.<size_t_fld>`
               */
              size_t ak = i + 1;
              int apd = 0;
              int has_tt_sz = 0;
              while (ak + 2 < tree->base_tokens->size) {
                const cdd_token_t *atk = &tree->base_tokens->tokens[ak];
                if (atk->kind == CDD_TOKEN_LPAREN)
                  apd++;
                else if (atk->kind == CDD_TOKEN_RPAREN) {
                  if (apd == 0)
                    break;
                  apd--;
                } else if (atk->length == 2 &&
                           memcmp(atk->start, "TT", 2) == 0 &&
                           tree->base_tokens->tokens[ak + 1].kind ==
                               CDD_TOKEN_DOT &&
                           tree->base_tokens->tokens[ak + 2].kind ==
                               CDD_TOKEN_IDENTIFIER) {
                  const cdd_token_t *ft = &tree->base_tokens->tokens[ak + 2];
                  size_t gi;
                  for (gi = 0; gi < num_tt_fields; gi++) {
                    if (strlen(tt_fields[gi].name) == ft->length &&
                        memcmp(tt_fields[gi].name, ft->start, ft->length) ==
                            0 &&
                        tt_fields[gi].is_size_t) {
                      has_tt_sz = 1;
                      break;
                    }
                  }
                }
                ak++;
              }
              if (has_tt_sz) {
                const char *ps = NULL;
                lu_p[1] = 'z';
                rc = cdd_pool_string_safe(tree, sbuf, &ps);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = replace_token_with_text(tree, t, CDD_TOKEN_STRING, ps,
                                             strlen(ps));
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
            }
            {
              const char *fp = strchr(sbuf, '%');
              while (fp != NULL && fp[1] == '%') {
                fp = strchr(fp + 2, '%');
              }
              if (fp != NULL &&
                  (strncmp(fp, "%ld", 3) == 0 || strncmp(fp, "%08lx", 5) == 0 ||
                   strncmp(fp, "%lx", 3) == 0) &&
                  i + 5 < tree->base_tokens->size &&
                  tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_COMMA &&
                  tree->base_tokens->tokens[i + 2].length == 2 &&
                  memcmp(tree->base_tokens->tokens[i + 2].start, "TT", 2) ==
                      0 &&
                  tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_DOT &&
                  tree->base_tokens->tokens[i + 4].kind ==
                      CDD_TOKEN_IDENTIFIER &&
                  (tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_RPAREN ||
                   tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_COMMA)) {
                /* Cast `TT.<long>` explicitly to `(long)` / `(unsigned long)`
                 */
                int is_ulx = (strncmp(fp, "%08lx", 5) == 0 ||
                              strncmp(fp, "%lx", 3) == 0);
                char c_s[128];
                CDD_SNPRINTF(
                    c_s, sizeof(c_s), "%s(TT.%.*s)",
                    is_ulx ? "(unsigned long)" : "(long)",
                    (int)tree->base_tokens->tokens[i + 4].length,
                    (const char *)tree->base_tokens->tokens[i + 4].start);
                rc = msvc_replace_token_span(tree, i + 2, i + 4, c_s);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
            }
            hx_p = strstr(sbuf, "%02x");
            if (hx_p == NULL)
              hx_p = strstr(sbuf, "%02X");
            if (hx_p != NULL) {
              /* Find `, <ident>[<idx>])` in enclosing `*printf` call */
              size_t ck = i + 1;
              int cpd = 0;
              size_t comma_p = 0;
              while (ck < tree->base_tokens->size) {
                if (tree->base_tokens->tokens[ck].kind == CDD_TOKEN_LPAREN)
                  cpd++;
                else if (tree->base_tokens->tokens[ck].kind ==
                         CDD_TOKEN_RPAREN) {
                  if (cpd == 0)
                    break;
                  cpd--;
                } else if (cpd == 0 && tree->base_tokens->tokens[ck].kind ==
                                           CDD_TOKEN_COMMA) {
                  comma_p = ck;
                }
                ck++;
              }
              if (comma_p > 0 && ck == comma_p + 5 &&
                  tree->base_tokens->tokens[comma_p + 1].kind ==
                      CDD_TOKEN_IDENTIFIER &&
                  tree->base_tokens->tokens[comma_p + 2].kind ==
                      CDD_TOKEN_LBRACKET &&
                  tree->base_tokens->tokens[comma_p + 4].kind ==
                      CDD_TOKEN_RBRACKET) {
                const cdd_token_t *arr_t =
                    &tree->base_tokens->tokens[comma_p + 1];
                cdd_cst_scope_t *cur_sc = sem_env->global_scope;
                char aty[128];
                int atn = 0;
                rc = msvc_find_scope_for_token(sem_env->global_scope, arr_t,
                                               &cur_sc);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                aty[0] = '\0';
                rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, arr_t, 1,
                                              CDD_CST_TYPE_MODE_RVALUE, aty,
                                              sizeof(aty), &atn);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (!atn && strncmp(aty, "char", 4) == 0 &&
                    strstr(aty, "unsigned") == NULL) {
                  char sub_s[96];
                  char uc_s[140];
                  rc = msvc_slice_tokens(tree->base_tokens->tokens, comma_p + 1,
                                         ck, sub_s, sizeof(sub_s));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  CDD_SNPRINTF(uc_s, sizeof(uc_s), "((unsigned char)(%s))",
                               sub_s);
                  rc = msvc_replace_token_span(tree, comma_p + 1, ck - 1, uc_s);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
            }
          }
        }
      }
    }

    /* Widen forward `static` prototypes of simultaneously widened TU-local
       `static` `[unsigned] long *` functions. */
    if (num_static_ptr_params > 0) {
      struct msvc_pp_bd_t pr_pp;
      memset(&pr_pp, 0, sizeof(pr_pp));
      for (i = 0; i + 4 < tree->base_tokens->size; i++) {
        cdd_token_t *pt = &tree->base_tokens->tokens[i];
        rc = msvc_pp_brace_step(&pr_pp, pt);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (pr_pp.bd == 0 && pt->kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t fn_at_p = 0;
          size_t spi;
          rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_at_p);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (fn_at_p != 0)
            continue;
          for (spi = 0; spi < num_static_ptr_params; spi++) {
            if (strlen(static_ptr_params[spi].fn_name) == pt->length &&
                memcmp(static_ptr_params[spi].fn_name, pt->start, pt->length) ==
                    0) {
              int ppd = 1;
              size_t ps = i + 2;
              size_t cur_p = 0;
              size_t pk;
              for (pk = i + 2; pk < tree->base_tokens->size && ppd > 0; pk++) {
                if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_LPAREN)
                  ppd++;
                else if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN)
                  ppd--;
                if ((ppd == 1 &&
                     tree->base_tokens->tokens[pk].kind == CDD_TOKEN_COMMA) ||
                    ppd == 0) {
                  if (cur_p == static_ptr_params[spi].param_idx) {
                    size_t lk;
                    for (lk = ps; lk < pk; lk++) {
                      if (tree->base_tokens->tokens[lk].length == 4 &&
                          memcmp(tree->base_tokens->tokens[lk].start, "long",
                                 4) == 0) {
                        size_t sp_s = 0;
                        size_t sp_e = 0;
                        int is_u = 0;
                        int is_ll = 0;
                        rc = msvc_parse_long_type_span(
                            tree->base_tokens->tokens, tree->base_tokens->size,
                            lk, &sp_s, &sp_e, &is_u, &is_ll);
                        if (rc != CDD_C_SUCCESS)
                          goto cleanup;
                        if (!is_ll) {
                          needs_stdint = 1;
                          rc = msvc_replace_token_span(
                              tree, sp_s, sp_e,
                              static_ptr_params[spi].is_unsigned ? "uintptr_t"
                                                                 : "intptr_t");
                          if (rc != CDD_C_SUCCESS)
                            goto cleanup;
                        }
                        break;
                      }
                    }
                    break;
                  }
                  cur_p++;
                  ps = pk + 1;
                }
              }
            }
          }
        }
      }
    }

    /* Promote `long <tainted_var>` -> `intptr_t`, `long *<tainted_ptr>` ->
       `intptr_t *`, and `unsigned long` (all ISO C specifier orders) ->
       `uintptr_t` within the exact tainted `(fn_id, blk_start, blk_end)`
       lexical scope, checking `brace_depth == 0` directly for file-scope
       globals and splitting mixed multi-declarator statements. */
    if (num_tainted_vars > 0) {
      struct msvc_pp_bd_t decl_pp;
      int decl_pd = 0;
      int agg_bd_base = -1;
      size_t stmt_head_s = 0;
      int stmt_is_typedef = 0;
      memset(&decl_pp, 0, sizeof(decl_pp));
      for (i = 0; i + 1 < tree->base_tokens->size; i++) {
        cdd_token_t *lt = &tree->base_tokens->tokens[i];
        int cur_bd;
        int prev_bd = decl_pp.bd;
        if (lt->length == 0)
          continue;
        if (lt->length == 7 && memcmp(lt->start, "typedef", 7) == 0 &&
            decl_pd == 0) {
          stmt_is_typedef = 1;
        }
        rc = msvc_pp_brace_step(&decl_pp, lt);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        cur_bd = decl_pp.bd;
        if (lt->kind == CDD_TOKEN_LBRACE) {
          if (agg_bd_base < 0 && i >= 1) {
            const cdd_token_t *p1 = &tree->base_tokens->tokens[i - 1];
            const cdd_token_t *p2 =
                (i >= 2) ? &tree->base_tokens->tokens[i - 2] : NULL;
            int p1_agg =
                (p1->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                 (p1->length == 5 && memcmp(p1->start, "union", 5) == 0));
            int p2_agg =
                (p2 != NULL && p1->kind == CDD_TOKEN_IDENTIFIER &&
                 (p2->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                  (p2->length == 5 && memcmp(p2->start, "union", 5) == 0)));
            if (p1_agg || p2_agg)
              agg_bd_base = prev_bd;
          }
          stmt_head_s = i + 1;
          stmt_is_typedef = 0;
          continue;
        }
        if (lt->kind == CDD_TOKEN_RBRACE) {
          if (agg_bd_base >= 0 && cur_bd <= agg_bd_base)
            agg_bd_base = -1;
          stmt_head_s = i + 1;
          stmt_is_typedef = 0;
          continue;
        }
        if (lt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
            lt->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
          if (decl_pd == 0)
            stmt_head_s = i + 1;
          continue;
        }
        if (lt->kind == CDD_TOKEN_LPAREN) {
          decl_pd++;
          continue;
        }
        if (lt->kind == CDD_TOKEN_RPAREN) {
          if (decl_pd > 0)
            decl_pd--;
          continue;
        }
        if (lt->kind == CDD_TOKEN_SEMICOLON) {
          if (decl_pd == 0) {
            stmt_head_s = i + 1;
            stmt_is_typedef = 0;
          }
          continue;
        }
        if (agg_bd_base >= 0 || stmt_is_typedef)
          continue;

        if (lt->length == 4 && memcmp(lt->start, "long", 4) == 0) {
          size_t sp_s = 0;
          size_t sp_e = 0;
          int is_u_d = 0;
          int is_ll_d = 0;
          int decl_ptr_slot = 0;
          size_t vid_idx;
          size_t decl_fn_id = 0;

          rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                         tree->base_tokens->size, i, &sp_s,
                                         &sp_e, &is_u_d, &is_ll_d);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_ll_d)
            continue;
          vid_idx = sp_e + 1;
          while (vid_idx < tree->base_tokens->size &&
                 (tree->base_tokens->tokens[vid_idx].length == 0 ||
                  (tree->base_tokens->tokens[vid_idx].length == 5 &&
                   memcmp(tree->base_tokens->tokens[vid_idx].start, "const",
                          5) == 0) ||
                  (tree->base_tokens->tokens[vid_idx].length == 8 &&
                   memcmp(tree->base_tokens->tokens[vid_idx].start, "volatile",
                          8) == 0))) {
            vid_idx++;
          }
          if (vid_idx < tree->base_tokens->size &&
              tree->base_tokens->tokens[vid_idx].kind == CDD_TOKEN_STAR) {
            decl_ptr_slot = 1;
            vid_idx++;
          }
          if (vid_idx + 1 >= tree->base_tokens->size ||
              tree->base_tokens->tokens[vid_idx].kind != CDD_TOKEN_IDENTIFIER) {
            continue;
          }
          rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &decl_fn_id);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          /* 7.1.1: NEVER apply cross-function global taint widening when
             `decl_fn_id == 0` and `brace_depth > 0`! */
          if (decl_fn_id == 0 && cur_bd != 0)
            continue;

          if (decl_pd > 0) {
            /* Parameter or `for (...)` header single declarator */
            if (tree->base_tokens->tokens[vid_idx + 1].kind ==
                    CDD_TOKEN_RPAREN ||
                tree->base_tokens->tokens[vid_idx + 1].kind ==
                    CDD_TOKEN_COMMA ||
                tree->base_tokens->tokens[vid_idx + 1].kind ==
                    CDD_TOKEN_ASSIGN ||
                tree->base_tokens->tokens[vid_idx + 1].kind ==
                    CDD_TOKEN_SEMICOLON) {
              const cdd_token_t *vt = &tree->base_tokens->tokens[vid_idx];
              struct msvc_var_scope_t d_sc;
              size_t tv;
              int matched_tv = 0;
              rc = msvc_resolve_var_scope(tree->base_tokens->tokens,
                                          tree->base_tokens->size, fn_ranges,
                                          num_fns, vid_idx, vt, &d_sc);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (decl_fn_id != 0 && d_sc.fn_id == decl_fn_id) {
                for (tv = 0; tv < num_tainted_vars; tv++) {
                  if (tainted_vars[tv].is_ptr_slot == decl_ptr_slot &&
                      tainted_vars[tv].fn_id == d_sc.fn_id &&
                      tainted_vars[tv].blk_start == d_sc.blk_start &&
                      strlen(tainted_vars[tv].name) == vt->length &&
                      memcmp(tainted_vars[tv].name, vt->start, vt->length) ==
                          0) {
                    matched_tv = 1;
                    break;
                  }
                }
              }
              if (matched_tv) {
                needs_stdint = 1;
                rc = msvc_replace_token_span(tree, sp_s, sp_e,
                                             is_u_d ? "uintptr_t" : "intptr_t");
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                i = sp_e;
              }
            }
          } else if (tree->base_tokens->tokens[vid_idx + 1].kind ==
                         CDD_TOKEN_SEMICOLON ||
                     tree->base_tokens->tokens[vid_idx + 1].kind ==
                         CDD_TOKEN_ASSIGN ||
                     tree->base_tokens->tokens[vid_idx + 1].kind ==
                         CDD_TOKEN_COMMA) {
            /* Statement declaration (`long a = 1, b = 2;`): inspect all
               comma-separated declarators up to `;` */
            size_t d_s[16];
            size_t d_e[16];
            int d_match[16];
            size_t n_decls = 0;
            size_t match_cnt = 0;
            size_t sk = sp_e + 1;
            size_t cur_ds = sp_e + 1;
            int spd = 0;
            int sbd = 0;
            size_t semi_idx = 0;

            for (; sk < tree->base_tokens->size; sk++) {
              enum cdd_token_kind_t skk = tree->base_tokens->tokens[sk].kind;
              if (skk == CDD_TOKEN_LPAREN || skk == CDD_TOKEN_LBRACKET)
                spd++;
              else if (skk == CDD_TOKEN_RPAREN || skk == CDD_TOKEN_RBRACKET) {
                if (spd > 0)
                  spd--;
              } else if (skk == CDD_TOKEN_LBRACE)
                sbd++;
              else if (skk == CDD_TOKEN_RBRACE) {
                if (sbd > 0)
                  sbd--;
                else
                  break;
              } else if (spd == 0 && sbd == 0 &&
                         (skk == CDD_TOKEN_COMMA ||
                          skk == CDD_TOKEN_SEMICOLON)) {
                if (n_decls < 16) {
                  size_t dk = cur_ds;
                  int dstars = 0;
                  d_s[n_decls] = cur_ds;
                  d_e[n_decls] = sk;
                  d_match[n_decls] = 0;
                  while (dk < sk &&
                         tree->base_tokens->tokens[dk].kind == CDD_TOKEN_STAR) {
                    dstars++;
                    dk++;
                  }
                  if (dstars <= 1 && dk < sk &&
                      tree->base_tokens->tokens[dk].kind ==
                          CDD_TOKEN_IDENTIFIER &&
                      (dk + 1 == sk || tree->base_tokens->tokens[dk + 1].kind ==
                                           CDD_TOKEN_ASSIGN)) {
                    const cdd_token_t *vt = &tree->base_tokens->tokens[dk];
                    struct msvc_var_scope_t d_sc;
                    size_t tv;
                    rc = msvc_resolve_var_scope(
                        tree->base_tokens->tokens, tree->base_tokens->size,
                        fn_ranges, num_fns, dk, vt, &d_sc);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (d_sc.found_scope) {
                      for (tv = 0; tv < num_tainted_vars; tv++) {
                        if (tainted_vars[tv].is_ptr_slot ==
                                (dstars == 1 ? 1 : 0) &&
                            tainted_vars[tv].fn_id == d_sc.fn_id &&
                            tainted_vars[tv].blk_start == d_sc.blk_start &&
                            strlen(tainted_vars[tv].name) == vt->length &&
                            memcmp(tainted_vars[tv].name, vt->start,
                                   vt->length) == 0) {
                          d_match[n_decls] = 1;
                          match_cnt++;
                          break;
                        }
                      }
                    }
                  }
                  n_decls++;
                }
                cur_ds = sk + 1;
                if (skk == CDD_TOKEN_SEMICOLON) {
                  semi_idx = sk;
                  break;
                }
              }
            }

            if (match_cnt > 0 && semi_idx > 0) {
              needs_stdint = 1;
              if (match_cnt == n_decls) {
                rc = msvc_replace_token_span(tree, sp_s, sp_e,
                                             is_u_d ? "uintptr_t" : "intptr_t");
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                i = sp_e;
              } else {
                /* Split mixed tainted/untainted declarators into distinct
                   C89 declarations (`long a = 1; intptr_t b = ...;`) */
                char pfx_b[96];
                char orig_ty[64];
                char split_b[1024];
                size_t spos = 0;
                size_t dm;
                size_t pfx_s = stmt_head_s;
                rc = msvc_slice_tokens(tree->base_tokens->tokens, pfx_s, sp_s,
                                       pfx_b, sizeof(pfx_b));
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = msvc_slice_tokens(tree->base_tokens->tokens, sp_s,
                                       sp_e + 1, orig_ty, sizeof(orig_ty));
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                for (dm = 0; dm < n_decls; dm++) {
                  char decl_part[256];
                  const char *ty_s = d_match[dm]
                                         ? (is_u_d ? "uintptr_t" : "intptr_t")
                                         : orig_ty;
                  rc = msvc_slice_tokens(tree->base_tokens->tokens, d_s[dm],
                                         d_e[dm], decl_part, sizeof(decl_part));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  spos += (size_t)CDD_SNPRINTF(
                      split_b + spos, sizeof(split_b) - spos, "%s%s%s%s %s;",
                      dm > 0 ? " " : "", pfx_b, pfx_b[0] ? " " : "", ty_s,
                      decl_part);
                }
                rc = msvc_replace_token_span(tree, pfx_s, semi_idx, split_b);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                stmt_head_s = semi_idx + 1;
                i = semi_idx;
              }
            }
          }
        }
      }
    }

    rc = msvc_widen_c4319_c4312_c4334(tree, fn_ranges, num_fns, sem_env,
                                      &needs_stdint);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Lower GCC self-initialization `T *pw = pw;` / `int x = x;` to `= 0`
     so MSVC `/W4 /WX` never triggers C4700 uninitialized-read errors. */
  if (do_sdk_hygiene) {
    int sb_d = 0;
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *st = &tree->base_tokens->tokens[i];
      if (st->kind == CDD_TOKEN_LBRACE) {
        sb_d++;
      } else if (st->kind == CDD_TOKEN_RBRACE && sb_d > 0) {
        sb_d--;
      } else if (sb_d > 0 && i + 3 < tree->base_tokens->size &&
                 st->kind == CDD_TOKEN_IDENTIFIER && st->length > 0 &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
                 tree->base_tokens->tokens[i + 2].kind ==
                     CDD_TOKEN_IDENTIFIER &&
                 tree->base_tokens->tokens[i + 2].length == st->length &&
                 memcmp(tree->base_tokens->tokens[i + 2].start, st->start,
                        st->length) == 0 &&
                 (tree->base_tokens->tokens[i + 3].kind ==
                      CDD_TOKEN_SEMICOLON ||
                  tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_COMMA)) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[i - 1];
        if (pt->kind == CDD_TOKEN_STAR || pt->kind == CDD_TOKEN_IDENTIFIER ||
            pt->kind == CDD_TOKEN_COMMA || pt->kind == CDD_TOKEN_KEYWORD_INT) {
          int is_agg = (pt->kind == CDD_TOKEN_IDENTIFIER &&
                        (tree->base_tokens->tokens[i - 2].kind ==
                             CDD_TOKEN_KEYWORD_STRUCT ||
                         (tree->base_tokens->tokens[i - 2].length == 5 &&
                          memcmp(tree->base_tokens->tokens[i - 2].start,
                                 "union", 5) == 0)));
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                       is_agg ? CDD_TOKEN_OTHER
                                              : CDD_TOKEN_NUMBER,
                                       is_agg ? "{0}" : "0", is_agg ? 3 : 1);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    rc = msvc_zero_init_read_before_init_structs(tree, sem_env);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_wrap_atomic_mem_api_args(tree, sem_env);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_normalize_incomplete_array_ptr_params(tree);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_append_unreachable_after_assert_zero(tree, fn_ranges, num_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (with_awm) {
      rc = msvc_hoist_assert_side_effects(tree);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = msvc_rewrite_posix_stat_fn_ptrs(tree, sem_env);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = msvc_fix_c4273_dll_linkage(tree, fn_ranges, num_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_sanitize_msvc_preproc_c4067_c5106(tree);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (do_sdk_hygiene || do_llp64) {
    rc = msvc_run_w4_clean_passes(tree, config, do_llp64, sem_env, fn_ranges,
                                  num_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (needs_stdint || needs_bsd_tm || needs_tv_timep || needs_fmt64) {
    const char *ps = NULL;
    size_t hcap = tree->base_tokens->tokens[0].length + 2800;
    void *raw_hdr = NULL;
    char *hdr_b = NULL;
    size_t hpos = 0;
    rc = gnu_malloc(hcap, &raw_hdr);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    hdr_b = (char *)raw_hdr;
    if (needs_stdint) {
      hpos += (size_t)CDD_SNPRINTF(hdr_b + hpos, hcap - hpos,
                                   "#include <stdint.h>\n");
    }
    if (needs_fmt64) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#ifndef __AWM_FMT64_DEFINED\n#define __AWM_FMT64_DEFINED\n"
          "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
          "typedef __int64 __awm_i64_t;\n"
          "typedef unsigned __int64 __awm_u64_t;\n"
          "#define __AWM_PRId64 \"I64d\"\n#define __AWM_PRIi64 \"I64i\"\n"
          "#define __AWM_PRIu64 \"I64u\"\n#define __AWM_PRIx64 \"I64x\"\n"
          "#define __AWM_PRIX64 \"I64X\"\n");
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#elif defined(__GNUC__)\n"
          "__extension__ typedef long long __awm_i64_t;\n"
          "__extension__ typedef unsigned long long __awm_u64_t;\n"
          "#define __AWM_PRId64 \"lld\"\n#define __AWM_PRIi64 \"lli\"\n"
          "#define __AWM_PRIu64 \"llu\"\n#define __AWM_PRIx64 \"llx\"\n"
          "#define __AWM_PRIX64 \"llX\"\n#else\n"
          "typedef long long __awm_i64_t;\n"
          "typedef unsigned long long __awm_u64_t;\n");
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#define __AWM_PRId64 \"lld\"\n#define __AWM_PRIi64 \"lli\"\n"
          "#define __AWM_PRIu64 \"llu\"\n#define __AWM_PRIx64 \"llx\"\n"
          "#define __AWM_PRIX64 \"llX\"\n#endif\n#endif\n");
    }
    if (needs_iptr_abs) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#ifndef __AWM_IPTR_ABS_DEFINED\n#define __AWM_IPTR_ABS_DEFINED\n"
          "static __inline intptr_t __awm_iptr_abs(intptr_t v) { "
          "return v < 0 ? -v : v; }\n#endif\n");
    }
    if (needs_tv_timep) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#include <time.h>\n#ifndef __AWM_TV_TIMEP_DEFINED\n"
          "#define __AWM_TV_TIMEP_DEFINED\n"
          "static __inline const time_t *__awm_tv_timep(long long s) {\n"
          "#if defined(_MSC_VER)\n  static __declspec(thread) time_t t;\n"
          "#else\n  static time_t t;\n#endif\n  t = (time_t)s; return &t;\n"
          "}\n#endif\n");
    }
    if (needs_bsd_tm) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "#include <time.h>\n#ifndef __AWM_BSD_TM_DEFINED\n"
          "#define __AWM_BSD_TM_DEFINED\n"
          "static __inline long __awm_bsd_tm_gmtoff(const struct tm *tp) {\n"
          "#if defined(_MSC_VER)\n  long tz = 0; _get_timezone(&tz); "
          "return -tz + ((tp && tp->tm_isdst > 0) ? 3600L : 0L);\n"
          "#elif defined(__WATCOMC__)\n  (void)tp; return -(long)timezone;\n"
          "#else\n  return tp ? (long)tp->tm_gmtoff : 0L;\n#endif\n}\n");
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, hcap - hpos,
          "static __inline const char *__awm_bsd_tm_zone(const struct tm *tp) "
          "{\n#if defined(_MSC_VER)\n  return _tzname[(tp && tp->tm_isdst > 0) "
          "? 1 : 0];\n#elif defined(__WATCOMC__)\n  return tzname[(tp && "
          "tp->tm_isdst > 0) ? 1 : 0];\n#else\n  return tp ? tp->tm_zone : "
          "\"UTC\";\n#endif\n}\n#endif\n");
    }
    CDD_SNPRINTF(hdr_b + hpos, hcap - hpos, "%.*s",
                 (int)tree->base_tokens->tokens[0].length,
                 (const char *)tree->base_tokens->tokens[0].start);
    rc = cdd_pool_string_safe(tree, hdr_b, &ps);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(hdr_b);
      goto cleanup;
    }
    C_CDD_FREE(hdr_b);
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[0],
                                 tree->base_tokens->tokens[0].kind, ps,
                                 strlen(ps));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

inject_gnu_strs:;
  rc = msvc_inject_gnu_string_helpers(tree, with_awm);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  C_CDD_FREE(fn_td_names);
  C_CDD_FREE(tt_fields);
  C_CDD_FREE(arr_or_ptr_fields);
  C_CDD_FREE(fn_ranges);
  C_CDD_FREE(tainted_vars);
  C_CDD_FREE(tainted_flds);
  C_CDD_FREE(static_ptr_params);
  if (sem_env) {
    return cdd_c_keep_err(rc, cdd_cst_scope_env_free(sem_env));
  }
  return rc;
}

/**
 * @brief Checks if preprocessor directive text `s` already mentions a Windows
 * or OpenWatcom platform macro (`_WIN32`, `_MSC_VER`, `__WATCOMC__`).
 *
 * @param[in] s Null-terminated directive text.
 * @param[out] out_has Receives 1 if Windows/Watcom guard is present, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_has_win_dos_guard(const char *s, int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = (strstr(s, "_WIN32") != NULL || strstr(s, "_MSC_VER") != NULL ||
              strstr(s, "__WATCOMC__") != NULL)
                 ? 1
                 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if preprocessor directive text `s` tests positively for
 * `__linux__` or `__GNUC__`.
 *
 * @param[in] s Null-terminated directive text.
 * @param[out] out_has Receives 1 if positive Linux/GNUC guard is present, else
 * 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_has_linux_gnuc_guard(const char *s, int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = ((strstr(s, "__linux__") != NULL &&
               strstr(s, "!defined(__linux__)") == NULL) ||
              (strstr(s, "__GNUC__") != NULL &&
               strstr(s, "!defined(__GNUC__)") == NULL))
                 ? 1
                 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if identifier token `nm_tok` matches the configured DLL data
 * symbol filter (`config->dll_data_symbols`, or all non-CRT data symbols when
 * `config->num_dll_data_symbols == 0`).
 *
 * @param[in] nm_tok Candidate identifier token.
 * @param[in] config Active transformation configuration.
 * @param[out] out_match Set to 1 if `nm_tok` should be annotated, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
msvc_dll_sym_matches(const cdd_token_t *nm_tok,
                     const cdd_transform_config_t *config, int *out_match) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (config->num_dll_data_symbols == 0) {
    *out_match = 1;
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < config->num_dll_data_symbols; k++) {
    const char *s = config->dll_data_symbols[k];
    size_t sl = strlen(s);
    if (nm_tok->length == sl && memcmp(nm_tok->start, s, sl) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies a single `extern` declarator token slice `toks[ds..de)` as
 * either a global data variable (`*out_is_data = 1`, setting `*out_nm_tok`) or
 * a function prototype / empty declarator (`*out_is_data = 0`).
 *
 * @param[in] toks Base token array.
 * @param[in] ds Inclusive start index of declarator.
 * @param[in] de Exclusive end index of declarator.
 * @param[out] out_is_data Set to 1 for global data declarations, 0 for
 * functions.
 * @param[out] out_nm_tok Receives declared identifier token when
 * `*out_is_data == 1`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_dll_data_declarator(
    const cdd_token_t *toks, size_t ds, size_t de, int *out_is_data,
    const cdd_token_t **out_nm_tok) {
  size_t p = ds;
  cdd_c_error_t rc;

  *out_is_data = 0;
  *out_nm_tok = NULL;
  while (p < de) {
    int is_cvr = 0;
    if (toks[p].length == 0 || toks[p].kind == CDD_TOKEN_STAR) {
      p++;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[p], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      p++;
      continue;
    }
    break;
  }
  if (p >= de)
    return CDD_C_SUCCESS;

  if (toks[p].kind == CDD_TOKEN_IDENTIFIER) {
    size_t nk = 0;
    rc = c_low_next_nz(toks, p + 1, de, &nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nk < de && toks[nk].kind == CDD_TOKEN_LPAREN)
      return CDD_C_SUCCESS;
    *out_is_data = 1;
    *out_nm_tok = &toks[p];
    return CDD_C_SUCCESS;
  }

  if (toks[p].kind == CDD_TOKEN_LPAREN) {
    size_t rp = p + 1;
    int pd = 1;
    int has_inner_star = 0;
    int found_id = 0;
    size_t inner_id = 0;
    size_t in_nk = 0;
    size_t after_rp = 0;

    while (rp < de) {
      if (toks[rp].kind == CDD_TOKEN_LPAREN) {
        pd++;
      } else if (toks[rp].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0)
          break;
      } else if (pd == 1 && !found_id) {
        if (toks[rp].kind == CDD_TOKEN_STAR) {
          has_inner_star = 1;
        } else if (toks[rp].kind == CDD_TOKEN_IDENTIFIER) {
          int is_cvr = 0;
          rc = c_low_is_cvr_qual_tok(&toks[rp], &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cvr) {
            found_id = 1;
            inner_id = rp;
          }
        }
      }
      rp++;
    }
    if (pd != 0 || !found_id)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, inner_id + 1, rp, &in_nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (in_nk < rp && toks[in_nk].kind == CDD_TOKEN_LPAREN)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, rp + 1, de, &after_rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!has_inner_star && after_rp < de &&
        toks[after_rp].kind == CDD_TOKEN_LPAREN) {
      return CDD_C_SUCCESS;
    }
    *out_is_data = 1;
    *out_nm_tok = &toks[inner_id];
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Injects an idempotent PE/COFF `#ifndef <DATA_MACRO> ... #endif`
 * `__declspec(dllexport)` / `__declspec(dllimport)` / `extern` guard block
 * after the header include guard (if any) and replaces leading `extern` on
 * matching global data declarations (splitting multi-declarator `extern` data
 * statements while leaving function prototypes untouched).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_annotate_dll_extern_data(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  const char *macro;
  size_t mlen;
  cdd_token_t *toks;
  size_t n;
  int already_def = 0;
  size_t i;
  struct msvc_pp_bd_t pp;
  int ext_c_bd = 0;
  int pend_ext_c = 0;
  int pd = 0;
  cdd_c_error_t rc;

  if (!config || !config->dll_export_macro ||
      config->dll_export_macro[0] == '\0' || !tree->base_tokens) {
    return CDD_C_SUCCESS;
  }

  macro = config->dll_export_macro;
  mlen = strlen(macro);
  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;

  for (i = 0; i < n; i++) {
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE ||
        toks[i].kind == CDD_TOKEN_PREPROC_IFNDEF) {
      int has_m = 0;
      rc = msvc_tok_contains_str(&toks[i], macro, &has_m);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_m) {
        already_def = 1;
        break;
      }
    }
  }

  /* 1. Replace/split top-level `extern` global data declarations first so
        token indices and header-guard `toks[f0]`/`toks[f1]` slices remain
        clean before guard injection */
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_LBRACE && pend_ext_c) {
      ext_c_bd++;
      pend_ext_c = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE && ext_c_bd > 0 && pp.bd < ext_c_bd) {
      ext_c_bd--;
      continue;
    }
    if (prev_bd != ext_c_bd)
      continue;
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd == 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "extern", 6) == 0) {
      size_t nk = 0;
      size_t sk;
      int spd = 0;
      int sbd = 0;
      int pend_agg = 0;
      size_t semi_i = 0;
      size_t d_ends[16];
      size_t n_decls = 0;

      rc = c_low_next_nz(toks, i + 1, n, &nk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nk < n && toks[nk].kind == CDD_TOKEN_STRING) {
        size_t after_str = 0;
        rc = c_low_next_nz(toks, nk + 1, n, &after_str);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (after_str < n && toks[after_str].kind == CDD_TOKEN_LBRACE)
          pend_ext_c = 1;
        i = nk;
        continue;
      }

      for (sk = nk; sk < n; sk++) {
        enum cdd_token_kind_t kk = toks[sk].kind;
        if (toks[sk].length == 0)
          continue;
        if (sbd == 0 && spd == 0 &&
            (kk == CDD_TOKEN_KEYWORD_STRUCT ||
             (toks[sk].length == 5 &&
              memcmp(toks[sk].start, "union", 5) == 0) ||
             (toks[sk].length == 4 &&
              memcmp(toks[sk].start, "enum", 4) == 0))) {
          pend_agg = 1;
        } else if (kk == CDD_TOKEN_LBRACE) {
          if (sbd == 0 && !pend_agg)
            break;
          sbd++;
          pend_agg = 0;
        } else if (kk == CDD_TOKEN_RBRACE) {
          if (sbd > 0)
            sbd--;
        } else if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
          pend_agg = 0;
          spd++;
        } else if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
          if (spd > 0)
            spd--;
        } else if (sbd == 0 && spd == 0 && kk == CDD_TOKEN_COMMA) {
          pend_agg = 0;
          if (n_decls < 15)
            d_ends[n_decls++] = sk;
        } else if (sbd == 0 && spd == 0 && kk == CDD_TOKEN_SEMICOLON) {
          d_ends[n_decls++] = sk;
          semi_i = sk;
          break;
        } else if (kk == CDD_TOKEN_STAR || kk == CDD_TOKEN_ASSIGN) {
          pend_agg = 0;
        }
      }

      if (semi_i > nk) {
        size_t base_end = nk;
        size_t decl0_s = d_ends[0];
        int b_bd = 0;
        size_t bk;
        int d_match[16];
        size_t match_cnt = 0;
        int any_non_data = 0;
        size_t dm;

        for (bk = nk; bk < d_ends[0]; bk++) {
          if (toks[bk].length == 0)
            continue;
          if (toks[bk].kind == CDD_TOKEN_LBRACE) {
            b_bd++;
            base_end = bk + 1;
          } else if (toks[bk].kind == CDD_TOKEN_RBRACE && b_bd > 0) {
            b_bd--;
            base_end = bk + 1;
          } else if (b_bd == 0) {
            if ((toks[bk].length == 10 &&
                 memcmp(toks[bk].start, "__declspec", 10) == 0) ||
                (toks[bk].length == 13 &&
                 memcmp(toks[bk].start, "__attribute__", 13) == 0)) {
              size_t ap = bk + 1;
              int apd = 0;
              while (ap < d_ends[0]) {
                if (toks[ap].kind == CDD_TOKEN_LPAREN)
                  apd++;
                else if (toks[ap].kind == CDD_TOKEN_RPAREN) {
                  apd--;
                  if (apd == 0) {
                    bk = ap;
                    base_end = ap + 1;
                    break;
                  }
                }
                ap++;
              }
            } else if (toks[bk].kind == CDD_TOKEN_STAR) {
              decl0_s = bk;
              break;
            } else if (toks[bk].kind == CDD_TOKEN_LPAREN) {
              size_t pk0 = 0;
              rc = c_low_prev_nz(toks, bk, &pk0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (pk0 > nk && toks[pk0 - 1].kind == CDD_TOKEN_IDENTIFIER)
                decl0_s = pk0 - 1;
              else
                decl0_s = bk;
              break;
            }
          }
        }
        if (decl0_s == d_ends[0]) {
          size_t tail_s = d_ends[0];
          size_t pk_id = 0;
          for (bk = base_end; bk < d_ends[0]; bk++) {
            if (toks[bk].kind == CDD_TOKEN_LBRACKET ||
                toks[bk].kind == CDD_TOKEN_ASSIGN) {
              tail_s = bk;
              break;
            }
          }
          rc = c_low_prev_nz(toks, tail_s, &pk_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pk_id > nk)
            decl0_s = pk_id - 1;
        }

        for (dm = 0; dm < n_decls; dm++) {
          size_t ds = (dm == 0) ? decl0_s : (d_ends[dm - 1] + 1);
          size_t de = d_ends[dm];
          int is_data = 0;
          const cdd_token_t *nm_tok = NULL;
          d_match[dm] = 0;
          rc = msvc_parse_dll_data_declarator(toks, ds, de, &is_data, &nm_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_data) {
            any_non_data = 1;
          } else {
            int m_ok = 0;
            rc = msvc_dll_sym_matches(nm_tok, config, &m_ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (m_ok) {
              d_match[dm] = 1;
              match_cnt++;
            }
          }
        }

        if (match_cnt > 0 && !any_non_data && decl0_s > nk) {
          if (n_decls == 1) {
            const char *pm = NULL;
            rc = cdd_pool_string_safe(tree, macro, &pm);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pm,
                                         mlen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            char *base_ty = NULL;
            struct c_low_strbuf_t dsb;
            rc = c_low_slice_text_dup(toks, nk, decl0_s, &base_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
            memset(&dsb, 0, sizeof(dsb));
            for (dm = 0; dm < n_decls; dm++) {
              size_t ds = (dm == 0) ? decl0_s : (d_ends[dm - 1] + 1);
              size_t de = d_ends[dm];
              char *dpart = NULL;
              rc = c_low_slice_text_dup(toks, ds, de, &dpart);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
              rc = c_low_sb_append_n(&dsb, 6, dm > 0 ? "\n" : "",
                                     d_match[dm] ? macro : "extern", " ",
                                     base_ty, " ", dpart);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(dpart);
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
              C_CDD_FREE(dpart);
              rc = c_low_sb_append(&dsb, ";");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
            }
            C_CDD_FREE(base_ty);
            rc = msvc_replace_token_span(tree, i, semi_i, dsb.data);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
            }
            rc = c_low_sb_free(&dsb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        i = semi_i;
      }
    }
  }

  /* 2. Inject idempotent `#ifndef <DATA_MACRO> ... #endif` PE/COFF guard block
        after the header include guard (or at top of TU if unguarded) */
  if (!already_def) {
    size_t f0 = 0;
    rc = c_low_next_nz(toks, 0, n, &f0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f0 < n) {
      char def_eg[128];
      const char *eg =
          (config->dll_exports_guard && config->dll_exports_guard[0] != '\0')
              ? config->dll_exports_guard
              : NULL;
      const char *sg =
          (config->dll_static_guard && config->dll_static_guard[0] != '\0')
              ? config->dll_static_guard
              : NULL;
      size_t anchor_i = f0;
      int inject_after = 0;
      struct c_low_strbuf_t gsb;
      const char *pooled = NULL;
      size_t olen;

      if (!eg) {
        CDD_SNPRINTF(def_eg, sizeof(def_eg), "%s_EXPORTS", macro);
        eg = def_eg;
      }

      if (toks[f0].kind == CDD_TOKEN_PREPROC_PRAGMA) {
        int has_once = 0;
        rc = msvc_tok_contains_str(&toks[f0], "once", &has_once);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_once) {
          anchor_i = f0;
          inject_after = 1;
        }
      } else if (toks[f0].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                 toks[f0].kind == CDD_TOKEN_PREPROC_IFDEF) {
        size_t f1 = 0;
        rc = c_low_next_nz(toks, f0 + 1, n, &f1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (f1 < n && toks[f1].kind == CDD_TOKEN_PREPROC_DEFINE) {
          const char *ds = (const char *)toks[f1].start;
          size_t dp = 0;
          size_t ns = 0;
          size_t ne;
          rc = c_low_skip_hspace(ds, 1, toks[f1].length, &dp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_skip_hspace(ds, dp + 6, toks[f1].length, &ns);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ne = ns;
          while (ne < toks[f1].length && C_LOW_IS_ID_CHAR(ds[ne]))
            ne++;
          if (ne > ns && ne - ns < 96) {
            char gnm[96];
            int match_g = 0;
            memcpy(gnm, ds + ns, ne - ns);
            gnm[ne - ns] = '\0';
            rc = msvc_tok_contains_str(&toks[f0], gnm, &match_g);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (match_g) {
              anchor_i = f1;
              inject_after = 1;
            }
          }
        }
      }

      memset(&gsb, 0, sizeof(gsb));
      if (inject_after) {
        rc = c_low_sb_append_len(&gsb, (const char *)toks[anchor_i].start,
                                 toks[anchor_i].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
        rc = c_low_sb_append(&gsb, "\n");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
      }
      rc = c_low_sb_append_n(&gsb, 3, "#ifndef ", macro, "\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_append_n(
          &gsb, 3,
          sg ? "#if (defined(_WIN32) || defined(__CYGWIN__)) && !defined("
             : "#if defined(_WIN32) || defined(__CYGWIN__)",
          sg ? sg : "", sg ? ")\n" : "\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_append_n(&gsb, 9, "#ifdef ", eg, "\n#define ", macro,
                             " extern __declspec(dllexport)\n#else\n#define ",
                             macro,
                             " extern __declspec(dllimport)\n#endif\n#else\n"
                             "#define ",
                             macro, " extern\n#endif\n#endif");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      if (!inject_after) {
        rc = c_low_sb_append(&gsb, "\n");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
        rc = c_low_sb_append_len(&gsb, (const char *)toks[anchor_i].start,
                                 toks[anchor_i].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
      }
      olen = gsb.len;
      rc = cdd_pool_string_safe(tree, gsb.data, &pooled);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_free(&gsb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &toks[anchor_i], toks[anchor_i].kind,
                                   pooled, olen);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Ports POSIX/GNU specific syntax to MSVC equivalents.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in] config Optional transformation configuration.
 * @return 0 on success, or an error code.
 */
cdd_c_error_t cdd_transform_msvc(cdd_cst_tree_t *tree,
                                 const cdd_transform_config_t *config) {
  cdd_cst_query_result_t res;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int added_compat = (int)(config == NULL) & 0;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  /* 1. Wrap unistd.h and sys/time.h (skipped when --with-auto-win-msvc) */
  if (!config || (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) == 0) {
    rc =
        cdd_cst_find_nodes_by_type(tree->root, CDD_CST_PREPROC_DIRECTIVE, &res);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    for (i = 0; i < res.size; i++) {
      cdd_cst_node_t *dir = res.nodes[i];
      {
        cdd_token_t *tok = dir->children[0].val.token;
        if (tok->kind == CDD_TOKEN_PREPROC_INCLUDE) {
          const char *inc_str = NULL;
          size_t t_i;
          int has_unistd = 0;
          int has_sys_time = 0;

          for (t_i = 0; t_i + 10 <= tok->length; ++t_i) {
            if (memcmp(tok->start + t_i, "<unistd.h>", 10) == 0) {
              has_unistd = 1;
              break;
            }
          }
          for (t_i = 0; t_i + 12 <= tok->length; ++t_i) {
            if (memcmp(tok->start + t_i, "<sys/time.h>", 12) == 0) {
              has_sys_time = 1;
              break;
            }
          }

          if (has_unistd) {
            inc_str = "unistd.h";
          } else if (has_sys_time) {
            inc_str = "sys/time.h";
          }

          if (inc_str) {
            cdd_cst_builder_t bld;
            cdd_cst_node_t *wrap_node =
                (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
            if (!wrap_node) {
              C_CDD_FREE(res.nodes);
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY, rc_free);
            }
            wrap_node->kind = CDD_CST_UNKNOWN;
            rc = cdd_cst_builder_init(&bld, tree, wrap_node);
            if (rc != CDD_C_SUCCESS) {
              cdd_c_error_t rc_f = cdd_cst_node_free(wrap_node);
              C_CDD_FREE(res.nodes);
              return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
            }
            rc = cdd_cst_bld_ifndef(&bld, "_MSC_VER");
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc = cdd_cst_bld_include(&bld, inc_str, 1);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            if (!added_compat) {
              rc = cdd_cst_bld_else(&bld);
              if (rc != CDD_C_SUCCESS) {
                goto wrap_fail;
              }
              rc = cdd_cst_bld_include(&bld, "win_compat_sym.h", 0);
              if (rc != CDD_C_SUCCESS) {
                goto wrap_fail;
              }
              added_compat = 1;
            }
            rc = cdd_cst_bld_endif(&bld);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc = cdd_cst_replace_node(tree, dir, wrap_node);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(dir));
            rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
            continue;

          wrap_fail: {
            cdd_c_error_t rc_f1 = cdd_cst_node_free(wrap_node);
            cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
            C_CDD_FREE(res.nodes);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
          }
          }
        }
      }
    }
    C_CDD_FREE(res.nodes);
  }

  /* 2. Traverse tokens and replace POSIX identifiers directly */
  {
    cdd_token_t *prev = NULL, *prev_prev = NULL;
    int needs_basetsd = 0;
    int needs_expect = 0;
    int has_local_getmode = 0;
    int has_var_hexdump = 0;
    int has_var_s_addr = 0;
    uint32_t tu_macro_posix_mask = 0;
    if (tree->base_tokens) {
      size_t ti;
      int bd = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        const cdd_token_t *bt = &tree->base_tokens->tokens[ti];
        if (bt->kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (bt->kind == CDD_TOKEN_RBRACE)
          bd--;
        else if (bt->kind == CDD_TOKEN_PREPROC_DEFINE) {
          const char *dp = (const char *)bt->start;
          size_t p = 0;
          size_t ns = 0;
          size_t ne;
          int pidx = -1;
          rc = c_low_skip_hspace(dp, 1, bt->length, &p);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          rc = c_low_skip_hspace(dp, p + 6, bt->length, &ns);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          ne = ns;
          while (ne < bt->length && C_LOW_IS_ID_CHAR(dp[ne]))
            ne++;
          rc = msvc_match_raw_posix_sym(dp + ns, ne - ns, &pidx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          if (pidx >= 0)
            tu_macro_posix_mask |= ((uint32_t)1u << (unsigned int)pidx);
        } else if (bt->kind == CDD_TOKEN_IDENTIFIER) {
          if (bd == 0 && bt->length == 7 &&
              memcmp(bt->start, "getmode", 7) == 0 &&
              tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_LPAREN) {
            size_t bk = ti;
            while (bk > 0 &&
                   tree->base_tokens->tokens[bk - 1].kind !=
                       CDD_TOKEN_SEMICOLON &&
                   tree->base_tokens->tokens[bk - 1].kind != CDD_TOKEN_RBRACE) {
              bk--;
              if (tree->base_tokens->tokens[bk].length == 6 &&
                  memcmp(tree->base_tokens->tokens[bk].start, "static", 6) ==
                      0) {
                has_local_getmode = 1;
                break;
              }
            }
          } else if (bd == 0 && bt->length == 7 &&
                     memcmp(bt->start, "hexdump", 7) == 0 &&
                     (tree->base_tokens->tokens[ti + 1].kind ==
                          CDD_TOKEN_ASSIGN ||
                      tree->base_tokens->tokens[ti + 1].kind ==
                          CDD_TOKEN_SEMICOLON)) {
            has_var_hexdump = 1;
          } else if (bt->length == 6 && memcmp(bt->start, "s_addr", 6) == 0 &&
                     ti > 0 &&
                     tree->base_tokens->tokens[ti - 1].kind != CDD_TOKEN_DOT &&
                     tree->base_tokens->tokens[ti - 1].kind !=
                         CDD_TOKEN_ARROW &&
                     (tree->base_tokens->tokens[ti - 1].kind ==
                          CDD_TOKEN_STAR ||
                      tree->base_tokens->tokens[ti - 1].kind ==
                          CDD_TOKEN_IDENTIFIER ||
                      tree->base_tokens->tokens[ti - 1].kind <=
                          CDD_TOKEN_KEYWORD__ACCUM)) {
            has_var_s_addr = 1;
          }
        }
      }
    }
    rc = replace_msvc_identifiers(tree, tree->root, config, has_local_getmode,
                                  has_var_hexdump, has_var_s_addr,
                                  tu_macro_posix_mask, &prev, &prev_prev,
                                  &needs_basetsd, &needs_expect);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }

    if (needs_basetsd || needs_expect) {
      /* Inject dependencies at the top of the translation unit */
      cdd_cst_builder_t bld;
      cdd_cst_node_t *deps_node =
          (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
      if (!deps_node) {
        return cdd_c_keep_err(CDD_C_ERROR_MEMORY, rc_free);
      }
      deps_node->kind = CDD_CST_UNKNOWN;
      rc = cdd_cst_builder_init(&bld, tree, deps_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f = cdd_cst_node_free(deps_node);
        return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
      }
      rc = cdd_cst_bld_ifndef(&bld, "_MSC_VER");
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc = cdd_cst_bld_else(&bld);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      if (needs_basetsd) {
        rc = cdd_cst_bld_include(&bld, "BaseTsd.h", 1);
        if (rc != CDD_C_SUCCESS) {
          goto deps_fail;
        }
      }
      if (needs_expect) {
        rc = cdd_cst_bld_snippet(&bld,
                                 "#define cdd_builtin_expect(exp, c) (exp)\n");
        if (rc != CDD_C_SUCCESS) {
          goto deps_fail;
        }
      }
      rc = cdd_cst_bld_endif(&bld);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc = cdd_cst_insert_child_node_at(tree->root, 0, deps_node);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
      goto after_deps;

    deps_fail: {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(deps_node);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }
    }
  after_deps:;
  }

  /* 2b. Protect `restrict` in macro arguments & lower qualifier `restrict` */
  rc = msvc_port_handle_restrict(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2b-pre. Widen `#if`/`#elif` `__linux__` platform guards whose `#else`
         branch immediately triggers `#error` when `auto-win-msvc` polyfills are
         active (before `msvc_port_extended_passes` prepends `<stdint.h>` onto
         `tokens[0]`). */
  if (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0) {
    struct {
      size_t linux_idx;
      int has_linux;
      int has_win_dos;
    } pp_st[64];
    size_t pp_d = 0;
    size_t ti;
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *ptk = &tree->base_tokens->tokens[ti];
      if (ptk->kind == CDD_TOKEN_PREPROC_IFDEF ||
          ptk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        if (pp_d < 64) {
          char pbuf[512];
          int has_lg = 0;
          size_t clen = ptk->length < 511 ? ptk->length : 511;
          memcpy(pbuf, ptk->start, clen);
          pbuf[clen] = '\0';
          pp_st[pp_d].linux_idx = ti;
          rc = msvc_has_win_dos_guard(pbuf, &pp_st[pp_d].has_win_dos);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          rc = msvc_has_linux_gnuc_guard(pbuf, &has_lg);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          pp_st[pp_d].has_linux = (ptk->kind == CDD_TOKEN_PREPROC_IFDEF &&
                                   !pp_st[pp_d].has_win_dos && has_lg)
                                      ? 1
                                      : 0;
        }
        pp_d++;
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ELIF && pp_d > 0 &&
                 pp_d <= 64) {
        char pbuf[512];
        int has_wd = 0;
        int has_lg = 0;
        size_t clen = ptk->length < 511 ? ptk->length : 511;
        memcpy(pbuf, ptk->start, clen);
        pbuf[clen] = '\0';
        rc = msvc_has_win_dos_guard(pbuf, &has_wd);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        rc = msvc_has_linux_gnuc_guard(pbuf, &has_lg);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        if (has_wd) {
          pp_st[pp_d - 1].has_win_dos = 1;
        } else if (!pp_st[pp_d - 1].has_linux && has_lg) {
          pp_st[pp_d - 1].has_linux = 1;
          pp_st[pp_d - 1].linux_idx = ti;
        }
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ELSE && pp_d > 0 &&
                 pp_d <= 64) {
        if (pp_st[pp_d - 1].has_linux && !pp_st[pp_d - 1].has_win_dos &&
            ti + 1 < tree->base_tokens->size) {
          const cdd_token_t *ntk = &tree->base_tokens->tokens[ti + 1];
          if (ntk->kind == CDD_TOKEN_OTHER && ntk->start[0] == '#' &&
              ntk->length >= 6) {
            size_t ep = 1;
            while (ep < ntk->length &&
                   (ntk->start[ep] == ' ' || ntk->start[ep] == '\t'))
              ep++;
            if (ep + 5 <= ntk->length &&
                memcmp(ntk->start + ep, "error", 5) == 0 &&
                (ep + 5 == ntk->length ||
                 (!isalnum((unsigned char)ntk->start[ep + 5]) &&
                  ntk->start[ep + 5] != '_'))) {
              cdd_token_t *ltk =
                  &tree->base_tokens->tokens[pp_st[pp_d - 1].linux_idx];
              if (ltk->length < 400) {
                char lbuf[640];
                char nbuf[768];
                const char *pooled_pp = NULL;
                size_t llen = ltk->length;
                size_t kw_p = 1;
                while (ltk->start[llen - 1] == ' ' ||
                       ltk->start[llen - 1] == '\t' ||
                       ltk->start[llen - 1] == '\r')
                  llen--;
                memcpy(lbuf, ltk->start, llen);
                lbuf[llen] = '\0';
                while (lbuf[kw_p] == ' ' || lbuf[kw_p] == '\t')
                  kw_p++;
                if (strncmp(lbuf + kw_p, "ifdef", 5) == 0 &&
                    (lbuf[kw_p + 5] == ' ' || lbuf[kw_p + 5] == '\t')) {
                  const char *sym_s = lbuf + kw_p + 5;
                  while (*sym_s == ' ' || *sym_s == '\t')
                    sym_s++;
                  CDD_SNPRINTF(
                      nbuf, sizeof(nbuf),
                      "#if defined(%s) || defined(_WIN32) || defined(_MSC_VER)"
                      " || defined(__WATCOMC__) || defined(__DOS__) || "
                      "defined(__MSDOS__)",
                      sym_s);
                } else {
                  CDD_SNPRINTF(nbuf, sizeof(nbuf),
                               "%s || defined(_WIN32) || defined(_MSC_VER) || "
                               "defined(__WATCOMC__) || defined(__DOS__) || "
                               "defined(__MSDOS__)",
                               lbuf);
                }
                rc = cdd_pool_string_safe(tree, nbuf, &pooled_pp);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, rc_free);
                }
                ltk->start = (const uint8_t *)pooled_pp;
                ltk->length = strlen(pooled_pp);
                pp_st[pp_d - 1].has_win_dos = 1;
              }
            }
          }
        }
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ENDIF && pp_d > 0) {
        pp_d--;
      }
    }
  }

  /* 2c. LLP64 pointer-cast widening, SDK collision hygiene, & BSD shims */
  rc = msvc_port_extended_passes(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2d. Windows PE/COFF DLL extern data import/export CST annotation */
  rc = msvc_annotate_dll_extern_data(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2e. Win32 & DOS caller-frame vfork / in-process fork() wrapper lowering */
  rc = cdd_vfork_lowering_apply(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 3. Multicall applet symbol prefixing & `main(...)` normalization */
  rc = cdd_multicall_apply(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 4. Inject `typedef int __awm_nonempty_tu;` on empty translation units */
  if (config && (config->with_auto_win_msvc ||
                 config->target_profile != CDD_TARGET_PROFILE_DEFAULT)) {
    int has_c_decl = 0;
    for (i = 0; i < tree->root->num_children; i++) {
      if (tree->root->children[i].kind == CDD_CST_CHILD_NODE) {
        cdd_cst_node_t *top = tree->root->children[i].val.node;
        if (top->kind != CDD_CST_PREPROC_DIRECTIVE) {
          size_t k;
          for (k = 0; k < top->num_children; k++) {
            if (top->children[k].kind == CDD_CST_CHILD_NODE) {
              has_c_decl = 1;
              break;
            }
            if (top->children[k].val.token->length > 0) {
              has_c_decl = 1;
              break;
            }
          }
        }
      }
      if (has_c_decl)
        break;
    }
    if (!has_c_decl) {
      cdd_cst_node_t *tu_node = NULL;
      cdd_cst_builder_t bld;
      rc = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &tu_node);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      rc = cdd_cst_builder_init(&bld, tree, tu_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f = cdd_cst_node_free(tu_node);
        return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
      }
      rc = cdd_cst_bld_snippet(&bld, "typedef int __awm_nonempty_tu;\n");
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f1 = cdd_cst_node_free(tu_node);
        cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
      }
      rc = cdd_cst_insert_child_node_at(tree->root, tree->root->num_children,
                                        tu_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f1 = cdd_cst_node_free(tu_node);
        cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
      }
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
    }
  }

  /* 5. Brace unbraced `if`/`else` single-statement branches containing
        block-wrapped Safe CRT calls (`strerror`, etc.) so Safe CRT never emits
        an orphaned `else` (`C2181`). */
  {
    int braced_sc = 0;
    rc = msvc_brace_unbraced_safe_crt_branches(tree, &braced_sc);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    if (braced_sc) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  return rc_free;
}
