/**
 * @file cdd_cst_semantic.c
 * @brief Concrete Syntax Tree (CST) semantic implementation and utilities.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_cst_semantic.h"
#include "cdd_cst_parser.h"
#include "c_cdd_export.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_str_span.h"
#include "functions/parse/fs.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef CDD_BUILD_TESTS
/** @brief Deterministic fault-injection counter for CST semantic helpers. */
C_CDD_EXPORT int g_cdd_sem_fail_step = 0;
#endif

/** @brief Maximum header include recursion depth during pre-scanning */
#define CDD_SEMANTIC_MAX_INCLUDE_DEPTH 8

/**
 * @brief State tracked while populating semantic symbols and scanning headers.
 */
struct cdd_semantic_scan_ctx_t {
  const char *const *include_dirs; /**< Header search directories */
  size_t num_include_dirs;         /**< Number of search directories */
  const char *cur_dir;  /**< Directory of currently scanned file/header */
  char **visited_slots; /**< Open-addressed canonical-path hash set */
  size_t visited_cap;   /**< Allocated slot capacity (power of two) */
  size_t num_visited;   /**< Number of visited canonical header paths */
  int depth;            /**< Current header recursion depth */
  int is_external;      /**< 1 when scanning an external header tree */
  int anon_tag_seq;     /**< Sequence counter for unnamed struct/union tags */
  char last_brace_btype[128]; /**< Base type carried across `, x = { ... }` */
};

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

/**
 * @brief Checks whether `tok` matches an indexed object-like qualifier or
 * attribute macro in `env`.
 *
 * @param[in] env Active scope environment.
 * @param[in] tok Identifier token to test.
 * @param[in] allow_empty Non-zero to also match empty object-like `#define`s.
 * @param[out] out_is_qm Receives 1 if `tok` is a qualifier macro, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
sem_check_qual_macro(const cdd_cst_scope_env_t *env, const cdd_token_t *tok,
                     int allow_empty, int *out_is_qm) {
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
        (!env->qual_macro_empty[i] || allow_empty)) {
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
        qrc = sem_check_qual_macro(env, &synth_t, 0, &sub_qm);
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
      env->qual_macro_empty[k] = env->qual_macro_empty[k] && is_empty;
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

/**
 * @brief Non-fatal scope symbol lookup helper that sets `*out_sym = NULL` when
 * absent.
 *
 * @param[in] env Scope environment.
 * @param[in] name Symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[out] out_sym Receives found symbol pointer, or NULL if absent.
 * @return CDD_C_SUCCESS on lookup completion, or error code on fault injection.
 */
static cdd_c_error_t sem_try_lookup_symbol(cdd_cst_scope_env_t *env,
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

/**
 * @brief Checks if `tok` matches any string in `table[0..count)`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] table Array of null-terminated strings.
 * @param[in] count Number of entries in `table`.
 * @param[out] out_match Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_tok_in_table(const cdd_token_t *tok,
                                      const char *const *table, size_t count,
                                      int *out_match) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  for (i = 0; i < count; i++) {
    size_t len = strlen(table[i]);
    if (tok->length == len && memcmp(tok->start, table[i], len) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether a token starts a C control-flow statement rather than a
 * declaration or function definition.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ctrl Receives 1 if control keyword, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_is_control_kw(const cdd_token_t *tok,
                                       int *out_is_ctrl) {
  static const char *const k_ctrl[] = {
      "if",       "else",   "for",     "while", "do",
      "switch",   "case",   "default", "goto",  "break",
      "continue", "return", "__asm__", "__asm", "asm"};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind == CDD_TOKEN_KEYWORD_RETURN ||
      tok->kind == CDD_TOKEN_KEYWORD_GOTO ||
      tok->kind == CDD_TOKEN_KEYWORD_CASE ||
      tok->kind == CDD_TOKEN_KEYWORD_DEFAULT) {
    *out_is_ctrl = 1;
    return CDD_C_SUCCESS;
  }
  return sem_tok_in_table(tok, k_ctrl, sizeof(k_ctrl) / sizeof(k_ctrl[0]),
                          out_is_ctrl);
}

/**
 * @brief Appends a space-separated token spelling into a fixed buffer.
 *
 * @param[in,out] buf Destination string buffer.
 * @param[in] cap Buffer byte capacity.
 * @param[in,out] io_len Current string length in `buf`.
 * @param[in] str Token text pointer.
 * @param[in] len Length of `str`.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_buf_append_tok(char *buf, size_t cap, size_t *io_len,
                                        const char *str, size_t len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (*io_len + len + 2 < cap) {
    if (*io_len > 0 && buf[*io_len - 1] != '*' && str[0] != '[') {
      buf[(*io_len)++] = ' ';
    }
    memcpy(buf + *io_len, str, len);
    *io_len += len;
    buf[*io_len] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Skips `__attribute__((...))`, `__declspec(...)`, `_Pragma(...)`,
 * `_Alignas(...)`, or `__aligned(...)` at index `*io_idx`.
 *
 * @param[in] toks Array of token pointers.
 * @param[in] n Number of tokens.
 * @param[in,out] io_idx Current index; advanced past attribute if matched.
 * @param[out] out_skipped Receives 1 if an attribute was skipped, else 0.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_skip_attr(const cdd_token_t *const *toks, size_t n,
                                   size_t *io_idx, int *out_skipped) {
  static const char *const k_attrs[] = {"__attribute__", "__attribute",
                                        "__declspec",    "_Pragma",
                                        "_Alignas",      "__aligned"};
  size_t i = *io_idx;
  int m = 0;
  cdd_c_error_t rc;
  *out_skipped = 0;
  rc = sem_tok_in_table(toks[i], k_attrs, sizeof(k_attrs) / sizeof(k_attrs[0]),
                        &m);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (m) {
    i++;
    if (i < n && toks[i]->kind == CDD_TOKEN_LPAREN) {
      int depth = 0;
      for (; i < n; i++) {
        if (toks[i]->kind == CDD_TOKEN_LPAREN)
          depth++;
        else if (toks[i]->kind == CDD_TOKEN_RPAREN) {
          depth--;
          if (depth == 0) {
            i++;
            break;
          }
        }
      }
    }
    *io_idx = i;
    *out_skipped = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a constant integer/char/enum enumerator value expression.
 *
 * @param[in] env Active scope environment for prior enum constant lookup.
 * @param[in] toks Token pointer slice of the enumerator value expression.
 * @param[in] n Number of tokens in slice.
 * @param[out] out_val Evaluated integer value.
 * @param[out] out_ok Receives 1 if evaluated, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_eval_enum_expr(cdd_cst_scope_env_t *env,
                                        const cdd_token_t *const *toks,
                                        size_t n, long *out_val, int *out_ok) {
  size_t i = 0;
  int neg = 0;
  int bitnot = 0;
  long raw_v = 0;
  int got_v = 0;
  const cdd_token_t *t;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = 0;
  *out_ok = 0;
  while (i < n && toks[i]->kind == CDD_TOKEN_LPAREN)
    i++;
  if (i < n && toks[i]->kind == CDD_TOKEN_MINUS) {
    neg = 1;
    i++;
  } else if (i < n && toks[i]->kind == CDD_TOKEN_PLUS) {
    i++;
  } else if (i < n && toks[i]->kind == CDD_TOKEN_TILDE) {
    bitnot = 1;
    i++;
  }
  while (i < n && toks[i]->kind == CDD_TOKEN_LPAREN)
    i++;
  if (i >= n)
    return CDD_C_SUCCESS;
  t = toks[i];
  if (t->kind == CDD_TOKEN_NUMBER && t->length < 60) {
    char buf[64];
    long v = 0;
    memcpy(buf, t->start, t->length);
    buf[t->length] = '\0';
    if (t->length > 2 && buf[0] == '0' && (buf[1] == 'b' || buf[1] == 'B')) {
      size_t k;
      for (k = 2; k < t->length && (buf[k] == '0' || buf[k] == '1'); k++) {
        v = (v << 1) | (long)(buf[k] - '0');
      }
    } else {
      v = strtol(buf, NULL, 0);
    }
    raw_v = v;
    got_v = 1;
  } else if (t->kind == CDD_TOKEN_CHAR && t->length >= 3) {
    long v = (unsigned char)t->start[1];
    if (t->start[1] == 92 && t->length >= 4) {
      char esc = (char)t->start[2];
      v = (esc == 'n') ? 10 : (esc == '0' ? 0 : (unsigned char)esc);
    }
    raw_v = v;
    got_v = 1;
  } else if (t->kind == CDD_TOKEN_IDENTIFIER && t->length < 120) {
    char id_buf[128];
    cdd_cst_symbol_t *sym = NULL;
    memcpy(id_buf, t->start, t->length);
    id_buf[t->length] = '\0';
    rc = sem_try_lookup_symbol(env, id_buf, CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sym) {
      raw_v = sym->enum_value;
      got_v = 1;
    }
  }
  if (got_v) {
    *out_val = neg ? -raw_v : (bitnot ? ~raw_v : raw_v);
    *out_ok = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Adds a symbol with an associated canonical C type string.
 *
 * @param[in,out] env Scope environment.
 * @param[in] name Non-empty symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[in] type_str Non-empty canonical C type string.
 * @param[in] decl_node Optional CST declaration node.
 * @param[out] out_sym Optional pointer receiving the created symbol.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t sem_register_typed_symbol(cdd_cst_scope_env_t *env,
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

static cdd_c_error_t
sem_record_fn_param_types(cdd_cst_scope_env_t *env, cdd_cst_symbol_t *fn_sym,
                          const cdd_token_t *const *param_toks, size_t n);

/**
 * @brief Parses declarators following a base type string (e.g. `int *a, b[4];`)
 * and registers either struct/union fields or scope variables/typedefs.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] base_type Non-empty base declaration-specifier type string.
 * @param[in] is_typedef Non-zero if `typedef` storage class was present.
 * @param[in,out] tag_owner Optional struct/union tag symbol when parsing
 * members.
 * @param[in] toks Declarator token array (up to `;`).
 * @param[in] n Number of tokens in `toks`.
 * @param[in] decl_node Optional CST declaration node.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
sem_parse_declarator_list(cdd_cst_scope_env_t *env, const char *base_type,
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
        rc = sem_skip_attr(toks, decl_end, &k, &skipped);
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
          rc = sem_tok_in_table(toks[k], k_quals,
                                sizeof(k_quals) / sizeof(k_quals[0]), &is_qual);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_qual) {
            int allow_emp = (k + 1 < decl_end &&
                             (toks[k + 1]->kind == CDD_TOKEN_IDENTIFIER ||
                              toks[k + 1]->kind == CDD_TOKEN_STAR));
            rc = sem_check_qual_macro(env, toks[k], allow_emp, &is_qm);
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
        rc = sem_buf_append_tok(full_type, sizeof(full_type), &fl, base_type,
                                strlen(base_type));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_fn_ptr) {
          rc =
              sem_buf_append_tok(full_type, sizeof(full_type), &fl, "(*)()", 5);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          for (p = 0; p < ptr_count; p++) {
            rc = sem_buf_append_tok(full_type, sizeof(full_type), &fl, "*", 1);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (has_arr) {
            rc = sem_buf_append_tok(full_type, sizeof(full_type), &fl,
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
          rc = sem_register_typed_symbol(env, id_name, sk, full_type, decl_node,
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
              rc = sem_record_fn_param_types(env, nsym, &toks[fn_lp + 1],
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
 * @brief Collects direct token children of a CST node into a small stack array.
 *
 * @param[in] node CST node whose direct token children to collect.
 * @param[out] out_toks Destination array of token pointers.
 * @param[in] cap Maximum capacity of `out_toks`.
 * @param[out] out_count Number of tokens collected.
 * @param[out] out_block First direct `CDD_CST_BLOCK` child if any.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t sem_collect_direct_tokens(cdd_cst_node_t *node,
                                               const cdd_token_t **out_toks,
                                               size_t cap, size_t *out_count,
                                               cdd_cst_node_t **out_block) {
  size_t i;
  size_t cnt = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_sem_fail_step > 0 && --g_cdd_sem_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_block = NULL;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *t = node->children[i].val.token;
      if (t->length > 0 && cnt < cap) {
        out_toks[cnt++] = t;
      }
    } else if (!*out_block &&
               node->children[i].val.node->kind == CDD_CST_BLOCK) {
      *out_block = node->children[i].val.node;
    }
  }
  *out_count = cnt;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses enum constant definitions inside an `enum { ... }` block.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] enum_block CST block node `{ A = 1, B, ... }`.
 * @param[in] decl_node Optional CST declaration node.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t sem_parse_enum_block(cdd_cst_scope_env_t *env,
                                          cdd_cst_node_t *enum_block,
                                          cdd_cst_node_t *decl_node) {
  const cdd_token_t *toks[256];
  size_t n = 0;
  size_t i;
  long next_val = 0;
  cdd_c_error_t rc;

  for (i = 0; i < enum_block->num_children; i++) {
    if (enum_block->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *t = enum_block->children[i].val.token;
      if (t->kind != CDD_TOKEN_LBRACE && t->kind != CDD_TOKEN_RBRACE &&
          n < 256) {
        toks[n++] = t;
      }
    } else {
      cdd_cst_node_t *sub = enum_block->children[i].val.node;
      cdd_cst_node_t *dummy = NULL;
      size_t sub_n = 0;
      rc = sem_collect_direct_tokens(sub, &toks[n], 256 - n, &sub_n, &dummy);
      if (rc != CDD_C_SUCCESS)
        return rc;
      n += sub_n;
    }
  }

  i = 0;
  while (i < n) {
    size_t comma = n;
    size_t eq = n;
    int depth = 0;
    size_t k;
    for (k = i; k < n; k++) {
      if (toks[k]->kind == CDD_TOKEN_LPAREN)
        depth++;
      else if (toks[k]->kind == CDD_TOKEN_RPAREN && depth > 0)
        depth--;
      else if (depth == 0) {
        if (toks[k]->kind == CDD_TOKEN_COMMA) {
          comma = k;
          break;
        }
        if (toks[k]->kind == CDD_TOKEN_ASSIGN && eq == n)
          eq = k;
      }
    }
    if (toks[i]->kind == CDD_TOKEN_IDENTIFIER && toks[i]->length < 120) {
      char ename[128];
      cdd_cst_symbol_t *esym = NULL;
      memcpy(ename, toks[i]->start, toks[i]->length);
      ename[toks[i]->length] = '\0';
      if (eq < comma && eq + 1 < comma) {
        long eval_v = 0;
        int ok = 0;
        rc = sem_eval_enum_expr(env, &toks[eq + 1], comma - (eq + 1), &eval_v,
                                &ok);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ok)
          next_val = eval_v;
      }
      rc = sem_register_typed_symbol(env, ename, CDD_CST_SYMBOL_ENUM_CONSTANT,
                                     "int", decl_node, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      esym->enum_value = next_val;
      esym->has_enum_value = 1;
      next_val++;
    }
    if (comma >= n)
      break;
    i = comma + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts base type specifiers from `toks[0..n)` and returns the index
 * where the declarator begins.
 *
 * @param[in] env Scope environment for typedef disambiguation.
 * @param[in] toks Array of statement tokens.
 * @param[in] n Number of tokens.
 * @param[out] out_is_typedef Receives 1 if `typedef` was present.
 * @param[out] out_base_type Buffer receiving canonical base type string.
 * @param[in] base_cap Capacity of `out_base_type`.
 * @param[out] out_decl_start Index of first declarator token.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
sem_extract_decl_specs(cdd_cst_scope_env_t *env, const cdd_token_t *const *toks,
                       size_t n, int *out_is_typedef, char *out_base_type,
                       size_t base_cap, size_t *out_decl_start) {
  static const char *const k_storage[] = {"extern",
                                          "static",
                                          "auto",
                                          "register",
                                          "inline",
                                          "__inline",
                                          "__inline__",
                                          "__forceinline",
                                          "_Noreturn",
                                          "__extension__",
                                          "_Thread_local",
                                          "thread_local",
                                          "__thread",
                                          "constexpr",
                                          "ALWAYS_INLINE",
                                          "NOINLINE",
                                          "FAST_FUNC",
                                          "INLINE",
                                          "EXTERNALLY_VISIBLE",
                                          "MAIN_EXTERNALLY_VISIBLE",
                                          "INIT_FUNC",
                                          "RETURNS_MALLOC",
                                          "WINAPI",
                                          "WSAAPI",
                                          "STDCALL",
                                          "CDECL",
                                          "__stdcall",
                                          "__cdecl",
                                          "__fastcall",
                                          "C_CDD_EXPORT",
                                          "REDISMODULE_API",
                                          "LIBVALKEY_API",
                                          "LUA_API",
                                          "LUAI_FUNC",
                                          "ffc_inline",
                                          "EXTERN",
                                          "STATIC",
                                          "ARCHIVE_DECL",
                                          "ZEXTERN",
                                          "ZEXPORT",
                                          "__pure",
                                          "__pure2",
                                          "__unused",
                                          "__dead2",
                                          "_GL_ATTRIBUTE_PURE",
                                          "_GL_ATTRIBUTE_CONST",
                                          "_GL_ATTRIBUTE_MALLOC",
                                          "_GL_INLINE",
                                          "_GL_EXTERN_INLINE",
                                          "ATTRIBUTE_MALLOC"};
  static const char *const k_aggr[] = {"union", "enum"};
  static const char *const k_quals[] = {
      "const",        "__const",  "__const__",  "volatile",     "__volatile",
      "__volatile__", "restrict", "__restrict", "__restrict__", "_Atomic"};
  static const char *const k_multi_nouns[] = {"unsigned", "signed", "long",
                                              "short",    "char",   "double"};
  static const char *const k_single_nouns[] = {"void",
                                               "float",
                                               "_Bool",
                                               "bool",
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
                                               "cdd_int128_t",
                                               "cdd_uint128_t",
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
                                               "regoff_t",
                                               "atomic_bool",
                                               "atomic_char",
                                               "atomic_schar",
                                               "atomic_uchar",
                                               "atomic_short",
                                               "atomic_ushort",
                                               "atomic_int",
                                               "atomic_uint",
                                               "atomic_long",
                                               "atomic_ulong",
                                               "atomic_llong",
                                               "atomic_ullong",
                                               "atomic_size_t",
                                               "atomic_ptrdiff_t",
                                               "atomic_intptr_t",
                                               "atomic_uintptr_t",
                                               "atomic_intmax_t",
                                               "atomic_uintmax_t",
                                               "atomic_int_least8_t",
                                               "atomic_uint_least8_t",
                                               "atomic_int_least16_t",
                                               "atomic_uint_least16_t",
                                               "atomic_int_least32_t",
                                               "atomic_uint_least32_t",
                                               "atomic_int_least64_t",
                                               "atomic_uint_least64_t",
                                               "atomic_flag"};
  size_t i = 0;
  size_t blen = 0;
  int have_type_noun = 0;
  cdd_c_error_t rc;

  *out_is_typedef = 0;
  out_base_type[0] = '\0';
  *out_decl_start = 0;

  while (i < n) {
    const cdd_token_t *t = toks[i];
    int skipped = 0;
    int m = 0;

    rc = sem_skip_attr(toks, n, &i, &skipped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped)
      continue;

    if (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) {
      *out_is_typedef = 1;
      i++;
      continue;
    }
    rc = sem_tok_in_table(t, k_storage,
                          sizeof(k_storage) / sizeof(k_storage[0]), &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!m && t->kind == CDD_TOKEN_IDENTIFIER) {
      int allow_emp =
          (i + 1 < n && (toks[i + 1]->kind == CDD_TOKEN_IDENTIFIER ||
                         toks[i + 1]->kind == CDD_TOKEN_STAR ||
                         toks[i + 1]->kind == CDD_TOKEN_KEYWORD_INT ||
                         toks[i + 1]->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                         toks[i + 1]->kind == CDD_TOKEN_LPAREN));
      rc = sem_check_qual_macro(env, t, allow_emp, &m);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (m) {
      i++;
      if (t->length == 6 && memcmp(t->start, "extern", 6) == 0 && i < n &&
          toks[i]->kind == CDD_TOKEN_STRING) {
        i++;
      }
      continue;
    }

    rc = sem_tok_in_table(t, k_aggr, sizeof(k_aggr) / sizeof(k_aggr[0]), &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_KEYWORD_STRUCT || m) {
      rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                              (const char *)t->start, t->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      i++;
      if (i < n && toks[i]->kind == CDD_TOKEN_IDENTIFIER) {
        rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                                (const char *)toks[i]->start, toks[i]->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i++;
      }
      have_type_noun = 1;
      continue;
    }

    if (t->kind == CDD_TOKEN_KEYWORD_INT ||
        t->kind == CDD_TOKEN_KEYWORD___INT128 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL32 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL64 ||
        t->kind == CDD_TOKEN_KEYWORD__DECIMAL128 ||
        t->kind == CDD_TOKEN_KEYWORD___FP16 ||
        t->kind == CDD_TOKEN_KEYWORD__FLOAT16 ||
        t->kind == CDD_TOKEN_KEYWORD___BF16) {
      rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                              (const char *)t->start, t->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      have_type_noun = 1;
      i++;
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      int is_at_lp = (t->length == 7 && memcmp(t->start, "_Atomic", 7) == 0 &&
                      i + 2 < n && toks[i + 1]->kind == CDD_TOKEN_LPAREN);
      if (!is_at_lp) {
        rc = sem_tok_in_table(t, k_quals, sizeof(k_quals) / sizeof(k_quals[0]),
                              &m);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (m) {
          rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                                  (const char *)t->start, t->length);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i++;
          continue;
        }
      }
      rc = sem_tok_in_table(t, k_multi_nouns,
                            sizeof(k_multi_nouns) / sizeof(k_multi_nouns[0]),
                            &m);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!m && !have_type_noun) {
        rc = sem_tok_in_table(
            t, k_single_nouns,
            sizeof(k_single_nouns) / sizeof(k_single_nouns[0]), &m);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (m) {
        rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                                (const char *)t->start, t->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        have_type_noun = 1;
        i++;
        continue;
      }
      if (!have_type_noun && t->length < 120) {
        char tname[128];
        cdd_cst_symbol_t *tsym = NULL;
        memcpy(tname, t->start, t->length);
        tname[t->length] = '\0';
        rc = sem_try_lookup_symbol(env, tname, CDD_CST_SYMBOL_TYPEDEF, &tsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tsym && tsym->kind == CDD_CST_SYMBOL_TYPEDEF) {
          rc = sem_buf_append_tok(out_base_type, base_cap, &blen, tname,
                                  t->length);
          if (rc != CDD_C_SUCCESS)
            return rc;
          have_type_noun = 1;
          i++;
          continue;
        }
      }

      /* Parameterized attribute/wrapper macros (`ALIGNED(16) char *p`,
         `LZMA_API(int) lzma_code(...)`, `NCURSES_EXPORT(char *) fn(...)`) */
      if (!have_type_noun && i + 2 < n &&
          toks[i + 1]->kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 1;
        int pd = 0;
        for (; rp < n; rp++) {
          if (toks[rp]->kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp]->kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
        }
        if (rp < n) {
          /* If another type noun follows `)`, `MACRO(...)` is an attribute like
             `ALIGNED(16)` — skip it. Otherwise unwrap `MACRO(type)`! */
          if (!is_at_lp && rp + 1 < n) {
            int sub_td = 0;
            char sub_ty[128];
            size_t sub_ds = 0;
            rc = sem_extract_decl_specs(env, &toks[rp + 1], n - (rp + 1),
                                        &sub_td, sub_ty, sizeof(sub_ty),
                                        &sub_ds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sub_ty[0] != '\0') {
              i = rp + 1;
              continue;
            }
          }
          {
            int in_td = 0;
            char in_ty[128];
            size_t in_ds = 0;
            size_t ik;
            rc = sem_extract_decl_specs(env, &toks[i + 2], rp - (i + 2), &in_td,
                                        in_ty, sizeof(in_ty), &in_ds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (in_ty[0] != '\0') {
              if (is_at_lp) {
                rc = sem_buf_append_tok(out_base_type, base_cap, &blen,
                                        "_Atomic", 7);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              rc = sem_buf_append_tok(out_base_type, base_cap, &blen, in_ty,
                                      strlen(in_ty));
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (ik = i + 2 + in_ds; ik < rp; ik++) {
                if (toks[ik]->kind == CDD_TOKEN_STAR) {
                  rc = sem_buf_append_tok(out_base_type, base_cap, &blen, "*",
                                          1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              have_type_noun = 1;
              i = rp + 1;
              continue;
            }
          }
        }
      }

      /* Multi-token lookahead: skip unknown leading macro qualifiers
         (`MY_API const char *fn(...)`) when a valid type noun follows before
         declarator punctuation. */
      if (!have_type_noun && i + 1 < n &&
          toks[i + 1]->kind != CDD_TOKEN_LPAREN &&
          toks[i + 1]->kind != CDD_TOKEN_LBRACKET &&
          toks[i + 1]->kind != CDD_TOKEN_ASSIGN &&
          toks[i + 1]->kind != CDD_TOKEN_COMMA &&
          toks[i + 1]->kind != CDD_TOKEN_SEMICOLON &&
          toks[i + 1]->kind != CDD_TOKEN_STAR) {
        size_t lk;
        int later_noun = 0;
        for (lk = i + 1; lk < n && !later_noun; lk++) {
          const cdd_token_t *lt = toks[lk];
          if (lt->kind == CDD_TOKEN_LPAREN || lt->kind == CDD_TOKEN_LBRACKET ||
              lt->kind == CDD_TOKEN_ASSIGN || lt->kind == CDD_TOKEN_COMMA ||
              lt->kind == CDD_TOKEN_SEMICOLON || lt->kind == CDD_TOKEN_STAR) {
            break;
          }
          if (lt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
              lt->kind == CDD_TOKEN_KEYWORD_INT ||
              lt->kind == CDD_TOKEN_KEYWORD___INT128) {
            later_noun = 1;
          } else if (lt->kind == CDD_TOKEN_IDENTIFIER) {
            rc = sem_tok_in_table(
                lt, k_aggr, sizeof(k_aggr) / sizeof(k_aggr[0]), &later_noun);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!later_noun) {
              rc = sem_tok_in_table(lt, k_multi_nouns,
                                    sizeof(k_multi_nouns) /
                                        sizeof(k_multi_nouns[0]),
                                    &later_noun);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!later_noun) {
              rc = sem_tok_in_table(lt, k_single_nouns,
                                    sizeof(k_single_nouns) /
                                        sizeof(k_single_nouns[0]),
                                    &later_noun);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!later_noun && lt->length < 120) {
              char lnm[128];
              cdd_cst_symbol_t *ltsym = NULL;
              memcpy(lnm, lt->start, lt->length);
              lnm[lt->length] = '\0';
              rc = sem_try_lookup_symbol(env, lnm, CDD_CST_SYMBOL_TYPEDEF,
                                         &ltsym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ltsym)
                later_noun = 1;
            }
          }
        }
        if (later_noun) {
          i++;
          continue;
        }
      }
    }
    break;
  }

  if (!have_type_noun) {
    out_base_type[0] = '\0';
  }
  *out_decl_start = i;
  return CDD_C_SUCCESS;
}

static cdd_c_error_t sem_analyze_aggregate_into(
    cdd_cst_scope_env_t *env, cdd_cst_node_t *node,
    cdd_cst_node_t *trailing_node, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx, int *out_consumed_next);

/**
 * @brief Classifies pre-`{` tokens of a candidate aggregate declaration.
 *
 * @param[in] pre_toks Tokens preceding the `{ ... }` block.
 * @param[in] n_pre Number of tokens in `pre_toks`.
 * @param[out] out_is_typedef Receives 1 if `typedef` was present, else 0.
 * @param[out] out_agg_kind Receives -1 if function `(`, 0 if none, 1 struct,
 * 2 union, 3 enum.
 * @param[out] out_tag Buffer receiving explicit tag identifier (empty if anon).
 * @param[in] tag_cap Capacity of `out_tag`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t sem_classify_agg_header(const cdd_token_t *const *pre_toks,
                                             size_t n_pre, int *out_is_typedef,
                                             int *out_agg_kind, char *out_tag,
                                             size_t tag_cap) {
  size_t i;
  cdd_c_error_t rc;

  *out_is_typedef = 0;
  *out_agg_kind = 0;
  out_tag[0] = '\0';

  for (i = 0; i < n_pre; i++) {
    int skipped = 0;
    rc = sem_skip_attr(pre_toks, n_pre, &i, &skipped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped) {
      i--;
      continue;
    }
    if (pre_toks[i]->kind == CDD_TOKEN_LPAREN) {
      *out_agg_kind = -1;
      return CDD_C_SUCCESS;
    }
    if (pre_toks[i]->length == 7 &&
        memcmp(pre_toks[i]->start, "typedef", 7) == 0) {
      *out_is_typedef = 1;
    } else if (pre_toks[i]->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (pre_toks[i]->length == 5 &&
                memcmp(pre_toks[i]->start, "union", 5) == 0) ||
               (pre_toks[i]->length == 4 &&
                memcmp(pre_toks[i]->start, "enum", 4) == 0)) {
      if (pre_toks[i]->kind == CDD_TOKEN_KEYWORD_STRUCT)
        *out_agg_kind = 1;
      else if (pre_toks[i]->length == 5)
        *out_agg_kind = 2;
      else
        *out_agg_kind = 3;
      if (i + 1 < n_pre && pre_toks[i + 1]->kind == CDD_TOKEN_IDENTIFIER) {
        size_t max_l = tag_cap - 1;
        size_t nl =
            pre_toks[i + 1]->length < max_l ? pre_toks[i + 1]->length : max_l;
        memcpy(out_tag, pre_toks[i + 1]->start, nl);
        out_tag[nl] = '\0';
        i++;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses all member declarations inside a `struct` or `union` block into
 * `tag_sym->fields`.
 *
 * @param[in,out] env Active scope environment.
 * @param[in,out] tag_sym Struct or union tag symbol.
 * @param[in] body_block CST block node `{ ... }` of the struct/union.
 * @param[in,out] ctx Semantic scan state.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
sem_parse_record_fields(cdd_cst_scope_env_t *env, cdd_cst_symbol_t *tag_sym,
                        cdd_cst_node_t *body_block,
                        struct cdd_semantic_scan_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0; i < body_block->num_children; i++) {
    if (body_block->children[i].kind == CDD_CST_CHILD_NODE) {
      cdd_cst_node_t *mem_node = body_block->children[i].val.node;
      const cdd_token_t *mtoks[64] = {0};
      size_t mn = 0;
      cdd_cst_node_t *sub_blk = NULL;
      int is_td = 0;
      char btype[128];
      size_t dstart = 0;

      rc = sem_collect_direct_tokens(mem_node, mtoks, 64, &mn, &sub_blk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sub_blk != NULL) {
        cdd_cst_node_t *trail_cand = NULL;
        int consumed_next = 0;
        if (i + 1 < body_block->num_children &&
            body_block->children[i + 1].kind == CDD_CST_CHILD_NODE) {
          const cdd_token_t *ntoks[64] = {0};
          size_t nmn = 0;
          cdd_cst_node_t *nsub = NULL;
          int ntd = 0;
          char nbty[128];
          size_t nds = 0;
          rc = sem_collect_direct_tokens(body_block->children[i + 1].val.node,
                                         ntoks, 64, &nmn, &nsub);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = sem_extract_decl_specs(env, ntoks, nmn, &ntd, nbty, sizeof(nbty),
                                      &nds);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nsub == NULL && nbty[0] == '\0') {
            trail_cand = body_block->children[i + 1].val.node;
          }
        }
        rc = sem_analyze_aggregate_into(env, mem_node, trail_cand, tag_sym, ctx,
                                        &consumed_next);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (consumed_next > 0)
          i++;
        continue;
      }
      rc = sem_extract_decl_specs(env, mtoks, mn, &is_td, btype, sizeof(btype),
                                  &dstart);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (btype[0] == '\0' && mn >= 3 &&
          mtoks[0]->kind == CDD_TOKEN_IDENTIFIER &&
          (mtoks[1]->kind == CDD_TOKEN_STAR ||
           mtoks[1]->kind == CDD_TOKEN_IDENTIFIER)) {
        size_t bl = 0;
        rc =
            sem_buf_append_tok(btype, sizeof(btype), &bl,
                               (const char *)mtoks[0]->start, mtoks[0]->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        dstart = 1;
      }
      if (btype[0] != '\0' && dstart < mn) {
        rc = sem_parse_declarator_list(env, btype, 0, tag_sym, &mtoks[dstart],
                                       mn - dstart, NULL);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Registers an aggregate tag, its member fields or enumerators, and any
 * trailing declarators/typedefs.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] is_typedef Non-zero if `typedef` storage class was present.
 * @param[in] agg_kind 1 for struct, 2 for union, 3 for enum.
 * @param[in] raw_tag Explicit tag name, or empty string for unnamed aggregate.
 * @param[in] body_block CST block node `{ ... }` of the aggregate.
 * @param[in] post_toks Trailing declarator tokens following `}`.
 * @param[in] n_post Number of tokens in `post_toks`.
 * @param[in] rec_decl Optional CST declaration node.
 * @param[in,out] field_owner Optional parent struct/union symbol for nested
 * member aggregates.
 * @param[in,out] ctx Semantic scan state.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t sem_register_aggregate_body(
    cdd_cst_scope_env_t *env, int is_typedef, int agg_kind, const char *raw_tag,
    cdd_cst_node_t *body_block, const cdd_token_t *const *post_toks,
    size_t n_post, cdd_cst_node_t *rec_decl, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx) {
  char tag_name[128];
  char full_tag_type[160];
  cdd_cst_symbol_t *tag_sym = NULL;
  cdd_c_error_t rc;

  if (raw_tag[0] == '\0') {
    CDD_SNPRINTF(tag_name, sizeof(tag_name), "__cdd_anon_tag_%d",
                 ctx->anon_tag_seq++);
  } else {
    CDD_SNPRINTF(tag_name, sizeof(tag_name), "%s", raw_tag);
  }

  if (agg_kind == 3) {
    rc = sem_register_typed_symbol(env, tag_name, CDD_CST_SYMBOL_ENUM_TAG,
                                   "int", rec_decl, &tag_sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = sem_parse_enum_block(env, body_block, rec_decl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (raw_tag[0] == '\0') {
      CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "int");
    } else {
      CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "enum %s", tag_name);
    }
  } else {
    int is_union = (agg_kind == 2);
    enum cdd_cst_symbol_kind_t tkind =
        is_union ? CDD_CST_SYMBOL_UNION_TAG : CDD_CST_SYMBOL_STRUCT_TAG;
    CDD_SNPRINTF(full_tag_type, sizeof(full_tag_type), "%s %s",
                 is_union ? "union" : "struct", tag_name);
    rc = sem_register_typed_symbol(env, tag_name, tkind, full_tag_type,
                                   rec_decl, &tag_sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = sem_parse_record_fields(env, tag_sym, body_block, ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  {
    cdd_cst_field_info_t *prev_tail = field_owner ? field_owner->fields : NULL;
    while (prev_tail && prev_tail->next)
      prev_tail = prev_tail->next;
    if (n_post > 0) {
      rc = sem_parse_declarator_list(env, full_tag_type,
                                     field_owner ? 0 : is_typedef, field_owner,
                                     post_toks, n_post, rec_decl);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (field_owner != NULL && agg_kind != 3 &&
        (raw_tag[0] == '\0' || strncmp(raw_tag, "_cdd_anon_", 10) == 0 ||
         strncmp(raw_tag, "__cdd_anon_tag_", 15) == 0) &&
        tag_sym->fields != NULL &&
        (prev_tail ? prev_tail->next : field_owner->fields) == NULL) {
      rc = cdd_cst_symbol_add_field(field_owner, "", full_tag_type, 0, 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Analyzes a `struct`/`union`/`enum` aggregate declaration (optionally
 * split across `node` and `trailing_node` by the CST parser).
 *
 * @param[in,out] env Active scope environment.
 * @param[in] node CST node holding the aggregate specifier and `{ ... }` block.
 * @param[in] trailing_node Optional sibling CST node holding post-`}` tokens.
 * @param[in,out] field_owner Optional parent struct/union symbol for nested
 * aggregates.
 * @param[in,out] ctx Semantic scan state.
 * @param[out] out_consumed_next Receives 1 if `trailing_node` was consumed, -1
 * if function header.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t sem_analyze_aggregate_into(
    cdd_cst_scope_env_t *env, cdd_cst_node_t *node,
    cdd_cst_node_t *trailing_node, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx, int *out_consumed_next) {
  const cdd_token_t *pre_toks[32];
  const cdd_token_t *post_toks[64];
  size_t n_pre = 0;
  size_t n_post = 0;
  cdd_cst_node_t *body_block = NULL;
  size_t i;
  int seen_block = 0;
  int is_typedef = 0;
  int agg_kind = 0;
  char tag_name[121];
  cdd_cst_node_t *rec_decl = ctx->is_external ? NULL : node;
  cdd_c_error_t rc;

  *out_consumed_next = 0;

  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      if (node->children[i].val.node->kind == CDD_CST_BLOCK && !seen_block) {
        body_block = node->children[i].val.node;
        seen_block = 1;
      }
    } else {
      cdd_token_t *t = node->children[i].val.token;
      if (t->length == 0)
        continue;
      if (!seen_block) {
        if (n_pre < 32)
          pre_toks[n_pre++] = t;
      } else if (n_post < 64) {
        post_toks[n_post++] = t;
      }
    }
  }

  rc = sem_classify_agg_header(pre_toks, n_pre, &is_typedef, &agg_kind,
                               tag_name, sizeof(tag_name));
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (agg_kind < 0) {
    *out_consumed_next = -1;
    return CDD_C_SUCCESS;
  }
  if (agg_kind == 0)
    return CDD_C_SUCCESS;

  if (n_post == 0 && trailing_node && trailing_node->kind == CDD_CST_UNKNOWN) {
    cdd_cst_node_t *dummy_blk = NULL;
    rc = sem_collect_direct_tokens(trailing_node, post_toks, 64, &n_post,
                                   &dummy_blk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_consumed_next = 1;
  }

  return sem_register_aggregate_body(env, is_typedef, agg_kind, tag_name,
                                     body_block, post_toks, n_post, rec_decl,
                                     field_owner, ctx);
}

/**
 * @brief Records formal parameter canonical C types onto `fn_sym->fields` for
 * both named and unnamed function prototype/definition parameter lists.
 *
 * @param[in,out] env Active scope environment.
 * @param[in,out] fn_sym Function symbol receiving parameter entries.
 * @param[in] param_toks Tokens inside outer `( ... )` of function signature.
 * @param[in] n Number of tokens in `param_toks`.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t
sem_record_fn_param_types(cdd_cst_scope_env_t *env, cdd_cst_symbol_t *fn_sym,
                          const cdd_token_t *const *param_toks, size_t n) {
  static const char *const k_quals[] = {"const", "volatile", "restrict",
                                        "__restrict"};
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
    char ptype[256];
    char pname[128];
    size_t dstart = 0;
    size_t plen = 0;
    int ptr_cnt = 0;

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
    if (param_toks[pos]->kind == CDD_TOKEN_DOT)
      break;

    rc = sem_extract_decl_specs(env, &param_toks[pos], comma - pos, &is_td,
                                btype, sizeof(btype), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (btype[0] == '\0' && param_toks[pos]->kind == CDD_TOKEN_IDENTIFIER) {
      size_t bl = 0;
      rc = sem_buf_append_tok(btype, sizeof(btype), &bl,
                              (const char *)param_toks[pos]->start,
                              param_toks[pos]->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      dstart = 1;
    }
    if (btype[0] != '\0') {
      int p;
      int pdep = 0;
      pname[0] = '\0';
      ptype[0] = '\0';
      for (k = pos + dstart; k < comma; k++) {
        enum cdd_token_kind_t tk = param_toks[k]->kind;
        if (tk == CDD_TOKEN_LPAREN)
          pdep++;
        else if (tk == CDD_TOKEN_RPAREN && pdep > 0)
          pdep--;
        else if (pdep == 0) {
          if (tk == CDD_TOKEN_STAR) {
            ptr_cnt++;
          } else if (tk == CDD_TOKEN_LBRACKET) {
            ptr_cnt++;
            while (k < comma && param_toks[k]->kind != CDD_TOKEN_RBRACKET)
              k++;
          } else if (tk == CDD_TOKEN_IDENTIFIER) {
            int is_q = 0;
            rc = sem_tok_in_table(param_toks[k], k_quals,
                                  sizeof(k_quals) / sizeof(k_quals[0]), &is_q);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_q) {
              size_t nl =
                  param_toks[k]->length < 127 ? param_toks[k]->length : 127;
              memcpy(pname, param_toks[k]->start, nl);
              pname[nl] = '\0';
            }
          }
        }
      }
      rc =
          sem_buf_append_tok(ptype, sizeof(ptype), &plen, btype, strlen(btype));
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (p = 0; p < ptr_cnt; p++) {
        rc = sem_buf_append_tok(ptype, sizeof(ptype), &plen, "*", 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = cdd_cst_symbol_add_field(fn_sym, pname, ptype, 0, 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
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

    rc = sem_extract_decl_specs(env, &param_toks[pos], comma - pos, &is_td,
                                btype, sizeof(btype), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (btype[0] != '\0' && pos + dstart < comma) {
      rc = sem_parse_declarator_list(env, btype, 0, NULL,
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
 * @brief Attempts to recognize a function definition signature in
 * `ftoks[0..fn)` and register its `CDD_CST_SYMBOL_FUNCTION` symbol.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] ftoks Pre-body signature tokens.
 * @param[in] fn Number of tokens in `ftoks`.
 * @param[in] decl_node Optional CST declaration node.
 * @param[out] out_is_fn Receives 1 if a real function header was registered.
 * @param[out] out_lparen Receives index of `(` opening parameter list.
 * @param[out] out_rparen Receives index of matching `)`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
sem_try_register_fn_tokens(cdd_cst_scope_env_t *env,
                           const cdd_token_t *const *ftoks, size_t fn,
                           cdd_cst_node_t *decl_node, int *out_is_fn,
                           size_t *out_lparen, size_t *out_rparen) {
  size_t lparen_idx = 0;
  size_t rparen_idx = 0;
  int is_real_fn = 0;
  cdd_c_error_t rc;

  *out_is_fn = 0;
  *out_lparen = 0;
  *out_rparen = 0;

  if (fn >= 3) {
    int is_ctrl = 0;
    int has_eq = 0;
    size_t k;
    rc = sem_is_control_kw(ftoks[0], &is_ctrl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = 0; k < fn; k++) {
      if (ftoks[k]->kind == CDD_TOKEN_ASSIGN) {
        has_eq = 1;
        break;
      }
    }
    if (!is_ctrl && !has_eq) {
      for (k = 0; k < fn; k++) {
        int is_sk = 0;
        rc = sem_skip_attr(ftoks, fn, &k, &is_sk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_sk) {
          k--;
          continue;
        }
        if (ftoks[k]->kind == CDD_TOKEN_LPAREN) {
          int depth = 0;
          size_t m;
          size_t cand_rp = 0;
          int prev_is_id =
              (k > 0 && ftoks[k - 1]->kind == CDD_TOKEN_IDENTIFIER);
          for (m = k; m < fn; m++) {
            if (ftoks[m]->kind == CDD_TOKEN_LPAREN)
              depth++;
            else if (ftoks[m]->kind == CDD_TOKEN_RPAREN) {
              depth--;
              if (depth == 0) {
                cand_rp = m;
                break;
              }
            }
          }
          if (cand_rp > k) {
            if (prev_is_id) {
              lparen_idx = k;
              rparen_idx = cand_rp;
              is_real_fn = 1;
            }
            k = cand_rp;
          }
        }
      }
    }
  }
  if (is_real_fn) {
    int is_td = 0;
    char ret_type[128];
    size_t dstart = 0;
    size_t k;
    size_t rlen;
    char fname[128];
    size_t fnl;

    rc = sem_extract_decl_specs(env, ftoks, lparen_idx - 1, &is_td, ret_type,
                                sizeof(ret_type), &dstart);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ret_type[0] == '\0') {
      CDD_SNPRINTF(ret_type, sizeof(ret_type), "int");
    }
    rlen = strlen(ret_type);
    {
      static const char *const k_post_cvr[] = {
          "const",        "__const",  "__const__",  "volatile",    "__volatile",
          "__volatile__", "restrict", "__restrict", "__restrict__"};
      int saw_ptr = (strchr(ret_type, '*') != NULL);
      for (k = dstart; k < lparen_idx - 1; k++) {
        int is_sk = 0;
        rc = sem_skip_attr(ftoks, lparen_idx - 1, &k, &is_sk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_sk) {
          k--;
          continue;
        }
        if (ftoks[k]->kind == CDD_TOKEN_STAR) {
          rc = sem_buf_append_tok(ret_type, sizeof(ret_type), &rlen, "*", 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          saw_ptr = 1;
        } else if (saw_ptr && ftoks[k]->kind == CDD_TOKEN_IDENTIFIER) {
          int is_cvr = 0;
          rc = sem_tok_in_table(ftoks[k], k_post_cvr,
                                sizeof(k_post_cvr) / sizeof(k_post_cvr[0]),
                                &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cvr) {
            rc = sem_buf_append_tok(ret_type, sizeof(ret_type), &rlen,
                                    (const char *)ftoks[k]->start,
                                    ftoks[k]->length);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
    fnl = ftoks[lparen_idx - 1]->length < 127 ? ftoks[lparen_idx - 1]->length
                                              : 127;
    memcpy(fname, ftoks[lparen_idx - 1]->start, fnl);
    fname[fnl] = '\0';
    {
      cdd_cst_symbol_t *fsym = NULL;
      rc = sem_register_typed_symbol(env, fname, CDD_CST_SYMBOL_FUNCTION,
                                     ret_type, decl_node, &fsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rparen_idx > lparen_idx + 1) {
        rc = sem_record_fn_param_types(env, fsym, &ftoks[lparen_idx + 1],
                                       rparen_idx - lparen_idx - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    *out_is_fn = 1;
    *out_lparen = lparen_idx;
    *out_rparen = rparen_idx;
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
        rc = sem_collect_direct_tokens(ch, ctoks, 16, &cn, &cblk);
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
                rc = sem_tok_in_table(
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
          rc = sem_analyze_aggregate_into(env, ch, next_sib, NULL, ctx,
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
      rc = sem_collect_direct_tokens(node, ftoks, 128, &fn, &fblk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (fn == 2 && ftoks[0]->length == 6 &&
          memcmp(ftoks[0]->start, "extern", 6) == 0 &&
          ftoks[1]->kind == CDD_TOKEN_STRING && fblk) {
        return sem_analyze_children_in_scope(env, fblk, ctx, bind_ast);
      }
      rc = sem_try_register_fn_tokens(env, ftoks, fn,
                                      ctx->is_external ? NULL : node,
                                      &is_real_fn, &lparen_idx, &rparen_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_real_fn && fn > 1 && ftoks[fn - 1]->kind == CDD_TOKEN_ASSIGN) {
        int is_td = 0;
        char btype[128];
        size_t dstart = 0;
        if (ftoks[0]->kind == CDD_TOKEN_COMMA &&
            ctx->last_brace_btype[0] != '\0') {
          return sem_parse_declarator_list(env, ctx->last_brace_btype, 0, NULL,
                                           &ftoks[1], fn - 1,
                                           ctx->is_external ? NULL : node);
        }
        rc = sem_extract_decl_specs(env, ftoks, fn, &is_td, btype,
                                    sizeof(btype), &dstart);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (btype[0] != '\0') {
          CDD_SNPRINTF(ctx->last_brace_btype, sizeof(ctx->last_brace_btype),
                       "%s", btype);
          return sem_parse_declarator_list(env, btype, is_td, NULL,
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
          rc = sem_extract_decl_specs(env, &ftoks[2], semi - 2, &is_td, btype,
                                      sizeof(btype), &dstart);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (btype[0] != '\0' && 2 + dstart < semi) {
            rc = cdd_cst_scope_enter(env, CDD_CST_SCOPE_BLOCK);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (bind_ast)
              env->current_scope->ast_node = node;
            entered_scope = 1;
            rc = sem_parse_declarator_list(env, btype, 0, NULL,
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
                rc = sem_classify_agg_header(utoks, un, &agg_td, &agg_kind,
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
                  rc = sem_register_aggregate_body(env, agg_td, agg_kind,
                                                   agg_tag, blk_ch, post_toks,
                                                   n_post, rec_decl, NULL, ctx);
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
                rc = sem_try_register_fn_tokens(env, utoks, un, rec_decl,
                                                &is_fn, &lp_i, &rp_i);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ci++;
                rc = analyze_node_ctx(env, blk_ch, ctx, bind_ast);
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
            rc = sem_is_control_kw(utoks[0], &is_ctrl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_ctrl) {
              int is_td = 0;
              char btype[128];
              size_t dstart = 0;
              rc = sem_extract_decl_specs(env, utoks, un, &is_td, btype,
                                          sizeof(btype), &dstart);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (btype[0] != '\0') {
                rc = sem_parse_declarator_list(env, btype, is_td, NULL,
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
      rc = sem_collect_direct_tokens(node, utoks, 128, &un, &ublk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (ui = 0; ui < un; ui++) {
        if (utoks[ui]->kind == CDD_TOKEN_ASSIGN)
          has_eq_u = 1;
      }
      if (un > 0 && (!ublk || has_eq_u)) {
        rc = sem_is_control_kw(utoks[0], &is_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ctrl) {
          int is_td = 0;
          char btype[128];
          size_t dstart = 0;
          rc = sem_extract_decl_specs(env, utoks, un, &is_td, btype,
                                      sizeof(btype), &dstart);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (btype[0] != '\0' && dstart < un) {
            rc = sem_parse_declarator_list(env, btype, is_td, NULL,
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

/*
 * @brief Build semantic scope and symbol information from a CST with optional
 * `-I` include directory header pre-scanning.
 *
 * @param[in,out] tree The CST tree to analyze.
 * @param[in] include_dirs Optional array of header search directory paths.
 * @param[in] num_include_dirs Number of entries in `include_dirs`.
 * @param[out] out_env Output pointer receiving the populated scope environment.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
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

/*
 * @brief Builds semantic scope and symbol information for an entire CST tree.
 *
 * @param[in] tree CST tree to analyze.
 * @param[out] out_env Output pointer receiving the populated scope environment.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_build_semantic_info(cdd_cst_tree_t *tree,
                                          cdd_cst_scope_env_t **out_env) {
  return cdd_cst_build_semantic_info_ex(tree, NULL, 0, out_env);
}
