/**
 * @file msvc_port_llp64_arith.c
 * @brief LLP64 64-bit shift (`1UL << k`), bitmask (`C4319`/`C4312`/`C4334`),
 * `printf` format-specifier (`%zd`/`%zu`/`%ld`), and unsigned unary negation
 * (`-u` `C4146`) rewrites.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_llp64_arith.c`. */
#define C_LOW_FILE_SALT 0x35000
#endif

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
static NO_DISCARD cdd_c_error_t msvc_is_llp64_64bit_int_arg(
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
    size_t sc_e = total - 1;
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
static NO_DISCARD cdd_c_error_t msvc_port_rewrite_llp64_printf(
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
  if (CDD_STEP_FAIL_TRIGGERED())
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_tok_64bit_ctx_kind`. */
#define msvc_tok_64bit_ctx_kind(tok, out_kind)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_tok_64bit_ctx_kind((tok), (out_kind)))
#endif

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
    size_t start_idx, size_t *out_end);

/*
 * @brief Widens `C4319` 32-bit `& ~(<mask>)` zero-extending bitwise-NOT masks
 * on 64-bit operands, `C4312` 32-bit integer/literal-to-pointer casts
 * (`(void *)0xdeadbeef`, `(void *)(current_dict_used)`), and `C4334` 32-bit
 * shift literals (`1 << bits`, `1U << bits`, `1L << bits`, `1UL << bits`) in
 * 64-bit contexts.
 */
NO_DISCARD cdd_c_error_t msvc_widen_c4319_c4312_c4334(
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
        int lbd = 0;
        while (lb > 0) {
          const cdd_token_t *lt = &toks[lb - 1];
          if (lt->kind == CDD_TOKEN_SEMICOLON || lt->kind == CDD_TOKEN_LBRACE ||
              lt->kind == CDD_TOKEN_RBRACE) {
            break;
          }
          if (lt->kind == CDD_TOKEN_RBRACKET) {
            lbd++;
          } else if (lt->kind == CDD_TOKEN_LBRACKET) {
            if (lbd == 0)
              break;
            lbd--;
          } else if (lt->kind == CDD_TOKEN_RPAREN) {
            lpd++;
          } else if (lt->kind == CDD_TOKEN_LPAREN) {
            if (lpd == 0)
              break;
            lpd--;
          } else if (lpd == 0 && lbd == 0 &&
                     (lt->kind == CDD_TOKEN_ASSIGN ||
                      lt->kind == CDD_TOKEN_COMMA)) {
            break;
          }
          if (lbd == 0) {
            int tk64 = 0;
            rc = msvc_tok_64bit_ctx_kind(lt, &tk64);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (tk64 >= 3) {
              lhs_is_64 = 1;
              break;
            }
            if (lt->kind == CDD_TOKEN_IDENTIFIER) {
              int wk = 0;
              rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, lb - 1,
                                             lt, &wk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (wk >= 3) {
                lhs_is_64 = 1;
                break;
              }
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
          rc = msvc_scan_full_unary_operand(toks, n_toks, sem_env, ms, &me);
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
            struct msvc_scalar_type_t m_ty;
            int m_nn = 0;
            int m_neg = 0;
            rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env,
                                            us, ue, &m_ty, &m_nn, &m_neg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (m_ty.kind == 1 && m_ty.rank >= 60)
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
        toks[i - 1].length > 0 && toks[i - 1].kind == CDD_TOKEN_NUMBER &&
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

/* Scans a complete C unary/cast/postfix operand starting at `start_idx`. */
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

/*
 * @brief Rewrites unary `-u` on unsigned integer expressions (`unsigned int`,
 * `unsigned long`, `unsigned long long`, `size_t`, `uintptr_t`, `uint32_t`,
 * `uint64_t`, `char32_t`, `wint_t`) to `(0U - (u))` / `((<utype>)0 - (u))`
 * (`C4146`, `7.6.2`).
 */
NO_DISCARD cdd_c_error_t msvc_rewrite_unsigned_unary_neg(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_unary_kws[] = {"return", "case", "else", "do",
                                            "sizeof"};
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
              rc = msvc_tok_in_words(&toks[b4 - 1], k_unary_kws, 4, &is_ukw);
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

/*
 * @brief Rewrites LLP64 `printf`/`sscanf` `%ld`/`%lu`/`%lx` and signed-`char`
 * `%02x` format arguments.
 */
NO_DISCARD cdd_c_error_t msvc_ext_rewrite_llp64_formats(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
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
          tree, i, ctx->fn_ranges, ctx->num_fns, ctx->sem_env, ctx->tt_fields,
          ctx->num_tt_fields, ctx->tainted_vars, ctx->num_tainted_vars,
          ctx->tainted_flds, ctx->num_tainted_flds, &ctx->needs_fmt64,
          &rewrote_ll);
      if (rc != CDD_C_SUCCESS)
        return rc;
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
              } else if (atk->length == 2 && memcmp(atk->start, "TT", 2) == 0 &&
                         tree->base_tokens->tokens[ak + 1].kind ==
                             CDD_TOKEN_DOT &&
                         tree->base_tokens->tokens[ak + 2].kind ==
                             CDD_TOKEN_IDENTIFIER) {
                const cdd_token_t *ft = &tree->base_tokens->tokens[ak + 2];
                size_t gi;
                for (gi = 0; gi < ctx->num_tt_fields; gi++) {
                  if (strlen(ctx->tt_fields[gi].name) == ft->length &&
                      memcmp(ctx->tt_fields[gi].name, ft->start, ft->length) ==
                          0 &&
                      ctx->tt_fields[gi].is_size_t) {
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
                return rc;
              rc = replace_token_with_text(tree, t, CDD_TOKEN_STRING, ps,
                                           strlen(ps));
              if (rc != CDD_C_SUCCESS)
                return rc;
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
                memcmp(tree->base_tokens->tokens[i + 2].start, "TT", 2) == 0 &&
                tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_DOT &&
                tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_IDENTIFIER &&
                (tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_RPAREN ||
                 tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_COMMA)) {
              /* Cast `TT.<long>` explicitly to `(long)` / `(unsigned long)`
               */
              int is_ulx =
                  (strncmp(fp, "%08lx", 5) == 0 || strncmp(fp, "%lx", 3) == 0);
              char c_s[128];
              CDD_SNPRINTF(
                  c_s, sizeof(c_s), "%s(TT.%.*s)",
                  is_ulx ? "(unsigned long)" : "(long)",
                  (int)tree->base_tokens->tokens[i + 4].length,
                  (const char *)tree->base_tokens->tokens[i + 4].start);
              rc = msvc_replace_token_span(tree, i + 2, i + 4, c_s);
              if (rc != CDD_C_SUCCESS)
                return rc;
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
              else if (tree->base_tokens->tokens[ck].kind == CDD_TOKEN_RPAREN) {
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
              cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
              char aty[128];
              int atn = 0;
              rc = msvc_find_scope_for_token(ctx->sem_env->global_scope, arr_t,
                                             &cur_sc);
              if (rc != CDD_C_SUCCESS)
                return rc;
              aty[0] = '\0';
              rc = cdd_cst_eval_tokens_type(ctx->sem_env, cur_sc, arr_t, 1,
                                            CDD_CST_TYPE_MODE_RVALUE, aty,
                                            sizeof(aty), &atn);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!atn && strncmp(aty, "char", 4) == 0 &&
                  strstr(aty, "unsigned") == NULL) {
                char sub_s[96];
                char uc_s[140];
                rc = msvc_slice_tokens(tree->base_tokens->tokens, comma_p + 1,
                                       ck, sub_s, sizeof(sub_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                CDD_SNPRINTF(uc_s, sizeof(uc_s), "((unsigned char)(%s))",
                             sub_s);
                rc = msvc_replace_token_span(tree, comma_p + 1, ck - 1, uc_s);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}
