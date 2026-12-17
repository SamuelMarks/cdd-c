/**
 * @file macros_pp_eval.c
 * @brief Preprocessor `#if` / `#elif` constant-expression evaluator, symbol
 * table, and conditional frame stack for `CDD_PASS_MACROS`.
 */

/* clang-format off */
#include "transformers/macros/macros_internal.h"
/* clang-format on */

/* Splices backslash-newline sequences and collapses comments in a directive. */
cdd_c_error_t cdd_macro_splice_directive(const uint8_t *raw, size_t len,
                                         char *out_buf, size_t cap) {
  size_t i = 0;
  size_t w = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (i < len && w + 1 < cap) {
    if (raw[i] == '\\' && i + 1 < len && raw[i + 1] == '\n') {
      out_buf[w++] = ' ';
      i += 2;
      continue;
    }
    if (raw[i] == '\\' && i + 2 < len && raw[i + 1] == '\r' &&
        raw[i + 2] == '\n') {
      out_buf[w++] = ' ';
      i += 3;
      continue;
    }
    if (raw[i] == '/' && i + 1 < len && raw[i + 1] == '*') {
      i += 2;
      while (i + 1 < len && !(raw[i] == '*' && raw[i + 1] == '/'))
        i++;
      if (i + 1 < len)
        i += 2;
      out_buf[w++] = ' ';
      continue;
    }
    if (raw[i] == '/' && i + 1 < len && raw[i + 1] == '/') {
      i = len;
      break;
    }
    if (raw[i] == '\r') {
      i = len;
      break;
    }
    out_buf[w++] = (char)raw[i++];
  }
  if (i < len) {
    out_buf[0] = '\0';
    return CDD_C_SUCCESS;
  }
  while (w > 0 && (out_buf[w - 1] == ' ' || out_buf[w - 1] == '\t'))
    w--;
  out_buf[w] = '\0';
  return CDD_C_SUCCESS;
}

/* Finds identifier slice `id[0..len)` in a string table. */
cdd_c_error_t cdd_macro_find_in_list(const char *id, size_t len,
                                     const char *const *list, size_t count,
                                     int *out_idx) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_idx = -1;
  for (i = 0; i < count; i++) {
    if (strlen(list[i]) == len && memcmp(list[i], id, len) == 0) {
      *out_idx = (int)i;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/* Checks whether identifier slice `id[0..len)` matches any entry in `list`. */
cdd_c_error_t cdd_macro_id_in_list(const char *id, size_t len,
                                   const char *const *list, size_t count,
                                   int *out_found) {
  int idx = -1;
  cdd_c_error_t rc;
  *out_found = 0;
  rc = cdd_macro_find_in_list(id, len, list, count, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_found = (idx >= 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/* Advances `*io_p` past horizontal ASCII whitespace (`' '` and `'\t'`). */
cdd_c_error_t cdd_macro_skip_ws(const char **io_p) {
  const char *p = *io_p;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (*p == ' ' || *p == '\t')
    p++;
  *io_p = p;
  return CDD_C_SUCCESS;
}

/* Advances `*io_idx` past a `"..."` or `'...'` literal in `s`. */
cdd_c_error_t cdd_macro_advance_quoted(const char *s, size_t *io_idx) {
  size_t i = *io_idx;
  char q;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  q = s[i++];
  while (s[i] != '\0') {
    if (s[i] == '\\' && s[i + 1] != '\0') {
      i += 2;
      continue;
    }
    if (s[i++] == q)
      break;
  }
  *io_idx = i;
  return CDD_C_SUCCESS;
}

/* Advances `*io_idx` past a `"..."` or `'...'` literal if at quote char. */
cdd_c_error_t cdd_macro_try_skip_quoted(const char *s, size_t *io_idx,
                                        int *out_skipped) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (s[*io_idx] == '"' || s[*io_idx] == '\'') {
    *out_skipped = 1;
    return cdd_macro_advance_quoted(s, io_idx);
  }
  *out_skipped = 0;
  return CDD_C_SUCCESS;
}

/* Advances `*io_idx` toward the next identifier start or end-of-string. */
cdd_c_error_t cdd_macro_next_ident_start(const char *s, size_t *io_idx) {
  size_t i = *io_idx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (s[i] != '\0' && !MACRO_IS_ALPHA(s[i])) {
    if (s[i] == '"' || s[i] == '\'') {
      *io_idx = i;
      return cdd_macro_advance_quoted(s, io_idx);
    }
    i++;
  }
  *io_idx = i;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether text `expr` references any target architecture, OS, or
 * compiler predefined macro, or any symbol in `tbl->syms` already marked
 * `is_arch_conditional`.
 *
 * @param[in] tbl Macro table owning `syms`.
 * @param[in] expr Null-terminated preprocessor condition or macro body text.
 * @param[out] out_is_arch Receives 1 if arch/OS/compiler-conditional, 0 else.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
macro_expr_is_arch_cond(const struct cdd_ext_macro_table_t *tbl,
                        const char *expr, int *out_is_arch) {
  static const char *const k_arch_pp[] = {
      "__x86_64__", "__x86_64",    "__amd64__",   "__amd64",
      "i386",       "__i386",      "__i386__",    "__aarch64__",
      "__arm__",    "__thumb__",   "__powerpc__", "__powerpc64__",
      "__ppc__",    "__riscv",     "__mips__",    "__sparc__",
      "__s390x__",  "_M_X64",      "_M_AMD64",    "_M_IX86",
      "_M_I86",     "_M_ARM",      "_M_ARM64",    "_WIN32",
      "_WIN64",     "__linux__",   "__APPLE__",   "__FreeBSD__",
      "__NetBSD__", "__OpenBSD__", "__GLIBC__",   "__GNUC__",
      "__clang__",  "_MSC_VER",    "__WATCOMC__", "__EMSCRIPTEN__",
      "__CYGWIN__", "__MINGW32__", "__MINGW64__"};
  size_t r = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_arch = 0;
  while (expr[r] != '\0') {
    if (MACRO_IS_ALPHA(expr[r])) {
      size_t s = r;
      size_t len;
      size_t k;
      while (MACRO_IS_ALNUM(expr[r]))
        r++;
      len = r - s;
      for (k = 0; k < sizeof(k_arch_pp) / sizeof(k_arch_pp[0]); k++) {
        if (strlen(k_arch_pp[k]) == len &&
            memcmp(expr + s, k_arch_pp[k], len) == 0) {
          *out_is_arch = 1;
          return CDD_C_SUCCESS;
        }
      }
      for (k = 0; k < tbl->num_syms; k++) {
        if (tbl->syms[k].is_arch_conditional &&
            strlen(tbl->syms[k].name) == len &&
            memcmp(expr + s, tbl->syms[k].name, len) == 0) {
          *out_is_arch = 1;
          return CDD_C_SUCCESS;
        }
      }
      continue;
    }
    r++;
  }
  return CDD_C_SUCCESS;
}

/* Records or updates a `#define` symbol in `tbl->syms`. */
cdd_c_error_t cdd_macro_record_pp_sym(struct cdd_ext_macro_table_t *tbl,
                                      const char *name, const char *body,
                                      int is_defined, int in_arch_cond) {
  size_t i;
  long val = 1;
  const char *p = body;
  int body_arch = 0;
  int eff_arch;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!in_arch_cond && body[0] != '\0') {
    rc = macro_expr_is_arch_cond(tbl, body, &body_arch);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  eff_arch = (in_arch_cond || body_arch) ? 1 : 0;
  while (*p == ' ' || *p == '\t' || *p == '(')
    p++;
  if (*p == '-' || *p == '+' || MACRO_IS_DIGIT(*p)) {
    val = strtol(p, NULL, 0);
  }
  for (i = 0; i < tbl->num_syms; i++) {
    if (strcmp(tbl->syms[i].name, name) == 0) {
      if (is_defined) {
        tbl->syms[i].val = val;
        tbl->syms[i].is_defined = 1;
      }
      if (eff_arch)
        tbl->syms[i].is_arch_conditional = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tbl->num_syms < CDD_MAX_PP_SYMS) {
    CDD_SNPRINTF(tbl->syms[tbl->num_syms].name,
                 sizeof(tbl->syms[tbl->num_syms].name), "%s", name);
    tbl->syms[tbl->num_syms].val = val;
    tbl->syms[tbl->num_syms].is_defined = is_defined ? 1 : 0;
    tbl->syms[tbl->num_syms].is_arch_conditional = eff_arch;
    tbl->num_syms++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Removes a `#undef`ined macro from `tbl->syms` and bounds or removes
 * its entry in `tbl->defs`.
 *
 * @param[in,out] tbl Macro table.
 * @param[in] name Macro identifier to undefine.
 * @param[in] len Length of `name`.
 * @param[in] undef_tok_idx TU token index of `#undef` (`0` inside pre-headers).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_undef_pp_sym(struct cdd_ext_macro_table_t *tbl,
                                        const char *name, size_t len,
                                        size_t undef_tok_idx) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < tbl->num_syms; i++) {
    if (strlen(tbl->syms[i].name) == len &&
        memcmp(tbl->syms[i].name, name, len) == 0) {
      tbl->syms[i] = tbl->syms[tbl->num_syms - 1];
      tbl->num_syms--;
      break;
    }
  }
  for (i = 0; i < tbl->count; i++) {
    if (tbl->defs[i].undef_tok_idx == 0 && strlen(tbl->defs[i].name) == len &&
        memcmp(tbl->defs[i].name, name, len) == 0) {
      if (undef_tok_idx == 0) {
        size_t k;
        for (k = i; k + 1 < tbl->count; k++) {
          tbl->defs[k] = tbl->defs[k + 1];
        }
        tbl->count--;
      } else {
        tbl->defs[i].undef_tok_idx = undef_tok_idx;
      }
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up a preprocessor identifier against active `#define`s and
 * target compiler/platform macros from `config`.
 *
 * @param[in] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[in] id Identifier slice.
 * @param[in] len Byte length of `id`.
 * @param[out] out_defined Receives 1 if defined on target/TU, else 0.
 * @param[out] out_val Receives integer value (0 if undefined).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
macro_lookup_pp_ident(const struct cdd_ext_macro_table_t *tbl,
                      const cdd_transform_config_t *config, const char *id,
                      size_t len, int *out_defined, long *out_val) {
  static const char *const k_pp_names[] = {
      "LITTLE_ENDIAN", "__LITTLE_ENDIAN", "__ORDER_LITTLE_ENDIAN__",
      "BYTE_ORDER",    "__BYTE_ORDER",    "__BYTE_ORDER__",
      "BIG_ENDIAN",    "__BIG_ENDIAN",    "__ORDER_BIG_ENDIAN__",
      "__WATCOMC__",   "__STDC__",        "__STDC_VERSION__",
      "_WIN32",        "_WIN64",          "_M_X64",
      "_M_AMD64"};
  size_t i;
  int bidx = -1;
  int is_msvc;
  cdd_c_error_t rc;

  *out_defined = 0;
  *out_val = 0;

  for (i = 0; i < tbl->num_syms; i++) {
    if (tbl->syms[i].is_defined && strlen(tbl->syms[i].name) == len &&
        memcmp(tbl->syms[i].name, id, len) == 0) {
      *out_defined = 1;
      *out_val = tbl->syms[i].val;
      return CDD_C_SUCCESS;
    }
  }

  rc = cdd_macro_find_in_list(
      id, len, k_pp_names, sizeof(k_pp_names) / sizeof(k_pp_names[0]), &bidx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  is_msvc = (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
             config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
             (config->target_profile == CDD_TARGET_PROFILE_DEFAULT &&
              config->with_auto_win_msvc != 0));

  if (is_msvc) {
    if (len == 8 && memcmp(id, "_MSC_VER", 8) == 0) {
      *out_defined = 1;
      *out_val = config->msvc_ver > 0 ? (long)config->msvc_ver : 1928L;
      return CDD_C_SUCCESS;
    }
    if (bidx >= 12) {
      *out_defined = 1;
      *out_val = 1;
      return CDD_C_SUCCESS;
    }
  }

  if (bidx < 0)
    return CDD_C_SUCCESS;
  if (bidx < 6) {
    *out_defined = 1;
    *out_val = 1234;
    return CDD_C_SUCCESS;
  }
  if (bidx < 9) {
    *out_defined = 1;
    *out_val = 4321;
    return CDD_C_SUCCESS;
  }
  if (bidx == 9) {
    if (config->target_profile == CDD_TARGET_PROFILE_WATCOM) {
      *out_defined = 1;
      *out_val = 1300;
    }
    return CDD_C_SUCCESS;
  }
  if (bidx == 10) {
    *out_defined = 1;
    *out_val = 1;
    return CDD_C_SUCCESS;
  }
  if (config->target_profile == CDD_TARGET_PROFILE_ISO_C11) {
    *out_defined = 1;
    *out_val = 201112L;
    return CDD_C_SUCCESS;
  }
  if (config->target_c99 ||
      config->target_profile == CDD_TARGET_PROFILE_ISO_C99) {
    *out_defined = 1;
    *out_val = 199901L;
  }
  return CDD_C_SUCCESS;
}

/* Precedence-climbing evaluator forward declaration. */
static cdd_c_error_t macro_pp_eval_prec(const char **io_p,
                                        const struct cdd_ext_macro_table_t *tbl,
                                        const cdd_transform_config_t *config,
                                        int min_prec, long *out_val);

/**
 * @brief Evaluates a primary/unary atom in a `#if` / `#elif` expression.
 *
 * @param[in,out] io_p Expression cursor.
 * @param[in] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[out] out_val Evaluated integer atom value.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_pp_eval_atom(const char **io_p,
                                        const struct cdd_ext_macro_table_t *tbl,
                                        const cdd_transform_config_t *config,
                                        long *out_val) {
  const char *p = *io_p;
  long v = 0;
  cdd_c_error_t rc;

  rc = cdd_macro_skip_ws(&p);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (*p == '(') {
    p++;
    rc = macro_pp_eval_prec(&p, tbl, config, 1, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*p == ')')
      p++;
    *io_p = p;
    *out_val = v;
    return CDD_C_SUCCESS;
  }
  if (*p == '!' || *p == '~' || *p == '-' || *p == '+') {
    char op = *p++;
    rc = macro_pp_eval_atom(&p, tbl, config, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *io_p = p;
    *out_val = (op == '!')   ? (long)(!v)
               : (op == '~') ? (~v)
               : (op == '-') ? (-v)
                             : v;
    return CDD_C_SUCCESS;
  }
  if (MACRO_IS_DIGIT(*p)) {
    char *endp = NULL;
    v = strtol(p, &endp, 0);
    p = endp;
    while (((*p | 32) == 'u') || ((*p | 32) == 'l'))
      p++;
    *io_p = p;
    *out_val = v;
    return CDD_C_SUCCESS;
  }
  if (MACRO_IS_ALPHA(*p)) {
    const char *is = p;
    size_t ilen;
    while (MACRO_IS_ALNUM(*p))
      p++;
    ilen = (size_t)(p - is);
    if (ilen == 7 && memcmp(is, "defined", 7) == 0) {
      int has_par = 0;
      const char *ds;
      size_t dlen;
      int is_def = 0;
      long dv = 0;
      rc = cdd_macro_skip_ws(&p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (*p == '(') {
        has_par = 1;
        p++;
        rc = cdd_macro_skip_ws(&p);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      ds = p;
      while (MACRO_IS_ALNUM(*p))
        p++;
      dlen = (size_t)(p - ds);
      if (has_par) {
        rc = cdd_macro_skip_ws(&p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*p == ')')
          p++;
      }
      if (dlen > 0) {
        rc = macro_lookup_pp_ident(tbl, config, ds, dlen, &is_def, &dv);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      *io_p = p;
      *out_val = (long)is_def;
      return CDD_C_SUCCESS;
    }
    rc = cdd_macro_skip_ws(&p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*p == '(') {
      int pd = 1;
      p++;
      while (*p != '\0' && pd > 0) {
        if (*p == '(')
          pd++;
        else if (*p == ')')
          pd--;
        p++;
      }
      *io_p = p;
      *out_val = 0;
      return CDD_C_SUCCESS;
    }
    {
      int is_def = 0;
      rc = macro_lookup_pp_ident(tbl, config, is, ilen, &is_def, &v);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *io_p = p;
      *out_val = v;
      return CDD_C_SUCCESS;
    }
  }

  *io_p = p;
  *out_val = 0;
  return CDD_C_SUCCESS;
}

/** @brief Preprocessor binary operator descriptor for `#if` evaluation. */
struct cdd_pp_binop_t {
  /** @brief Operator token spelling (`"||"`, `"&&"`, `"=="`, etc.). */
  const char *op;
  /** @brief Operator byte length (1 or 2). */
  size_t len;
  /** @brief Precedence level (`1..10`). */
  int prec;
  /** @brief Dispatch identifier (`1..18`). */
  int id;
};

/**
 * @brief Precedence-climbing evaluator for `#if` and `#elif` constant
 * expressions.
 *
 * @param[in,out] io_p Expression cursor.
 * @param[in] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[in] min_prec Minimum binary operator precedence to consume.
 * @param[out] out_val Evaluated expression value.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_pp_eval_prec(const char **io_p,
                                        const struct cdd_ext_macro_table_t *tbl,
                                        const cdd_transform_config_t *config,
                                        int min_prec, long *out_val) {
  static const struct cdd_pp_binop_t k_ops[] = {
      {"||", 2, 1, 1},  {"&&", 2, 2, 2}, {"==", 2, 6, 6},  {"!=", 2, 6, 7},
      {"<=", 2, 7, 8},  {">=", 2, 7, 9}, {"<<", 2, 8, 12}, {">>", 2, 8, 13},
      {"|", 1, 3, 3},   {"^", 1, 4, 4},  {"&", 1, 5, 5},   {"<", 1, 7, 10},
      {">", 1, 7, 11},  {"+", 1, 9, 14}, {"-", 1, 9, 15},  {"*", 1, 10, 16},
      {"/", 1, 10, 17}, {"%", 1, 10, 18}};
  long lhs = 0;
  const char *p;
  cdd_c_error_t rc;

  rc = macro_pp_eval_atom(io_p, tbl, config, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p = *io_p;

  for (;;) {
    int prec = 0;
    int op_id = 0;
    size_t oplen = 0;
    long rhs = 0;
    size_t oi;

    while (*p == ' ' || *p == '\t')
      p++;
    for (oi = 0; oi < sizeof(k_ops) / sizeof(k_ops[0]); oi++) {
      if (strncmp(p, k_ops[oi].op, k_ops[oi].len) == 0) {
        prec = k_ops[oi].prec;
        op_id = k_ops[oi].id;
        oplen = k_ops[oi].len;
        break;
      }
    }

    if (prec < min_prec)
      break;
    p += oplen;
    rc = macro_pp_eval_prec(&p, tbl, config, prec + 1, &rhs);
    if (rc != CDD_C_SUCCESS)
      return rc;

    switch (op_id) {
    case 1:
      lhs = (lhs != 0 || rhs != 0) ? 1L : 0L;
      break;
    case 2:
      lhs = (lhs != 0 && rhs != 0) ? 1L : 0L;
      break;
    case 3:
      lhs = lhs | rhs;
      break;
    case 4:
      lhs = lhs ^ rhs;
      break;
    case 5:
      lhs = lhs & rhs;
      break;
    case 6:
      lhs = (lhs == rhs) ? 1L : 0L;
      break;
    case 7:
      lhs = (lhs != rhs) ? 1L : 0L;
      break;
    case 8:
      lhs = (lhs <= rhs) ? 1L : 0L;
      break;
    case 9:
      lhs = (lhs >= rhs) ? 1L : 0L;
      break;
    case 10:
      lhs = (lhs < rhs) ? 1L : 0L;
      break;
    case 11:
      lhs = (lhs > rhs) ? 1L : 0L;
      break;
    case 12:
      lhs = lhs << (rhs & 31);
      break;
    case 13:
      lhs = lhs >> (rhs & 31);
      break;
    case 14:
      lhs = lhs + rhs;
      break;
    case 15:
      lhs = lhs - rhs;
      break;
    case 16:
      lhs = lhs * rhs;
      break;
    case 17:
      lhs = (rhs != 0) ? (lhs / rhs) : 0L;
      break;
    default:
      lhs = (rhs != 0) ? (lhs % rhs) : 0L;
      break;
    }
  }

  *io_p = p;
  *out_val = lhs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Pushes a new conditional frame onto `pp->stack` if within depth limit.
 *
 * @param[in,out] pp Conditional stack state.
 * @param[in] cond Evaluated branch condition (`1` or `0`).
 * @param[in] is_arch Non-zero if directive condition tests target arch/OS/cc.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_push_pp_frame(struct cdd_pp_state_t *pp, int cond,
                                         int is_arch) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (pp->depth < CDD_MAX_PP_DEPTH) {
    int par_arch = (pp->depth > 0) ? pp->stack[pp->depth - 1].is_arch_cond : 0;
    pp->stack[pp->depth].parent_active = pp->active;
    pp->stack[pp->depth].cur_active = (pp->active && cond) ? 1 : 0;
    pp->stack[pp->depth].matched_any = cond ? 1 : 0;
    pp->stack[pp->depth].is_arch_cond = (par_arch || is_arch) ? 1 : 0;
    pp->active = pp->stack[pp->depth].cur_active;
    pp->depth++;
  }
  return CDD_C_SUCCESS;
}

/* Updates `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif`/`#undef` state. */
cdd_c_error_t
cdd_macro_pp_update_directive(const char *line,
                              struct cdd_ext_macro_table_t *tbl,
                              const cdd_transform_config_t *config,
                              struct cdd_pp_state_t *pp, size_t cur_tok_idx) {
  const char *p = line + 1;
  const char *kw;
  size_t kw_len;
  cdd_c_error_t rc;

  rc = cdd_macro_skip_ws(&p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  kw = p;
  while (MACRO_IS_ALPHA(*p))
    p++;
  kw_len = (size_t)(p - kw);
  rc = cdd_macro_skip_ws(&p);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if ((kw_len == 5 && memcmp(kw, "ifdef", 5) == 0) ||
      (kw_len == 6 && memcmp(kw, "ifndef", 6) == 0)) {
    const char *id = p;
    size_t ilen;
    int is_def = 0;
    int is_arch = 0;
    long dv = 0;
    rc = macro_expr_is_arch_cond(tbl, p, &is_arch);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (MACRO_IS_ALNUM(*p))
      p++;
    ilen = (size_t)(p - id);
    if (ilen > 0) {
      rc = macro_lookup_pp_ident(tbl, config, id, ilen, &is_def, &dv);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return macro_push_pp_frame(pp, (kw_len == 6) ? (!is_def) : is_def, is_arch);
  }

  if (kw_len == 2 && memcmp(kw, "if", 2) == 0) {
    long v = 0;
    int cond = 0;
    int is_arch = 0;
    rc = macro_expr_is_arch_cond(tbl, p, &is_arch);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp->active) {
      rc = macro_pp_eval_prec(&p, tbl, config, 1, &v);
      if (rc != CDD_C_SUCCESS)
        return rc;
      cond = (v != 0);
    }
    return macro_push_pp_frame(pp, cond, is_arch);
  }

  if (kw_len == 4 && memcmp(kw, "elif", 4) == 0) {
    if (pp->depth > 0) {
      struct cdd_pp_frame_t *fr = &pp->stack[pp->depth - 1];
      int is_arch = 0;
      rc = macro_expr_is_arch_cond(tbl, p, &is_arch);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_arch)
        fr->is_arch_cond = 1;
      if (fr->matched_any || !fr->parent_active) {
        fr->cur_active = 0;
      } else {
        long v = 0;
        rc = macro_pp_eval_prec(&p, tbl, config, 1, &v);
        if (rc != CDD_C_SUCCESS)
          return rc;
        fr->cur_active = (v != 0) ? 1 : 0;
        if (fr->cur_active)
          fr->matched_any = 1;
      }
      pp->active = fr->cur_active;
    }
    return CDD_C_SUCCESS;
  }

  if (kw_len == 4 && memcmp(kw, "else", 4) == 0) {
    if (pp->depth > 0) {
      struct cdd_pp_frame_t *fr = &pp->stack[pp->depth - 1];
      fr->cur_active = (fr->parent_active && !fr->matched_any) ? 1 : 0;
      fr->matched_any = 1;
      pp->active = fr->cur_active;
    }
    return CDD_C_SUCCESS;
  }

  if (kw_len == 5 && memcmp(kw, "endif", 5) == 0) {
    if (pp->depth > 0) {
      pp->depth--;
      pp->active = (pp->depth > 0) ? pp->stack[pp->depth - 1].cur_active : 1;
    }
    return CDD_C_SUCCESS;
  }

  if (pp->active && kw_len == 5 && memcmp(kw, "undef", 5) == 0) {
    const char *id = p;
    size_t ilen;
    while (MACRO_IS_ALNUM(*p))
      p++;
    ilen = (size_t)(p - id);
    if (ilen > 0) {
      return macro_undef_pp_sym(tbl, id, ilen, cur_tok_idx);
    }
  }
  return CDD_C_SUCCESS;
}
