/**
 * @file vfork_lowering_analyze.c
 * @brief Local header resolution, parameter arity counting, top-level item
 * scanning, and caller-frame state-variable capture analysis for Win32/DOS
 * `vfork()` and `fork()` wrapper CST lowering (`--with-auto-win-msvc`).
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/vfork_lowering_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `vfork_lowering_analyze.c`. */
#define C_LOW_FILE_SALT 0x41000
#endif

/**
 * @brief Keyword classification entry for `vfork_lowering.c`.
 */
struct vf_kw_entry_t {
  const char *name;   /**< Exact C token text */
  size_t len;         /**< Byte length of `name` */
  unsigned int flags; /**< Bitmask of `VF_KW_*` flags */
};

/** @brief C keyword and declaration-specifier lookup table. */
static const struct vf_kw_entry_t k_vf_kw_table[] = {
    {"typedef", 7u, VF_KW_TYPEDEF},
    {"extern", 6u, VF_KW_EXTERN | VF_KW_MOD},
    {"static", 6u, VF_KW_STATIC | VF_KW_MOD},
    {"STATIC", 6u, VF_KW_STATIC | VF_KW_MOD},
    {"MKINIT", 6u, VF_KW_MOD},
    {"volatile", 8u, VF_KW_MOD},
    {"__volatile__", 12u, VF_KW_MOD},
    {"inline", 6u, VF_KW_MOD},
    {"__inline", 8u, VF_KW_MOD},
    {"__inline__", 10u, VF_KW_MOD},
    {"__forceinline", 13u, VF_KW_MOD},
    {"restrict", 8u, VF_KW_MOD},
    {"__restrict", 10u, VF_KW_MOD},
    {"__restrict__", 12u, VF_KW_MOD},
    {"const", 5u, VF_KW_CONST | VF_KW_MOD},
    {"__const", 7u, VF_KW_CONST | VF_KW_MOD},
    {"__const__", 9u, VF_KW_CONST | VF_KW_MOD},
    {"__attribute__", 13u, VF_KW_ATTR},
    {"__attribute", 11u, VF_KW_ATTR},
    {"__declspec", 10u, VF_KW_ATTR},
    {"struct", 6u, VF_KW_STRUCT_UNION},
    {"union", 5u, VF_KW_STRUCT_UNION},
    {"enum", 4u, VF_KW_ENUM},
    {"void", 4u, VF_KW_VOID},
    {"char", 4u, VF_KW_ARITH},
    {"short", 5u, VF_KW_ARITH},
    {"int", 3u, VF_KW_ARITH},
    {"long", 4u, VF_KW_ARITH},
    {"float", 5u, VF_KW_ARITH},
    {"double", 6u, VF_KW_ARITH},
    {"signed", 6u, VF_KW_ARITH},
    {"unsigned", 8u, VF_KW_ARITH},
    {"_Bool", 5u, VF_KW_ARITH},
    {"bool", 4u, VF_KW_ARITH},
    {"pid_t", 5u, VF_KW_ARITH},
    {"size_t", 6u, VF_KW_ARITH},
    {"ssize_t", 7u, VF_KW_ARITH},
    {"ptrdiff_t", 9u, VF_KW_ARITH},
    {"intptr_t", 8u, VF_KW_ARITH},
    {"uintptr_t", 9u, VF_KW_ARITH},
    {"sig_atomic_t", 12u, VF_KW_ARITH},
    {"posix_sig_atomic_t", 18u, VF_KW_ARITH},
    {"off_t", 5u, VF_KW_ARITH},
    {"mode_t", 6u, VF_KW_ARITH},
    {"uid_t", 5u, VF_KW_ARITH},
    {"gid_t", 5u, VF_KW_ARITH},
    {"time_t", 6u, VF_KW_ARITH},
    {"wchar_t", 7u, VF_KW_ARITH},
    {"if", 2u, VF_KW_CTRL},
    {"else", 4u, VF_KW_CTRL},
    {"for", 3u, VF_KW_CTRL},
    {"while", 5u, VF_KW_CTRL},
    {"do", 2u, VF_KW_CTRL},
    {"switch", 6u, VF_KW_CTRL},
    {"case", 4u, VF_KW_CTRL},
    {"default", 7u, VF_KW_CTRL},
    {"return", 6u, VF_KW_CTRL},
    {"goto", 4u, VF_KW_CTRL},
    {"break", 5u, VF_KW_CTRL},
    {"continue", 8u, VF_KW_CTRL},
    {"sizeof", 6u, VF_KW_CTRL}};

/*
 * @brief Lexicographically compares token `tk` against NUL-terminated `s`.
 */
int vf_tok_cmp(const cdd_token_t *tk, const char *s) {
  size_t n = strlen(s);
  if (tk->length != n) {
    return (tk->length < n) ? -1 : 1;
  }
  return memcmp(tk->start, s, n);
}

/**
 * @brief Lexicographically compares two tokens `a` and `b`.
 *
 * @param[in] a First token.
 * @param[in] b Second token.
 * @return 0 if equal, negative if `a < b`, positive if `a > b`.
 */
static int vf_tok_tok_cmp(const cdd_token_t *a, const cdd_token_t *b) {
  if (a->length != b->length) {
    return (a->length < b->length) ? -1 : 1;
  }
  return memcmp(a->start, b->start, a->length);
}

/*
 * @brief Duplicates `src[0..len)` into a NUL-terminated heap string.
 */
NO_DISCARD cdd_c_error_t(vf_strndup)(const char *src, size_t len,
                                     char **out_str) {
  char *buf;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  buf = (char *)C_CDD_MALLOC(len + 1u);
  if (!buf) {
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(buf, src, len);
  buf[len] = '\0';
  *out_str = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up `VF_KW_*` flags for token `tk`.
 *
 * @param[in] tk Token to classify.
 * @param[out] out_flags Receives matching `VF_KW_*` bitmask.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t vf_tok_kw_flags(const cdd_token_t *tk,
                                                unsigned int *out_flags) {
  size_t i;
  unsigned int fl = 0u;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  for (i = 0u; i < sizeof(k_vf_kw_table) / sizeof(k_vf_kw_table[0]); i++) {
    if (tk->length == k_vf_kw_table[i].len &&
        memcmp(tk->start, k_vf_kw_table[i].name, tk->length) == 0) {
      fl = k_vf_kw_table[i].flags;
      break;
    }
  }
  *out_flags = fl;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `vf_tok_kw_flags`. */
#define vf_tok_kw_flags(tk, out_flags)                                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, vf_tok_kw_flags((tk), (out_flags)))
#endif

/**
 * @brief Checks if `tk` is a user identifier (not in `k_vf_kw_table`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_ok Receives 1 if user identifier, 0 otherwise.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t vf_is_user_ident(const cdd_token_t *tk,
                                                 int *out_ok) {
  int is_id = 0;
  unsigned int fl = 0u;
  cdd_c_error_t rc;
  rc = c_low_is_ident_tok(tk, &is_id);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (!is_id) {
    *out_ok = 0;
    return CDD_C_SUCCESS;
  }
  rc = vf_tok_kw_flags(tk, &fl);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  *out_ok = (fl == 0u) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a lexer token list (named `*_free` for uniform cleanup).
 *
 * @param[in,out] tl Token list to free (or NULL).
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t vf_token_list_free(cdd_token_list_t *tl) {
  return cdd_lexer_free_token_list(tl);
}

/*
 * @brief Frees a dynamic array of `struct vf_fork_wrapper_t`.
 */
NO_DISCARD cdd_c_error_t vf_wrappers_free(struct vf_fork_wrapper_t *arr,
                                          size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(arr[i].name);
  }
  C_CDD_FREE(arr);
  return CDD_C_SUCCESS;
}

/*
 * @brief Frees a dynamic array of `struct vf_state_var_t`.
 */
NO_DISCARD cdd_c_error_t vf_state_vars_free(struct vf_state_var_t *arr,
                                            size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(arr[i].name);
    C_CDD_FREE(arr[i].decl_type);
    C_CDD_FREE(arr[i].arr_suffix);
  }
  C_CDD_FREE(arr);
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a deduplicated `fork()` wrapper descriptor onto `*io_arr`.
 *
 * @param[in,out] io_arr Dynamic wrapper array.
 * @param[in,out] io_cnt Entry count in `*io_arr`.
 * @param[in] name Function name slice.
 * @param[in] name_len Byte length of `name`.
 * @param[in] arity Parameter count.
 * @param[in] defined_in_tu 1 if defined in active TU, 0 if sibling TU.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t vf_add_wrapper(
    struct vf_fork_wrapper_t **io_arr, size_t *io_cnt, const char *name,
    size_t name_len, size_t arity, int defined_in_tu) {
  size_t i;
  char *ndup = NULL;
  struct vf_fork_wrapper_t *narr;
  cdd_c_error_t rc;

  for (i = 0u; i < *io_cnt; i++) {
    if (strlen((*io_arr)[i].name) == name_len &&
        memcmp((*io_arr)[i].name, name, name_len) == 0) {
      if (defined_in_tu) {
        (*io_arr)[i].defined_in_tu = 1;
      }
      return CDD_C_SUCCESS;
    }
  }
  rc = vf_strndup(name, name_len, &ndup);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  narr = (struct vf_fork_wrapper_t *)C_CDD_REALLOC(
      *io_arr, (*io_cnt + 1u) * sizeof(struct vf_fork_wrapper_t));
  if (!narr) {
    C_CDD_FREE(ndup);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_cnt].name = ndup;
  narr[*io_cnt].arity = arity;
  narr[*io_cnt].defined_in_tu = defined_in_tu;
  narr[*io_cnt].called_in_tu = 0;
  *io_arr = narr;
  *io_cnt += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a deduplicated `struct vf_state_var_t` onto `*io_arr`.
 *
 * @param[in,out] io_arr Dynamic state variable array.
 * @param[in,out] io_cnt Entry count in `*io_arr`.
 * @param[in] name Variable identifier.
 * @param[in] decl_type Clean C89 type prefix string.
 * @param[in] arr_suffix Array suffix string (or `""`).
 * @param[in] is_agg_or_arr 1 if struct/union/array.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t vf_add_state_var(
    struct vf_state_var_t **io_arr, size_t *io_cnt, const char *name,
    const char *decl_type, const char *arr_suffix, int is_agg_or_arr) {
  size_t i;
  char *ndup = NULL;
  char *tdup = NULL;
  char *adup = NULL;
  struct vf_state_var_t *narr;
  cdd_c_error_t rc;

  for (i = 0u; i < *io_cnt; i++) {
    if (strcmp((*io_arr)[i].name, name) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  rc = vf_strndup(name, strlen(name), &ndup);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = vf_strndup(decl_type, strlen(decl_type), &tdup);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(ndup);
    return rc;
  }
  rc = vf_strndup(arr_suffix, strlen(arr_suffix), &adup);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(tdup);
    C_CDD_FREE(ndup);
    return rc;
  }
  narr = (struct vf_state_var_t *)C_CDD_REALLOC(
      *io_arr, (*io_cnt + 1u) * sizeof(struct vf_state_var_t));
  if (!narr) {
    C_CDD_FREE(adup);
    C_CDD_FREE(tdup);
    C_CDD_FREE(ndup);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_cnt].name = ndup;
  narr[*io_cnt].decl_type = tdup;
  narr[*io_cnt].arr_suffix = adup;
  narr[*io_cnt].is_agg_or_arr = is_agg_or_arr;
  *io_arr = narr;
  *io_cnt += 1u;
  return CDD_C_SUCCESS;
}

/*
 * @brief Scans a single top-level item starting at `item_s` (`brace_depth ==
 * 0`) to classify function definitions vs file-scope declarations.
 */
NO_DISCARD cdd_c_error_t(vf_scan_top_item)(const cdd_token_t *toks,
                                           size_t ntoks, size_t item_s,
                                           int *out_is_fn, size_t *out_fn_idx,
                                           size_t *out_lp, size_t *out_rp,
                                           size_t *out_lb, size_t *out_end) {
  size_t k = item_s;
  int pd = 0;
  int saw_eq = 0;
  size_t cand_fn = (size_t)-1;
  size_t cand_lp = (size_t)-1;
  size_t cand_rp = (size_t)-1;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_is_fn = 0;
  *out_fn_idx = (size_t)-1;
  *out_lp = (size_t)-1;
  *out_rp = (size_t)-1;
  *out_lb = (size_t)-1;
  *out_end = item_s;

  while (k < ntoks) {
    if (VF_IS_SKIP_TOK(&toks[k])) {
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      if (pd == 0 && !saw_eq) {
        size_t pv;
        rc = c_low_prev_nz(toks, k, &pv);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (pv > item_s) {
          int is_uid = 0;
          rc = vf_is_user_ident(&toks[pv - 1u], &is_uid);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (is_uid) {
            size_t rp;
            rc = c_low_find_matching_delim(toks, k, ntoks, &rp);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            cand_fn = pv - 1u;
            cand_lp = k;
            cand_rp = rp;
            k = rp + 1u;
            continue;
          }
        }
      }
      pd++;
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd -= (pd > 0);
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_ASSIGN) {
      saw_eq = 1;
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_COMMA) {
      saw_eq = 0;
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      size_t rb;
      if (!saw_eq) {
        rc = c_low_lbrace_is_agg(toks, k, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      }
      rc = c_low_find_matching_rbrace(toks, k, ntoks, &rb);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (saw_eq || is_agg) {
        k = rb + 1u;
        continue;
      }
      if (cand_fn == (size_t)-1) {
        *out_end = rb;
        return CDD_C_SUCCESS;
      }
      *out_is_fn = 1;
      *out_fn_idx = cand_fn;
      *out_lp = cand_lp;
      *out_rp = cand_rp;
      *out_lb = k;
      *out_end = rb;
      return CDD_C_SUCCESS;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
      *out_end = k;
      return CDD_C_SUCCESS;
    }
    k++;
  }
  *out_end = ntoks - 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Counts the number of formal parameters in `toks(lp..rp)` (`0` for
 * `()` or `(void)`).
 *
 * @param[in] toks Token array.
 * @param[in] lp Opening `(` token index.
 * @param[in] rp Matching `)` token index.
 * @param[out] out_arity Receives parameter count.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t vf_count_param_arity(const cdd_token_t *toks,
                                                     size_t lp, size_t rp,
                                                     size_t *out_arity) {
  size_t first_t;
  size_t cur = lp + 1u;
  size_t cnt = 0u;
  cdd_c_error_t rc;

  rc = c_low_next_code_tok(toks, lp + 1u, rp, &first_t);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (first_t >= rp) {
    *out_arity = 0u;
    return CDD_C_SUCCESS;
  }
  if (VF_TOK_EQ(&toks[first_t], "void")) {
    size_t after_v;
    rc = c_low_next_code_tok(toks, first_t + 1u, rp, &after_v);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (after_v >= rp) {
      *out_arity = 0u;
      return CDD_C_SUCCESS;
    }
  }
  while (cur < rp) {
    size_t pend = rp;
    rc = c_low_scan_init_item_end(toks, cur, rp, 0, &pend);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    cnt++;
    cur = (pend < rp) ? (pend + 1u) : rp;
  }
  *out_arity = cnt;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans `toks[0..ntoks)` for external `fork()` wrapper definitions that
 * call `fork()` and return its `0` (child) vs `> 0` (parent) PID to callers
 * (such as `forkshell(jp, n, mode)` in `dash/src/jobs.c`).
 *
 * @param[in] toks Token array to inspect.
 * @param[in] ntoks Total token count.
 * @param[in] defined_in_tu 1 if `toks` belongs to the active CST tree.
 * @param[in,out] io_wrappers Dynamic array of discovered fork wrappers.
 * @param[in,out] io_count Number of entries in `*io_wrappers`.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t vf_detect_wrappers_in_tokens(
    const cdd_token_t *toks, size_t ntoks, int defined_in_tu,
    struct vf_fork_wrapper_t **io_wrappers, size_t *io_count) {
  size_t i = 0u;
  cdd_c_error_t rc;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = vf_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &lb,
                          &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (is_fn) {
      int has_static = 0;
      int has_ptr_ret = 0;
      int has_void_ret = 0;
      size_t h;

      for (h = i; h < fn_idx; h++) {
        unsigned int hfl = 0u;
        if (VF_IS_SKIP_TOK(&toks[h])) {
          continue;
        }
        rc = vf_tok_kw_flags(&toks[h], &hfl);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        has_static |= ((hfl & VF_KW_STATIC) != 0u);
        has_void_ret |= ((hfl & VF_KW_VOID) != 0u);
        has_ptr_ret |= (toks[h].kind == CDD_TOKEN_STAR);
      }

      if (!has_ptr_ret && !has_void_ret && (defined_in_tu || !has_static)) {
        const cdd_token_t *pid_var_tk = NULL;
        int returns_fork_directly = 0;
        int returns_pid_var = 0;
        size_t k;

        for (k = lb + 1u; k < end_incl; k++) {
          size_t clp;
          size_t crp;
          size_t pv;
          if (VF_IS_SKIP_TOK(&toks[k])) {
            continue;
          }
          if (!VF_TOK_EQ(&toks[k], "fork")) {
            continue;
          }
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &clp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (toks[clp].kind != CDD_TOKEN_LPAREN) {
            continue;
          }
          rc = c_low_next_code_tok(toks, clp + 1u, end_incl, &crp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (toks[crp].kind != CDD_TOKEN_RPAREN) {
            continue;
          }
          rc = c_low_prev_nz(toks, k, &pv);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (VF_TOK_EQ(&toks[pv - 1u], "return")) {
            returns_fork_directly = 1;
            break;
          }
          if (toks[pv - 1u].kind == CDD_TOKEN_ASSIGN) {
            size_t lhs_i;
            rc = c_low_prev_nz(toks, pv - 1u, &lhs_i);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            pid_var_tk = &toks[lhs_i - 1u];
            break;
          }
        }

        if (pid_var_tk) {
          for (k = lb + 1u; k < end_incl; k++) {
            size_t rv;
            size_t semi;
            if (VF_IS_SKIP_TOK(&toks[k])) {
              continue;
            }
            if (!VF_TOK_EQ(&toks[k], "return")) {
              continue;
            }
            rc = c_low_next_code_tok(toks, k + 1u, end_incl, &rv);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            if (vf_tok_tok_cmp(&toks[rv], pid_var_tk) == 0) {
              rc = c_low_next_code_tok(toks, rv + 1u, end_incl, &semi);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              if (toks[semi].kind == CDD_TOKEN_SEMICOLON) {
                returns_pid_var = 1;
                break;
              }
            }
          }
        }

        if (returns_fork_directly || returns_pid_var) {
          size_t arity = 0u;
          rc = vf_count_param_arity(toks, lp, rp, &arity);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = vf_add_wrapper(io_wrappers, io_count,
                              (const char *)toks[fn_idx].start,
                              toks[fn_idx].length, arity, defined_in_tu);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
        }
      }
    }
    i = end_incl + 1u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves a local `#include "<rel>"` path against `tree->source_dir`
 * and `config->include_dirs`, returning the first existing file path (or NULL
 * if not found on disk).
 *
 * @param[in] tree Active CST tree.
 * @param[in] config Transformation configuration.
 * @param[in] rel Relative header path extracted from `"..."`.
 * @param[out] out_resolved Receives heap path if found, else NULL.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t vf_resolve_local_header(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const char *rel, char **out_resolved) {
  size_t di;
  size_t total_dirs = 1u + config->num_include_dirs;
  cdd_c_error_t rc;

  *out_resolved = NULL;
  for (di = 0u; di < total_dirs; di++) {
    const char *base_d =
        (di == 0u) ? tree->source_dir : config->include_dirs[di - 1u];
    char *cand = NULL;
    FILE *fp = NULL;
    if (!base_d || base_d[0] == '\0') {
      continue;
    }
    rc = fs_path_join(base_d, rel, &cand);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
#if defined(_MSC_VER)
    if (fopen_s(&fp, cand, "rb") != 0) {
      fp = NULL;
    }
#else
    fp = fopen(cand, "rb");
#endif
    if (fp) {
      fclose(fp);
      *out_resolved = cand;
      return CDD_C_SUCCESS;
    }
    C_CDD_FREE(cand);
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Discovers `fork()` wrapper functions defined either in `tree` itself
 * or in sibling `<stem>.c` translation units paired with local `#include
 * "<stem>.h"` headers.
 */
NO_DISCARD cdd_c_error_t vf_discover_all_wrappers(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct vf_fork_wrapper_t **io_wrappers, size_t *io_count) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t ntoks = tree->base_tokens->size;
  size_t ti;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  rc = vf_detect_wrappers_in_tokens(toks, ntoks, 1, io_wrappers, io_count);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  for (ti = 0u; ti < ntoks; ti++) {
    const cdd_token_t *tk = &toks[ti];
    const char *q1;
    const char *q2;
    size_t rem;
    char *rel = NULL;
    char *hdr_path = NULL;
    char *sib_c = NULL;
    size_t hlen;
    FILE *probe = NULL;

    if (tk->kind != CDD_TOKEN_PREPROC_INCLUDE) {
      continue;
    }
    q1 = (const char *)memchr(tk->start, '"', tk->length);
    if (!q1) {
      continue;
    }
    rem = tk->length - (size_t)((const uint8_t *)q1 - tk->start) - 1u;
    q2 = (const char *)memchr(q1 + 1, '"', rem);
    if (!q2 || q2 <= q1 + 1) {
      continue;
    }
    rc = vf_strndup(q1 + 1, (size_t)(q2 - (q1 + 1)), &rel);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    rc = vf_resolve_local_header(tree, config, rel, &hdr_path);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(rel);
      return cdd_c_keep_err(rc, rc_free);
    }
    C_CDD_FREE(rel);
    if (!hdr_path) {
      continue;
    }
    hlen = strlen(hdr_path);
    if (hdr_path[hlen - 2u] == '.' &&
        ((hdr_path[hlen - 1u] == 'h') | (hdr_path[hlen - 1u] == 'H'))) {
      rc = vf_strndup(hdr_path, hlen, &sib_c);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(hdr_path);
        return cdd_c_keep_err(rc, rc_free);
      }
      sib_c[hlen - 1u] = 'c';
#if defined(_MSC_VER)
      if (fopen_s(&probe, sib_c, "rb") != 0) {
        probe = NULL;
      }
#else
      probe = fopen(sib_c, "rb");
#endif
      if (probe) {
        char *c_src = NULL;
        size_t c_sz = 0u;
        fclose(probe);
        rc = read_to_file(sib_c, "rb", &c_src, &c_sz);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(sib_c);
          C_CDD_FREE(hdr_path);
          return cdd_c_keep_err(rc, rc_free);
        }
        if (strstr(c_src, "fork") != NULL) {
          cdd_token_list_t *tlist = NULL;
          rc = cdd_lexer_tokenize(az_span_create_from_str(c_src), &tlist);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(c_src);
            C_CDD_FREE(sib_c);
            C_CDD_FREE(hdr_path);
            return cdd_c_keep_err(rc, rc_free);
          }
          rc = vf_detect_wrappers_in_tokens(tlist->tokens, tlist->size, 0,
                                            io_wrappers, io_count);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(c_src);
            C_CDD_FREE(sib_c);
            C_CDD_FREE(hdr_path);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(rc_free, vf_token_list_free(tlist)));
          }
          rc_free = CDD_C_FIRST_ERR(rc_free, vf_token_list_free(tlist));
        }
        C_CDD_FREE(c_src);
      }
      C_CDD_FREE(sib_c);
    }
    C_CDD_FREE(hdr_path);
  }
  return rc_free;
}

/**
 * @brief Evaluates whether a `#if` / `#ifdef` directive token explicitly guards
 * a non-Windows, non-DOS host-only block (`__GLIBC__`, `__CYGWIN__`,
 * `__linux__`, or `#if 0`) without `||` fallback clauses.
 *
 * @param[in] tk Preprocessor `#if` / `#ifdef` token.
 * @param[out] out_inact Receives 1 if unconditionally inactive on Win32/DOS, 0
 * otherwise.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t
vf_pp_is_non_win_only_ifdef(const cdd_token_t *tk, int *out_inact) {
  char buf[64];
  size_t len =
      (tk->length < sizeof(buf) - 1u) ? tk->length : (sizeof(buf) - 1u);
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  memcpy(buf, tk->start, len);
  buf[len] = '\0';
  if (strchr(buf, '!') != NULL || strstr(buf, "||") != NULL) {
    *out_inact = 0;
    return CDD_C_SUCCESS;
  }
  if (strstr(buf, "__GLIBC__") != NULL || strstr(buf, "__CYGWIN__") != NULL ||
      strstr(buf, "__linux__") != NULL) {
    *out_inact = 1;
    return CDD_C_SUCCESS;
  }
  *out_inact = 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `vf_pp_is_non_win_only_ifdef`. */
#define vf_pp_is_non_win_only_ifdef(tk, out_inact)                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                vf_pp_is_non_win_only_ifdef((tk), (out_inact)))
#endif

/*
 * @brief Collects file-scope mutable variables (either `extern` scalar/pointer
 * globals from local headers when `mode_extern == 1`, or TU-local `static`
 * variables when `mode_extern == 0`, or TU-defined small arrays/scalars when
 * `mode_extern == 2`) from `toks[0..ntoks)`.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t vf_collect_vars_from_tokens(
    const cdd_token_t *toks, size_t ntoks, int mode_extern,
    struct vf_state_var_t **io_vars, size_t *io_count, int *io_has_exitshell,
    int *io_has_unwindredir, int *io_has_flushall) {
  size_t i = 0u;
  int pp_inact[16];
  int pp_d = 0;
  cdd_c_error_t rc;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t lb = (size_t)-1;
    size_t end_incl = i;
    size_t pp_k;

    for (;;) {
      const cdd_token_t *ptk;
      rc = c_low_next_nz(toks, i, ntoks, &i);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (i >= ntoks) {
        break;
      }
      ptk = &toks[i];
      if (ptk->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
          ptk->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
        int par_in = (pp_d > 0) ? pp_inact[(pp_d - 1) & 15] : 0;
        if (ptk->kind == CDD_TOKEN_PREPROC_IFDEF) {
          int is_nw = 0;
          rc = vf_pp_is_non_win_only_ifdef(ptk, &is_nw);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          pp_inact[pp_d & 15] = par_in | is_nw;
          pp_d++;
        } else if (ptk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          pp_inact[pp_d & 15] = par_in;
          pp_d++;
        } else if (ptk->kind == CDD_TOKEN_PREPROC_ELIF && pp_d > 0) {
          int anc_in = (pp_d > 1) ? pp_inact[(pp_d - 2) & 15] : 0;
          int is_nw = 0;
          rc = vf_pp_is_non_win_only_ifdef(ptk, &is_nw);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          pp_inact[(pp_d - 1) & 15] = anc_in | is_nw;
        } else if (ptk->kind == CDD_TOKEN_PREPROC_ELSE && pp_d > 0) {
          int anc_in = (pp_d > 1) ? pp_inact[(pp_d - 2) & 15] : 0;
          pp_inact[(pp_d - 1) & 15] = anc_in;
        } else if (ptk->kind == CDD_TOKEN_PREPROC_ENDIF && pp_d > 0) {
          pp_d--;
        }
        i++;
        continue;
      }
      break;
    }
    if (i >= ntoks) {
      break;
    }

    rc = vf_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &lb,
                          &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    for (pp_k = i + 1u; pp_k <= end_incl; pp_k++) {
      const cdd_token_t *ptk = &toks[pp_k];
      if (ptk->kind == CDD_TOKEN_PREPROC_IFDEF ||
          ptk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        int par_in = (pp_d > 0) ? pp_inact[(pp_d - 1) & 15] : 0;
        pp_inact[pp_d & 15] = par_in;
        pp_d++;
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ENDIF && pp_d > 0) {
        pp_d--;
      }
    }

    if (!is_fn && toks[end_incl].kind == CDD_TOKEN_SEMICOLON &&
        !(pp_d > 0 && pp_inact[(pp_d - 1) & 15])) {
      size_t k = i;
      unsigned int flags = 0u;
      int have_noun = 0;
      struct c_low_strbuf_t base_sb;

      memset(&base_sb, 0, sizeof(base_sb));
      while (k < end_incl) {
        unsigned int fl = 0u;
        int is_uid = 0;
        rc = c_low_next_code_tok(toks, k, end_incl, &k);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
        }
        if (k >= end_incl) {
          break;
        }
        rc = vf_tok_kw_flags(&toks[k], &fl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
        }
        if (fl & VF_KW_ATTR) {
          size_t nx;
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &nx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          if (toks[nx].kind == CDD_TOKEN_LPAREN) {
            size_t arp;
            rc = c_low_find_matching_delim(toks, nx, end_incl, &arp);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            k = arp + 1u;
            continue;
          }
        }
        if (fl & (VF_KW_STRUCT_UNION | VF_KW_ENUM)) {
          size_t nx;
          int has_tag = 0;
          flags |= fl;
          have_noun = 1;
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &nx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          rc = c_low_is_ident_tok(&toks[nx], &has_tag);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          if (has_tag) {
            rc = c_low_sb_append_len(&base_sb, (const char *)toks[k].start,
                                     toks[k].length);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            rc = c_low_sb_append(&base_sb, " ");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            rc = c_low_sb_append_len(&base_sb, (const char *)toks[nx].start,
                                     toks[nx].length);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            rc = c_low_next_code_tok(toks, nx + 1u, end_incl, &nx);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
          } else {
            flags |= VF_KW_TYPEDEF;
          }
          if (toks[nx].kind == CDD_TOKEN_LBRACE) {
            size_t rb;
            rc = c_low_find_matching_rbrace(toks, nx, end_incl, &rb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            k = rb + 1u;
            continue;
          }
          k = nx;
          continue;
        }
        if (fl & (VF_KW_VOID | VF_KW_ARITH)) {
          flags |= fl;
          have_noun = 1;
          rc = c_low_sb_append(&base_sb, (base_sb.len > 0u) ? " " : "");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          rc = c_low_sb_append_len(&base_sb, (const char *)toks[k].start,
                                   toks[k].length);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          k++;
          continue;
        }
        if (fl & (VF_KW_TYPEDEF | VF_KW_MOD)) {
          flags |= fl;
          k++;
          continue;
        }
        rc = vf_is_user_ident(&toks[k], &is_uid);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
        }
        if (is_uid && !have_noun) {
          size_t nx;
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &nx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          if (((toks[nx].kind == CDD_TOKEN_STAR) |
               C_LOW_IS_ID_START(toks[nx].start[0])) != 0) {
            have_noun = 1;
            rc = c_low_sb_append_len(&base_sb, (const char *)toks[k].start,
                                     toks[k].length);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            k++;
            continue;
          }
        }
        break;
      }

      if ((flags & VF_KW_TYPEDEF) == 0u && base_sb.len > 0u && k < end_incl) {
        size_t dcur = k;
        while (dcur < end_incl) {
          size_t dend = end_incl;
          size_t eq_idx;
          size_t m;
          int mpd = 0;
          size_t ptrs = 0u;
          int const_after_star = 0;
          size_t var_idx = (size_t)-1;
          size_t nx;

          rc = c_low_scan_init_item_end(toks, dcur, end_incl, 0, &dend);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
          }
          eq_idx = dend;
          for (m = dcur; m < dend; m++) {
            if (VF_IS_SKIP_TOK(&toks[m])) {
              continue;
            }
            mpd += C_LOW_TOK_NEST_DELTA(toks[m].kind);
            if (mpd == 0 && toks[m].kind == CDD_TOKEN_ASSIGN) {
              eq_idx = m;
              break;
            }
          }

          mpd = 0;
          for (m = dcur; m < eq_idx; m++) {
            int uid = 0;
            unsigned int mfl = 0u;
            if (VF_IS_SKIP_TOK(&toks[m])) {
              continue;
            }
            if ((toks[m].kind == CDD_TOKEN_LPAREN) |
                (toks[m].kind == CDD_TOKEN_LBRACKET)) {
              mpd++;
              continue;
            }
            if ((toks[m].kind == CDD_TOKEN_RPAREN) |
                (toks[m].kind == CDD_TOKEN_RBRACKET)) {
              mpd -= (mpd > 0);
              continue;
            }
            if (mpd == 0 && toks[m].kind == CDD_TOKEN_STAR) {
              ptrs++;
              const_after_star = 0;
              continue;
            }
            rc = vf_tok_kw_flags(&toks[m], &mfl);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            if (mfl & VF_KW_CONST) {
              const_after_star = 1;
            }
            if (mpd == 0 && var_idx == (size_t)-1) {
              rc = vf_is_user_ident(&toks[m], &uid);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
              }
              if (uid) {
                var_idx = m;
              }
            }
          }

          if (var_idx != (size_t)-1) {
            rc = c_low_next_code_tok(toks, var_idx + 1u, eq_idx, &nx);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
            }
            if (toks[nx].kind == CDD_TOKEN_LPAREN) {
              if (io_has_exitshell) {
                if (VF_TOK_EQ(&toks[var_idx], "exitshell")) {
                  *io_has_exitshell = 1;
                } else if (VF_TOK_EQ(&toks[var_idx], "unwindredir")) {
                  *io_has_unwindredir |= 1;
                } else if (VF_TOK_EQ(&toks[var_idx], "pushredir")) {
                  *io_has_unwindredir |= 2;
                } else if ((VF_TOK_EQ(&toks[var_idx], "awm_user_flushall") |
                            VF_TOK_EQ(&toks[var_idx], "flushall")) != 0) {
                  *io_has_flushall |= 1;
                } else if (VF_TOK_EQ(&toks[var_idx], "setstackmark")) {
                  *io_has_flushall |= 2;
                } else if (VF_TOK_EQ(&toks[var_idx], "popstackmark")) {
                  *io_has_flushall |= 4;
                }
              }
            } else {
              int top_const = (ptrs == 0u) ? ((flags & VF_KW_CONST) != 0u)
                                           : const_after_star;
              int is_arr = (toks[nx].kind == CDD_TOKEN_LBRACKET) ? 1 : 0;
              if (!top_const) {
                int accept = 0;
                if (mode_extern == 0) {
                  accept = (((flags & VF_KW_STATIC) != 0u) & (!is_arr));
                } else if (mode_extern == 1) {
                  static const char *const k_vf_skip_ext[] = {
                      "backgndpid", "optind", "optarg", "errno", "environ"};
                  size_t si;
                  int skip_e = 0;
                  for (si = 0u;
                       si < sizeof(k_vf_skip_ext) / sizeof(k_vf_skip_ext[0]);
                       si++) {
                    if (VF_TOK_EQ(&toks[var_idx], k_vf_skip_ext[si])) {
                      skip_e = 1;
                      break;
                    }
                  }
                  if (!is_arr && !skip_e &&
                      (((flags & VF_KW_EXTERN) != 0u) |
                       VF_TOK_EQ(&toks[var_idx], "vforked")) &&
                      ((ptrs > 0u) |
                       ((flags & (VF_KW_ARITH | VF_KW_ENUM)) != 0u))) {
                    accept = 1;
                  }
                } else if (((flags & VF_KW_EXTERN) == 0u) & is_arr) {
                  size_t rb_chk;
                  rc = c_low_next_code_tok(toks, nx + 1u, eq_idx, &rb_chk);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
                  }
                  if (toks[rb_chk].kind != CDD_TOKEN_RBRACKET) {
                    accept = 1;
                  }
                }

                if (accept) {
                  struct c_low_strbuf_t tysb;
                  char *vname = NULL;
                  char *asfx = NULL;
                  size_t pi;

                  memset(&tysb, 0, sizeof(tysb));
                  if ((flags & VF_KW_CONST) != 0u) {
                    rc = c_low_sb_append(&tysb, "const ");
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(
                          rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                             c_low_sb_free(&base_sb)));
                    }
                  }
                  rc = c_low_sb_append(&tysb, base_sb.data);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                           c_low_sb_free(&base_sb)));
                  }
                  if (ptrs > 0u) {
                    rc = c_low_sb_append(&tysb, " ");
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(
                          rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                             c_low_sb_free(&base_sb)));
                    }
                    for (pi = 0u; pi < ptrs; pi++) {
                      rc = c_low_sb_append(&tysb, "*");
                      if (rc != CDD_C_SUCCESS) {
                        return cdd_c_keep_err(
                            rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                               c_low_sb_free(&base_sb)));
                      }
                    }
                  }
                  rc = vf_strndup((const char *)toks[var_idx].start,
                                  toks[var_idx].length, &vname);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                           c_low_sb_free(&base_sb)));
                  }
                  if (is_arr) {
                    rc = c_low_slice_text_dup(toks, nx, eq_idx, &asfx);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      return cdd_c_keep_err(
                          rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                             c_low_sb_free(&base_sb)));
                    }
                  } else {
                    rc = vf_strndup("", 0u, &asfx);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      return cdd_c_keep_err(
                          rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                             c_low_sb_free(&base_sb)));
                    }
                  }
                  rc = vf_add_state_var(
                      io_vars, io_count, vname, tysb.data, asfx,
                      (is_arr ||
                       (ptrs == 0u && (flags & VF_KW_STRUCT_UNION) != 0u))
                          ? 1
                          : 0);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(asfx);
                    C_CDD_FREE(vname);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(c_low_sb_free(&tysb),
                                           c_low_sb_free(&base_sb)));
                  }
                  C_CDD_FREE(asfx);
                  C_CDD_FREE(vname);
                  rc = c_low_sb_free(&tysb);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&base_sb));
                  }
                }
              }
            }
          }
          dcur = (dend < end_incl) ? (dend + 1u) : end_incl;
        }
      }
      rc = c_low_sb_free(&base_sb);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
    i = end_incl + 1u;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects visible external shell state variables and cleanup hook
 * declarations across `tree` and its directly `#include`d local `"..."`
 * headers.
 */
NO_DISCARD cdd_c_error_t vf_collect_wrapper_tu_globals(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct vf_state_var_t **io_vars, size_t *io_count, int *out_has_exitshell,
    int *out_has_unwindredir, int *out_has_flushall) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t ntoks = tree->base_tokens->size;
  size_t ti;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  *out_has_exitshell = 0;
  *out_has_unwindredir = 0;
  *out_has_flushall = 0;

  rc = vf_collect_vars_from_tokens(toks, ntoks, 1, io_vars, io_count,
                                   out_has_exitshell, out_has_unwindredir,
                                   out_has_flushall);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  for (ti = 0u; ti < ntoks; ti++) {
    const cdd_token_t *tk = &toks[ti];
    const char *q1;
    const char *q2;
    size_t rem;
    char *rel = NULL;
    char *hdr_path = NULL;
    char *h_src = NULL;
    size_t h_sz = 0u;
    cdd_token_list_t *tlist = NULL;

    if (tk->kind != CDD_TOKEN_PREPROC_INCLUDE) {
      continue;
    }
    q1 = (const char *)memchr(tk->start, '"', tk->length);
    if (!q1) {
      continue;
    }
    rem = tk->length - (size_t)((const uint8_t *)q1 - tk->start) - 1u;
    q2 = (const char *)memchr(q1 + 1, '"', rem);
    if (!q2 || q2 <= q1 + 1) {
      continue;
    }
    rc = vf_strndup(q1 + 1, (size_t)(q2 - (q1 + 1)), &rel);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    rc = vf_resolve_local_header(tree, config, rel, &hdr_path);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(rel);
      return cdd_c_keep_err(rc, rc_free);
    }
    C_CDD_FREE(rel);
    if (!hdr_path) {
      continue;
    }
    rc = read_to_file(hdr_path, "rb", &h_src, &h_sz);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(hdr_path);
      return cdd_c_keep_err(rc, rc_free);
    }
    C_CDD_FREE(hdr_path);
    rc = cdd_lexer_tokenize(az_span_create_from_str(h_src), &tlist);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(h_src);
      return cdd_c_keep_err(rc, rc_free);
    }
    rc = vf_collect_vars_from_tokens(tlist->tokens, tlist->size, 1, io_vars,
                                     io_count, out_has_exitshell,
                                     out_has_unwindredir, out_has_flushall);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(h_src);
      return cdd_c_keep_err(rc,
                            cdd_c_keep_err(rc_free, vf_token_list_free(tlist)));
    }
    rc_free = CDD_C_FIRST_ERR(rc_free, vf_token_list_free(tlist));
    C_CDD_FREE(h_src);
  }
  return rc_free;
}
