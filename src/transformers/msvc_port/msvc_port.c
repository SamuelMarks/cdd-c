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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Replaces POSIX identifiers with MSVC counterparts.
 *
 * @param[in,out] tree The CST tree.
 * @param[in,out] node The current node to process.
 * @param[in] config Optional transformation configuration.
 * @param[in] has_local_getmode Non-zero if TU defines a `static` `getmode`.
 * @param[in] has_var_hexdump Non-zero if TU defines a variable `hexdump`.
 * @param[in] has_var_s_addr Non-zero if TU defines a non-member `s_addr`.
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
    int has_var_hexdump, int has_var_s_addr, cdd_token_t **prev_token,
    cdd_token_t **prev_prev_token, int *needs_basetsd, int *needs_expect) {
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
                (ppk == CDD_TOKEN_IDENTIFIER)) {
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
      rc = replace_msvc_identifiers(tree, node->children[i].val.node, config,
                                    has_local_getmode, has_var_hexdump,
                                    has_var_s_addr, prev_token, prev_prev_token,
                                    needs_basetsd, needs_expect);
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
 * @brief Inclusive token range of a top-level C function definition.
 */
struct msvc_fn_range_t {
  size_t start_tok; /**< Inclusive start token index of function header */
  size_t end_tok;   /**< Inclusive end token index of closing brace */
};

/**
 * @brief Pointer-tainted local, parameter, or file-scope `long` variable entry.
 */
struct msvc_tainted_var_t {
  char name[64];   /**< Variable or parameter identifier */
  size_t fn_id;    /**< 1-based enclosing function ID, or 0 for file scope */
  int is_ptr_slot; /**< 1 for `long *` pointer-slot cursor, 0 for `long` */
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_id = (tok->kind == CDD_TOKEN_IDENTIFIER ||
                (tok->kind >= CDD_TOKEN_KEYWORD_CLASS &&
                 tok->kind <= CDD_TOKEN_KEYWORD_NOEXCEPT))
                   ? 1
                   : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` (`long`) is adjacent to another `long` token
 * (`long long` / `unsigned long long`), which is already 64-bit on LLP64.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Index of `long` token (`idx + 1` guaranteed valid by caller).
 * @param[out] out_is_ll Set to 1 if part of `long long`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_is_long_long_tok(const cdd_token_t *toks, size_t idx,
                                           int *out_is_ll) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ll = ((idx > 0 && toks[idx - 1].length == 4 &&
                 memcmp(toks[idx - 1].start, "long", 4) == 0) ||
                (toks[idx + 1].length == 4 &&
                 memcmp(toks[idx + 1].start, "long", 4) == 0))
                   ? 1
                   : 0;
  return CDD_C_SUCCESS;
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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

/**
 * @brief Records a pointer-tainted variable in `tainted_vars` (deduplicated by
 * `(name, fn_id, is_ptr_slot)`).
 *
 * @param[in,out] tainted_vars Tainted variable table (capacity 24).
 * @param[in,out] io_count Active entry count.
 * @param[in] vt Identifier token of tainted variable.
 * @param[in] fn_id 1-based enclosing function ID (or 0 for file scope).
 * @param[in] is_ptr_slot 1 if `long *` pointer-slot variable, 0 if `long`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
msvc_add_tainted_var(struct msvc_tainted_var_t *tainted_vars, size_t *io_count,
                     const cdd_token_t *vt, size_t fn_id, int is_ptr_slot) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (vt->length >= 64)
    return CDD_C_SUCCESS;
  for (k = 0; k < *io_count; k++) {
    if (tainted_vars[k].fn_id == fn_id &&
        tainted_vars[k].is_ptr_slot == is_ptr_slot &&
        strlen(tainted_vars[k].name) == vt->length &&
        memcmp(tainted_vars[k].name, vt->start, vt->length) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  if (*io_count < 24) {
    memcpy(tainted_vars[*io_count].name, vt->start, vt->length);
    tainted_vars[*io_count].name[vt->length] = '\0';
    tainted_vars[*io_count].fn_id = fn_id;
    tainted_vars[*io_count].is_ptr_slot = is_ptr_slot;
    (*io_count)++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Records a pointer-tainted `struct` or `union` member in
 * `tainted_flds`.
 *
 * @param[in,out] tainted_flds Tainted struct field table (capacity 24).
 * @param[in,out] io_count Active entry count.
 * @param[in] ft Member identifier token.
 * @param[in] is_ptr_slot 1 if `long *` member, 0 if scalar `long` member.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
msvc_add_tainted_fld(struct msvc_tainted_fld_t *tainted_flds, size_t *io_count,
                     const cdd_token_t *ft, int is_ptr_slot) {
  size_t k;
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
  if (*io_count < 24) {
    memcpy(tainted_flds[*io_count].name, ft->start, ft->length);
    tainted_flds[*io_count].name[ft->length] = '\0';
    tainted_flds[*io_count].is_ptr_slot = is_ptr_slot;
    (*io_count)++;
  }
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

  /* 2. Tag declaration `enum IDENT {` / `struct IDENT {` / `union IDENT {` */
  if (toks[idx + 1].kind == CDD_TOKEN_LBRACE) {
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
      if (!*out_first || tk < *out_first)
        *out_first = tk;
      if (!*out_last || tk > *out_last)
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
    if (tok < first_t || tok > last_t)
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
      "dlsym",        "xstrdup",     "strdup",       "_strdup",   "dirname",
      "basename",     "getusername", "getgroupname", "xreadlink", "xreadlinkat",
      "dirtree_path", "xmprintf",    "xmalloc",      "xzalloc",   "malloc",
      "calloc",       "realloc",     "strchr",       "strrchr",   "strstr",
      "getenv"};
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
      "rename",   "open",       "close",      "read",     "write",  "connect",
      "accept",   "bind",       "listen",     "recv",     "send",   "sendto",
      "recvfrom", "setsockopt", "getsockopt", "shutdown", "select", "poll",
      "stat",     "fstat",      "lstat",      "mkdir",    "rmdir",  "unlink",
      "chmod",    "dup",        "dup2",       "fileno",   "isatty", "fdopen",
      "popen",    "pclose",     "fopen",      "fclose",   "fflush"};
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
  while ((toks[k].length == 1 && toks[k].start[0] == '&') ||
         toks[k].kind == CDD_TOKEN_STAR) {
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
 * @brief Checks if token index `cast_lp` lies inside an enclosing `(void
 * *)(..)` pointer-cast expression (`sed.c` `(void *)(((unsigned
 * long)cmd->next)+1)`).
 *
 * @param[in] toks Base token array.
 * @param[in] cast_lp Index of `(` starting `(long)` or `(unsigned long)`.
 * @param[out] out_in_vptr Set to 1 if enclosed by `(void *)(...)`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t msvc_in_void_ptr_cast_ctx(const cdd_token_t *toks,
                                               size_t cast_lp,
                                               int *out_in_vptr) {
  size_t b = cast_lp;
  int pd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_in_vptr = 0;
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
      } else {
        if (b >= 4 && toks[b - 1].kind == CDD_TOKEN_RPAREN &&
            toks[b - 2].kind == CDD_TOKEN_STAR && toks[b - 3].length == 4 &&
            memcmp(toks[b - 3].start, "void", 4) == 0 &&
            toks[b - 4].kind == CDD_TOKEN_LPAREN) {
          *out_in_vptr = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  if (cast_lp >= 4 && toks[cast_lp - 1].kind == CDD_TOKEN_RPAREN &&
      toks[cast_lp - 2].kind == CDD_TOKEN_STAR &&
      toks[cast_lp - 3].length == 4 &&
      memcmp(toks[cast_lp - 3].start, "void", 4) == 0 &&
      toks[cast_lp - 4].kind == CDD_TOKEN_LPAREN) {
    *out_in_vptr = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if argument tokens `toks[as..ae)` evaluate to a 64-bit LLP64
 * pointer-sized integer (`intptr_t`, `uintptr_t`, `ptrdiff_t`, `size_t`,
 * `ssize_t`, or `SSIZE_T`).
 *
 * @param[in] toks Base token array.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[in] fn_id 1-based enclosing function ID.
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
    const cdd_token_t *toks, size_t as, size_t ae, size_t fn_id,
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

  /* 2. Local/parameter/global `long` variable widened to `intptr_t` */
  if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER) {
    size_t tv;
    for (tv = 0; tv < num_tainted_vars; tv++) {
      if (!tainted_vars[tv].is_ptr_slot &&
          (tainted_vars[tv].fn_id == fn_id || tainted_vars[tv].fn_id == 0) &&
          strlen(tainted_vars[tv].name) == toks[as].length &&
          memcmp(tainted_vars[tv].name, toks[as].start, toks[as].length) == 0) {
        *out_is_64 = 1;
        return CDD_C_SUCCESS;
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

  /* 4. Semantic type evaluation (`intptr_t`, `uintptr_t`, `ptrdiff_t`,
        `size_t`, `ssize_t`, `SSIZE_T`) */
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
    static const char *const k_i64_tys[] = {"intptr_t", "uintptr_t",
                                            "ptrdiff_t", "size_t", "SSIZE_T"};
    size_t ti;
    for (ti = 0; ti < 5; ti++) {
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
 * @brief Rewrites `*printf` single-`l` `%...l{d,i,u,x,X}` format specifiers to
 * `%...ll{d,i,u,x,X}` with explicit `(long long)` / `(unsigned long long)`
 * argument casts when the matching argument is 64-bit on LLP64 (`C4477`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fmt_idx Token index of format string literal.
 * @param[in] fn_id 1-based enclosing function ID.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] tt_fields Recorded `GLOBALS(...)` fields.
 * @param[in] num_tt_fields Number of `tt_fields` entries.
 * @param[in] tainted_vars Recorded pointer-tainted variables.
 * @param[in] num_tainted_vars Number of `tainted_vars` entries.
 * @param[in] tainted_flds Recorded pointer-tainted struct fields.
 * @param[in] num_tainted_flds Number of `tainted_flds` entries.
 * @param[out] out_rewrote Set to 1 if any `%...l*` specifier was upgraded.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t msvc_port_rewrite_llp64_printf(
    cdd_cst_tree_t *tree, size_t fmt_idx, size_t fn_id,
    cdd_cst_scope_env_t *sem_env, const struct msvc_tt_field_t *tt_fields,
    size_t num_tt_fields, const struct msvc_tainted_var_t *tainted_vars,
    size_t num_tainted_vars, const struct msvc_tainted_fld_t *tainted_flds,
    size_t num_tainted_flds, int *out_rewrote) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t scan;
  int bpd = 0;
  int is_printf_call = 0;
  size_t arg_s[16];
  size_t arg_e[16];
  size_t n_args = 0;
  size_t k;
  int apd = 0;
  size_t cur_as;
  const char *fsrc;
  size_t flen;
  char nfmt[256];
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

  /* Verify enclosing call callee ends in `"printf"` */
  scan = fmt_idx - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_LPAREN) {
      if (bpd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER &&
            toks[scan - 1].length >= 6 &&
            memcmp(toks[scan - 1].start + toks[scan - 1].length - 6, "printf",
                   6) == 0) {
          is_printf_call = 1;
        }
        break;
      }
      bpd--;
    } else if (sk == CDD_TOKEN_RPAREN) {
      bpd++;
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
              toks, arg_s[cur_m], arg_e[cur_m], fn_id, sem_env, tt_fields,
              num_tt_fields, tainted_vars, num_tainted_vars, tainted_flds,
              num_tainted_flds, &is_64);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_64) {
            char abuf[160];
            char cbuf[208];
            const char *cast_ty = (conv == 'd' || conv == 'i')
                                      ? "long long"
                                      : "unsigned long long";
            nfmt[nw++] = 'l';
            rc = msvc_slice_tokens(toks, arg_s[cur_m], arg_e[cur_m], abuf,
                                   sizeof(abuf));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(cbuf, sizeof(cbuf), "(%s)(%s)", cast_ty, abuf);
            rc = msvc_replace_token_span(tree, arg_s[cur_m], arg_e[cur_m] - 1,
                                         cbuf);
            if (rc != CDD_C_SUCCESS)
              return rc;
            changed = 1;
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
  static const char *const k_sdk_macros[9] = {"ERROR", "DELETE",   "IN",
                                              "OUT",   "OPTIONAL", "LoadString",
                                              "TRUE",  "FALSE",    "PIPE_BUF"};
  static const char *const k_sdk_renames[11] = {
      "WORD", "HFILE", "DWORD", "BOOL", "BOOLEAN", "BYTE",
      "CHAR", "SHORT", "INT",   "LONG", "eof"};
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
  unsigned int guarded_td_mask = 0;
  unsigned int guarded_macro_mask = 0;
  unsigned int tu_defined_macro_mask = 0;
  unsigned int tu_defined_td_mask = 0;
  size_t top_stmt_tok = 0;
  int top_bd = 0;
  int top_pd = 0;
  int in_enum_body = 0;
  int enum_bd = 0;
  int in_decl_stmt = 0;
  char fn_td_names[16][64];
  size_t num_fn_tds = 0;
  struct msvc_tt_field_t tt_fields[32];
  size_t num_tt_fields = 0;
  char arr_or_ptr_fields[32][48];
  size_t num_arr_ptr_fields = 0;
  struct msvc_fn_range_t fn_ranges[64];
  size_t num_fns = 0;
  struct msvc_tainted_var_t tainted_vars[24];
  size_t num_tainted_vars = 0;
  struct msvc_tainted_fld_t tainted_flds[24];
  size_t num_tainted_flds = 0;
  cdd_cst_scope_env_t *sem_env = NULL;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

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
    return CDD_C_SUCCESS;

  if (do_llp64) {
    rc = cdd_cst_build_semantic_info_ex(tree, config->include_dirs,
                                        config->num_include_dirs, &sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;

    /* Index top-level function token spans `[start_tok, end_tok]` so pointer
       taint on locals/parameters never leaks across distinct functions. */
    {
      int fbd = 0;
      int fpd = 0;
      size_t fstmt_s = 0;
      size_t cur_fn_s = 0;
      int saw_lp = 0;
      int in_fn = 0;
      for (i = 0; i < tree->base_tokens->size; i++) {
        enum cdd_token_kind_t fk = tree->base_tokens->tokens[i].kind;
        if (fk >= CDD_TOKEN_PREPROC_INCLUDE && fk <= CDD_TOKEN_PREPROC_PRAGMA) {
          if (fbd == 0 && fpd == 0) {
            fstmt_s = i + 1;
            saw_lp = 0;
          }
        } else if (fk == CDD_TOKEN_LPAREN) {
          if (fbd == 0 && fpd == 0)
            saw_lp = 1;
          fpd++;
        } else if (fk == CDD_TOKEN_RPAREN && fpd > 0) {
          fpd--;
        } else if (fk == CDD_TOKEN_SEMICOLON && fbd == 0 && fpd == 0) {
          fstmt_s = i + 1;
          saw_lp = 0;
        } else if (fk == CDD_TOKEN_LBRACE) {
          fbd++;
          if (fbd == 1 && saw_lp && num_fns < 64) {
            cur_fn_s = fstmt_s;
            in_fn = 1;
          }
        } else if (fk == CDD_TOKEN_RBRACE) {
          fbd--;
          if (fbd == 0) {
            if (in_fn) {
              fn_ranges[num_fns].start_tok = cur_fn_s;
              fn_ranges[num_fns].end_tok = i;
              num_fns++;
              in_fn = 0;
            }
            fstmt_s = i + 1;
            saw_lp = 0;
          }
        }
      }
    }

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
        if (ptk->kind == CDD_TOKEN_PREPROC_DEFINE && ptk->length > 24) {
          const char *dp = (const char *)ptk->start;
          char *hit_u = NULL;
          char dbuf[1536];
          if (ptk->length < sizeof(dbuf) - 16) {
            memcpy(dbuf, dp, ptk->length);
            dbuf[ptk->length] = '\0';
            hit_u = strstr(dbuf, "(void *)(unsigned long)");
            if (hit_u != NULL) {
              char rbuf[1560];
              size_t pre_l = (size_t)(hit_u - dbuf);
              const char *pooled_d = NULL;
              needs_stdint = 1;
              CDD_SNPRINTF(rbuf, sizeof(rbuf), "%.*s(void *)(uintptr_t)%s",
                           (int)pre_l, dbuf, hit_u + 23);
              rc = cdd_pool_string_safe(tree, rbuf, &pooled_d);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = replace_token_with_text(tree, ptk, ptk->kind, pooled_d,
                                           strlen(pooled_d));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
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
                      nm_t->length < sizeof(tt_fields[0].name) &&
                      num_tt_fields < 32) {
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
            last_fld_id = ptk;
          } else if (ptk->kind == CDD_TOKEN_COMMA ||
                     ptk->kind == CDD_TOKEN_SEMICOLON) {
            if (fld_has_ptr_or_arr && last_fld_id != NULL &&
                last_fld_id->length < 48 && num_arr_ptr_fields < 32) {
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
            rc = msvc_is_long_long_tok(tree->base_tokens->tokens, i, &is_ll_f);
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
                rc = msvc_add_tainted_fld(tainted_flds, &num_tainted_flds,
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
          for (mi = 0; mi < 9; mi++) {
            size_t ml = strlen(k_sdk_macros[mi]);
            if (id_l == ml && memcmp(dp + id_s, k_sdk_macros[mi], ml) == 0) {
              tu_defined_macro_mask |= (1u << mi);
              if ((guarded_macro_mask & (1u << mi)) == 0) {
                char pbuf[1536];
                const char *pp = NULL;
                if (t->length < sizeof(pbuf) - 32) {
                  guarded_macro_mask |= (1u << mi);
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
          for (mi = 0; mi < 11; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (id_l == rl && memcmp(dp + id_s, k_sdk_renames[mi], rl) == 0) {
              tu_defined_td_mask |= (1u << mi);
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
          if (with_awm) {
            for (mi = 0; mi < 9; mi++) {
              size_t ml = strlen(k_sdk_macros[mi]);
              if (mi >= 6 && !(in_enum_body && top_bd == enum_bd + 1))
                continue;
              if ((guarded_macro_mask & (1u << mi)) == 0 && t->length == ml &&
                  memcmp(t->start, k_sdk_macros[mi], ml) == 0) {
                int is_decl = 0;
                rc = msvc_is_user_c_decl(tree->base_tokens->tokens,
                                         tree->base_tokens->size, i,
                                         in_enum_body, enum_bd, top_bd, top_pd,
                                         in_decl_stmt, &is_decl);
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
                    guarded_macro_mask |= (1u << mi);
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
          }
          /* `<winnt.h>`/`<windef.h>` typedef & `<io.h>` `eof` collisions on
             non-`typedef` user C declarations (`enum`, variables, functions) */
          for (mi = 0; mi < 11; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (mi == 10 &&
                !(top_pd == 0 &&
                  (top_bd == 0 || (in_enum_body && top_bd == enum_bd + 1))))
              continue;
            if ((guarded_td_mask & (1u << mi)) == 0 &&
                (tu_defined_td_mask & (1u << mi)) == 0 && t->length == rl &&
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
                  guarded_td_mask |= (1u << mi);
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
            tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_LPAREN &&
            num_fn_tds < 16) {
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
          for (ti_s = 0; ti_s < 11; ti_s++) {
            size_t sl = strlen(k_sdk_renames[ti_s]);
            if ((guarded_td_mask & (1u << ti_s)) == 0 &&
                (tu_defined_td_mask & (1u << ti_s)) == 0 &&
                alias_t->length == sl &&
                memcmp(alias_t->start, k_sdk_renames[ti_s], sl) == 0) {
              char tdbuf[512];
              const char *ptd = NULL;
              guarded_td_mask |= (1u << ti_s);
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

    /* 3. LLP64 `sizeof(long) == 8` / `sizeof(unsigned long) == 8` and
          full-expression `(long)/(unsigned long)<ptr_expr>` & `(long *)&<agg>`
          widening */
    if (do_llp64 && t->length == 6 && memcmp(t->start, "sizeof", 6) == 0 &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      if (tree->base_tokens->tokens[i + 2].length == 4 &&
          memcmp(tree->base_tokens->tokens[i + 2].start, "long", 4) == 0 &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN &&
          tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_EQ) {
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                     CDD_TOKEN_IDENTIFIER, "void *", 6);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (i + 5 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 2].length == 8 &&
                 memcmp(tree->base_tokens->tokens[i + 2].start, "unsigned",
                        8) == 0 &&
                 tree->base_tokens->tokens[i + 3].length == 4 &&
                 memcmp(tree->base_tokens->tokens[i + 3].start, "long", 4) ==
                     0 &&
                 tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_RPAREN &&
                 tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_EQ) {
        rc = msvc_replace_token_span(tree, i + 2, i + 3, "void *");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }

    /* `(long *)&<aggregate>` / `(unsigned long *)&<aggregate>` pointer-slot
       cursor initialization (`toybox` `lib/args.c` `long *nextarg = (long
       *)&this;`) */
    if (do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 5 < tree->base_tokens->size) {
      int is_ulp_cast = 0;
      int is_slp_cast = 0;
      size_t rp_p = 0;
      if (tree->base_tokens->tokens[i + 1].length == 4 &&
          memcmp(tree->base_tokens->tokens[i + 1].start, "long", 4) == 0 &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        is_slp_cast = 1;
        rp_p = i + 3;
      } else if (i + 6 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].length == 8 &&
                 memcmp(tree->base_tokens->tokens[i + 1].start, "unsigned",
                        8) == 0 &&
                 tree->base_tokens->tokens[i + 2].length == 4 &&
                 memcmp(tree->base_tokens->tokens[i + 2].start, "long", 4) ==
                     0 &&
                 tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_STAR &&
                 tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_RPAREN) {
        is_ulp_cast = 1;
        rp_p = i + 4;
      }
      if ((is_slp_cast || is_ulp_cast) &&
          tree->base_tokens->tokens[rp_p + 1].length == 1 &&
          tree->base_tokens->tokens[rp_p + 1].start[0] == '&' && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_ASSIGN &&
          tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_IDENTIFIER) {
        size_t fn_id_p = 0;
        needs_stdint = 1;
        rc = msvc_replace_token_span(
            tree, i + 1, rp_p - 1, is_ulp_cast ? "uintptr_t *" : "intptr_t *");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_id_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc =
            msvc_add_tainted_var(tainted_vars, &num_tainted_vars,
                                 &tree->base_tokens->tokens[i - 2], fn_id_p, 1);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        i = rp_p;
        continue;
      }
    }

    if (do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 3 < tree->base_tokens->size) {
      int is_ulong_cast = 0;
      int is_slong_cast = 0;
      size_t rp_c = 0;
      if (tree->base_tokens->tokens[i + 1].length == 4 &&
          memcmp(tree->base_tokens->tokens[i + 1].start, "long", 4) == 0 &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_RPAREN) {
        is_slong_cast = 1;
        rp_c = i + 2;
      } else if (i + 4 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].length == 8 &&
                 memcmp(tree->base_tokens->tokens[i + 1].start, "unsigned",
                        8) == 0 &&
                 tree->base_tokens->tokens[i + 2].length == 4 &&
                 memcmp(tree->base_tokens->tokens[i + 2].start, "long", 4) ==
                     0 &&
                 tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        is_ulong_cast = 1;
        rp_c = i + 3;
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
        }
        if (operand_is_ptr) {
          size_t cur_fn_id = 0;
          needs_stdint = 1;
          rc = msvc_replace_token_span(
              tree, i + 1, rp_c - 1, is_ulong_cast ? "uintptr_t" : "intptr_t");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &cur_fn_id);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          /* Record LHS variable/field/pointer-slot tainted by pointer cast */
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
                if (bpd == 0)
                  break;
                bpd--;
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
                    rc = msvc_add_tainted_fld(tainted_flds, &num_tainted_flds,
                                              vt, has_deref ? 1 : 0);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  } else {
                    rc = msvc_add_tainted_var(tainted_vars, &num_tainted_vars,
                                              vt, cur_fn_id, has_deref ? 1 : 0);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
                }
                break;
              }
              bk--;
            }
          }
          i = rp_c;
          continue;
        }
      }
    }

    /* 4. BSD `.sa_len`/`.ss_len`, `->d_namlen`, `.tm_gmtoff`/`.tm_zone`, and
          struct-member POSIX function-pointer macro protection */
    if (do_bsd && (t->kind == CDD_TOKEN_DOT || t->kind == CDD_TOKEN_ARROW) &&
        i > 0) {
      int is_arrow = (t->kind == CDD_TOKEN_ARROW);
      const cdd_token_t *fld = &tree->base_tokens->tokens[i + 1];
      int is_sa_len = 0;
      int is_namlen = (fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 8 &&
                       memcmp(fld->start, "d_namlen", 8) == 0);
      int is_tm_gmtoff =
          (fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 9 &&
           memcmp(fld->start, "tm_gmtoff", 9) == 0);
      int is_tm_zone = (fld->kind == CDD_TOKEN_IDENTIFIER && fld->length == 7 &&
                        memcmp(fld->start, "tm_zone", 7) == 0);
      int is_posix_mem_call = 0;

      rc = msvc_is_bsd_sa_len_field(fld, &is_sa_len);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (with_awm && i + 2 < tree->base_tokens->size &&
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
      size_t fn_id_v = 0;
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
        rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_id_v);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (ve == vs + 1 &&
            tree->base_tokens->tokens[vs].kind == CDD_TOKEN_IDENTIFIER) {
          int addr_taken = 0;
          if (!v_deref && fn_id_v > 0) {
            size_t afs = fn_ranges[fn_id_v - 1].start_tok;
            size_t afe = fn_ranges[fn_id_v - 1].end_tok;
            size_t ak;
            for (ak = afs; ak < afe; ak++) {
              if (tree->base_tokens->tokens[ak].length == 1 &&
                  tree->base_tokens->tokens[ak].start[0] == '&' &&
                  tree->base_tokens->tokens[ak + 1].length ==
                      tree->base_tokens->tokens[vs].length &&
                  memcmp(tree->base_tokens->tokens[ak + 1].start,
                         tree->base_tokens->tokens[vs].start,
                         tree->base_tokens->tokens[vs].length) == 0) {
                addr_taken = 1;
                break;
              }
            }
          }
          if (addr_taken) {
            needs_stdint = 1;
            rc = msvc_replace_token_span(tree, i, i + 3, "(void *)(intptr_t)");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = msvc_add_tainted_var(tainted_vars, &num_tainted_vars,
                                      &tree->base_tokens->tokens[vs], fn_id_v,
                                      v_deref);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        } else if (ve >= vs + 3 &&
                   (tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_ARROW ||
                    tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_DOT) &&
                   tree->base_tokens->tokens[ve - 1].kind ==
                       CDD_TOKEN_IDENTIFIER) {
          rc =
              msvc_add_tainted_fld(tainted_flds, &num_tainted_flds,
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
          rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_id_v);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = msvc_add_tainted_var(tainted_vars, &num_tainted_vars,
                                    &tree->base_tokens->tokens[ck + 1], fn_id_v,
                                    0);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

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
                memcmp(tree->base_tokens->tokens[fk].start, "long", 4) == 0 &&
                tree->base_tokens->tokens[fk + 1].kind == CDD_TOKEN_STAR &&
                tree->base_tokens->tokens[fk + 2].kind ==
                    CDD_TOKEN_IDENTIFIER) {
              const cdd_token_t *fnm = &tree->base_tokens->tokens[fk + 2];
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
          sbd = 1;
          for (fk = lb_idx + 1; fk + 1 < rb_idx; fk++) {
            cdd_token_t *ftk = &tree->base_tokens->tokens[fk];
            if (ftk->kind == CDD_TOKEN_LBRACE) {
              sbd++;
            } else if (ftk->kind == CDD_TOKEN_RBRACE) {
              sbd--;
            } else if (ftk->length == 4 && memcmp(ftk->start, "long", 4) == 0) {
              int is_ll_s = 0;
              rc = msvc_is_long_long_tok(tree->base_tokens->tokens, fk,
                                         &is_ll_s);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!is_ll_s) {
                int want_ptr =
                    (ftk[1].kind == CDD_TOKEN_STAR && fk + 2 < rb_idx &&
                     ftk[2].kind == CDD_TOKEN_IDENTIFIER);
                int want_val = (ftk[1].kind == CDD_TOKEN_IDENTIFIER);
                const cdd_token_t *fnm = want_ptr ? &ftk[2] : &ftk[1];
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
                    rc = msvc_add_tainted_fld(tainted_flds, &num_tainted_flds,
                                              fnm, 0);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
                }
                if (do_widen) {
                  needs_stdint = 1;
                  if (tree->base_tokens->tokens[fk - 1].length == 8 &&
                      memcmp(tree->base_tokens->tokens[fk - 1].start,
                             "unsigned", 8) == 0) {
                    rc = msvc_replace_token_span(tree, fk - 1, fk, "uintptr_t");
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  } else {
                    rc = replace_token_with_text(
                        tree, ftk, CDD_TOKEN_IDENTIFIER, "intptr_t", 8);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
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
       `size_t` -> `%...ll*`, `sscanf` `%lu` -> `%zu`, `TT.<long>` `(long)`, and
       `%02x` signed `char` -> `(unsigned char)`) */
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *t = &tree->base_tokens->tokens[i];
      if (t->length < 4 || t->kind != CDD_TOKEN_STRING)
        continue;
      if (memchr(t->start, '%', t->length) != NULL) {
        int rewrote_ll = 0;
        size_t fn_id_f = 0;
        rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &fn_id_f);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = msvc_port_rewrite_llp64_printf(
            tree, i, fn_id_f, sem_env, tt_fields, num_tt_fields, tainted_vars,
            num_tainted_vars, tainted_flds, num_tainted_flds, &rewrote_ll);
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

    /* Promote `long <tainted_var>` -> `intptr_t`, `long *<tainted_ptr>` ->
       `intptr_t *`, and `unsigned long` -> `uintptr_t` within the tainted
       function scope (never corrupting `long long` or unrelated functions). */
    if (num_tainted_vars > 0) {
      for (i = 0; i + 1 < tree->base_tokens->size; i++) {
        cdd_token_t *lt = &tree->base_tokens->tokens[i];
        if (lt->length == 4 && memcmp(lt->start, "long", 4) == 0) {
          int is_ll_d = 0;
          int decl_ptr_slot = 0;
          size_t vid_idx = i + 1;
          rc = msvc_is_long_long_tok(tree->base_tokens->tokens, i, &is_ll_d);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_ll_d)
            continue;
          if (tree->base_tokens->tokens[vid_idx].kind == CDD_TOKEN_STAR) {
            decl_ptr_slot = 1;
            vid_idx++;
          }
          if (vid_idx + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[vid_idx].kind == CDD_TOKEN_IDENTIFIER &&
              (tree->base_tokens->tokens[vid_idx + 1].kind ==
                   CDD_TOKEN_SEMICOLON ||
               tree->base_tokens->tokens[vid_idx + 1].kind ==
                   CDD_TOKEN_ASSIGN ||
               tree->base_tokens->tokens[vid_idx + 1].kind ==
                   CDD_TOKEN_RPAREN ||
               tree->base_tokens->tokens[vid_idx + 1].kind ==
                   CDD_TOKEN_COMMA)) {
            const cdd_token_t *vt = &tree->base_tokens->tokens[vid_idx];
            size_t decl_fn_id = 0;
            size_t tv;
            int matched_tv = 0;
            rc = msvc_get_fn_id_at(fn_ranges, num_fns, i, &decl_fn_id);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            for (tv = 0; tv < num_tainted_vars; tv++) {
              if (tainted_vars[tv].is_ptr_slot == decl_ptr_slot &&
                  strlen(tainted_vars[tv].name) == vt->length &&
                  memcmp(tainted_vars[tv].name, vt->start, vt->length) == 0) {
                if (decl_fn_id != 0) {
                  if (tainted_vars[tv].fn_id == decl_fn_id) {
                    matched_tv = 1;
                    break;
                  }
                } else {
                  /* File-scope declaration: match if tainted at file scope or
                     inside a function without a shadowing local/param */
                  int shadowed_in_fn = 0;
                  if (tainted_vars[tv].fn_id > 0) {
                    size_t fs = fn_ranges[tainted_vars[tv].fn_id - 1].start_tok;
                    size_t fe = fn_ranges[tainted_vars[tv].fn_id - 1].end_tok;
                    size_t sk;
                    for (sk = fs; sk + 1 <= fe; sk++) {
                      if (tree->base_tokens->tokens[sk].length == vt->length &&
                          memcmp(tree->base_tokens->tokens[sk].start, vt->start,
                                 vt->length) == 0 &&
                          sk > fs &&
                          (tree->base_tokens->tokens[sk - 1].kind ==
                               CDD_TOKEN_STAR ||
                           tree->base_tokens->tokens[sk - 1].kind ==
                               CDD_TOKEN_KEYWORD_INT ||
                           tree->base_tokens->tokens[sk - 1].kind ==
                               CDD_TOKEN_IDENTIFIER)) {
                        shadowed_in_fn = 1;
                        break;
                      }
                    }
                  }
                  if (!shadowed_in_fn) {
                    matched_tv = 1;
                    break;
                  }
                }
              }
            }
            if (matched_tv) {
              needs_stdint = 1;
              if (i > 0 && tree->base_tokens->tokens[i - 1].length == 8 &&
                  memcmp(tree->base_tokens->tokens[i - 1].start, "unsigned",
                         8) == 0) {
                rc = msvc_replace_token_span(tree, i - 1, i, "uintptr_t");
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              } else {
                rc = replace_token_with_text(tree, lt, CDD_TOKEN_IDENTIFIER,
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
  }

  if (needs_stdint || needs_bsd_tm || needs_tv_timep) {
    const char *ps = NULL;
    char hdr_b[1536];
    size_t hpos = 0;
    if (needs_stdint) {
      hpos += (size_t)CDD_SNPRINTF(hdr_b + hpos, sizeof(hdr_b) - hpos,
                                   "#include <stdint.h>\n");
    }
    if (needs_iptr_abs) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, sizeof(hdr_b) - hpos,
          "#ifndef __AWM_IPTR_ABS_DEFINED\n#define __AWM_IPTR_ABS_DEFINED\n"
          "static __inline intptr_t __awm_iptr_abs(intptr_t v) { "
          "return v < 0 ? -v : v; }\n#endif\n");
    }
    if (needs_tv_timep) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, sizeof(hdr_b) - hpos,
          "#include <time.h>\n#ifndef __AWM_TV_TIMEP_DEFINED\n"
          "#define __AWM_TV_TIMEP_DEFINED\n"
          "static __inline const time_t *__awm_tv_timep(long long s) {\n"
          "#if defined(_MSC_VER)\n  static __declspec(thread) time_t t;\n"
          "#else\n  static time_t t;\n#endif\n  t = (time_t)s; return &t;\n"
          "}\n#endif\n");
    }
    if (needs_bsd_tm) {
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, sizeof(hdr_b) - hpos,
          "#include <time.h>\n#ifndef __AWM_BSD_TM_DEFINED\n"
          "#define __AWM_BSD_TM_DEFINED\n"
          "static __inline long __awm_bsd_tm_gmtoff(const struct tm *tp) {\n"
          "#if defined(_MSC_VER)\n  long tz = 0; _get_timezone(&tz); "
          "return -tz + ((tp && tp->tm_isdst > 0) ? 3600L : 0L);\n"
          "#elif defined(__WATCOMC__)\n  (void)tp; return -(long)timezone;\n"
          "#else\n  return tp ? (long)tp->tm_gmtoff : 0L;\n#endif\n}\n");
      hpos += (size_t)CDD_SNPRINTF(
          hdr_b + hpos, sizeof(hdr_b) - hpos,
          "static __inline const char *__awm_bsd_tm_zone(const struct tm *tp) "
          "{\n#if defined(_MSC_VER)\n  return _tzname[(tp && tp->tm_isdst > 0) "
          "? 1 : 0];\n#elif defined(__WATCOMC__)\n  return tzname[(tp && "
          "tp->tm_isdst > 0) ? 1 : 0];\n#else\n  return tp ? tp->tm_zone : "
          "\"UTC\";\n#endif\n}\n#endif\n");
    }
    CDD_SNPRINTF(hdr_b + hpos, sizeof(hdr_b) - hpos, "%.*s",
                 (int)tree->base_tokens->tokens[0].length,
                 (const char *)tree->base_tokens->tokens[0].start);
    rc = cdd_pool_string_safe(tree, hdr_b, &ps);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[0],
                                 tree->base_tokens->tokens[0].kind, ps,
                                 strlen(ps));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

cleanup:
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
            rc_free =
                (cdd_c_error_t)((int)rc_free | (int)cdd_cst_node_free(dir));
            rc_free =
                (cdd_c_error_t)((int)rc_free | (int)cdd_cst_builder_free(&bld));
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
    if (tree->base_tokens) {
      size_t ti;
      int bd = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        const cdd_token_t *bt = &tree->base_tokens->tokens[ti];
        if (bt->kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (bt->kind == CDD_TOKEN_RBRACE)
          bd--;
        else if (bt->kind == CDD_TOKEN_IDENTIFIER) {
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
                                  has_var_hexdump, has_var_s_addr, &prev,
                                  &prev_prev, &needs_basetsd, &needs_expect);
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
      rc_free = (cdd_c_error_t)((int)rc_free | (int)cdd_cst_builder_free(&bld));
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

  /* 3. CST-accurate `--rename-main <symbol>` on file-scope `main(...)` */
  if (config && config->rename_main && config->rename_main[0] != '\0') {
    const char *pooled_rm = NULL;
    rc = cdd_pool_string_safe(tree, config->rename_main, &pooled_rm);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    for (i = 0; i < tree->root->num_children; i++) {
      if (tree->root->children[i].kind == CDD_CST_CHILD_NODE) {
        cdd_cst_node_t *top = tree->root->children[i].val.node;
        if (top->kind == CDD_CST_FUNCTION_DEFINITION ||
            top->kind == CDD_CST_UNKNOWN) {
          size_t k;
          int pd = 0;
          int is_td = 0;
          for (k = 0; k < top->num_children; k++) {
            if (top->children[k].kind == CDD_CST_CHILD_TOKEN) {
              cdd_token_t *tk = top->children[k].val.token;
              if (tk->length == 7 && memcmp(tk->start, "typedef", 7) == 0)
                is_td = 1;
              if (tk->kind == CDD_TOKEN_LPAREN) {
                if (pd == 0 && !is_td && k > 0 &&
                    top->children[k - 1].kind == CDD_CST_CHILD_TOKEN) {
                  cdd_token_t *nt = top->children[k - 1].val.token;
                  if (nt->kind == CDD_TOKEN_IDENTIFIER && nt->length == 4 &&
                      memcmp(nt->start, "main", 4) == 0) {
                    cdd_token_t *rt = NULL;
                    rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                              pooled_rm, &rt);
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(rc, rc_free);
                    }
                    rt->leading_trivia = nt->leading_trivia;
                    rt->trailing_trivia = nt->trailing_trivia;
                    nt->leading_trivia = NULL;
                    nt->trailing_trivia = NULL;
                    rc = cdd_cst_replace_token_child(top, k - 1, rt);
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(rc, rc_free);
                    }
                  }
                }
                pd++;
              } else if (tk->kind == CDD_TOKEN_RPAREN && pd > 0) {
                pd--;
              }
            }
          }
        }
      }
    }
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
      rc_free = (cdd_c_error_t)((int)rc_free | (int)cdd_cst_builder_free(&bld));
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
