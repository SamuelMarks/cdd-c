/**
 * @file testable.c
 * @brief Re-entrant testable-build CST pass (`CDD_PASS_TESTABLE`): file-scope
 * and hoisted function-local `static` mutable state reset synthesis,
 * NULL-pointer cleanup parameter guarding, allocator lifecycle tracking, and
 * CST call-site interception with `extern` forward prototypes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_cst_transform.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include <string.h>
/* clang-format on */

/** @brief Specifier flag: `typedef`. */
#define TST_KW_TYPEDEF (1u << 0)
/** @brief Specifier flag: `extern`. */
#define TST_KW_EXTERN (1u << 1)
/** @brief Specifier flag: `static` or `STATIC`. */
#define TST_KW_STATIC (1u << 2)
/** @brief Specifier flag: `const`, `__const`, or `__const__`. */
#define TST_KW_CONST (1u << 3)
/** @brief Specifier flag: `struct` or `union`. */
#define TST_KW_STRUCT_UNION (1u << 4)
/** @brief Specifier flag: `enum`. */
#define TST_KW_ENUM (1u << 5)
/** @brief Specifier flag: `void`. */
#define TST_KW_VOID (1u << 6)
/** @brief Specifier flag: built-in arithmetic type keyword. */
#define TST_KW_ARITH (1u << 7)
/** @brief Specifier flag: qualifier/storage/inline modifier. */
#define TST_KW_MOD (1u << 8)
/** @brief Specifier flag: `__attribute__`, `__attribute`, or `__declspec`. */
#define TST_KW_ATTR (1u << 9)
/** @brief Keyword flag: C control-flow keyword. */
#define TST_KW_CTRL (1u << 10)

/** @brief Branch-minimal predicate: non-zero if token `tk` is empty or `#...`.
 */
#define TST_IS_SKIP_TOK(tk) (((tk)->length == 0u) | ((tk)->start[0] == '#'))

/** @brief Branch-minimal ASCII whitespace predicate. */
#define TST_IS_WS(c)                                                           \
  (((c) == ' ') | ((c) == '\t') | ((c) == '\r') | ((c) == '\n'))

/** @brief Exact token-to-string equality predicate via `tst_tok_cmp`. */
#define TST_TOK_EQ(tk, s) ((int)(tst_tok_cmp((tk), (s)) == 0))

/**
 * @brief Keyword classification table entry for `CDD_PASS_TESTABLE`.
 */
struct tst_kw_entry_t {
  const char *name;   /**< Exact C token spelling */
  size_t len;         /**< Byte length of `name` */
  unsigned int flags; /**< Bitmask of `TST_KW_*` flags */
};

/** @brief Unified C89/GNU/MSVC specifier and keyword table. */
static const struct tst_kw_entry_t k_tst_kw_table[] = {
    {"typedef", 7u, TST_KW_TYPEDEF},
    {"extern", 6u, TST_KW_EXTERN | TST_KW_MOD},
    {"static", 6u, TST_KW_STATIC | TST_KW_MOD},
    {"STATIC", 6u, TST_KW_STATIC | TST_KW_MOD},
    {"auto", 4u, TST_KW_MOD},
    {"register", 8u, TST_KW_MOD},
    {"inline", 6u, TST_KW_MOD},
    {"__inline", 8u, TST_KW_MOD},
    {"__inline__", 10u, TST_KW_MOD},
    {"__forceinline", 13u, TST_KW_MOD},
    {"volatile", 8u, TST_KW_MOD},
    {"__volatile__", 12u, TST_KW_MOD},
    {"restrict", 8u, TST_KW_MOD},
    {"__restrict", 10u, TST_KW_MOD},
    {"__restrict__", 12u, TST_KW_MOD},
    {"const", 5u, TST_KW_CONST | TST_KW_MOD},
    {"__const", 7u, TST_KW_CONST | TST_KW_MOD},
    {"__const__", 9u, TST_KW_CONST | TST_KW_MOD},
    {"__attribute__", 13u, TST_KW_ATTR | TST_KW_MOD},
    {"__attribute", 11u, TST_KW_ATTR | TST_KW_MOD},
    {"__declspec", 10u, TST_KW_ATTR | TST_KW_MOD},
    {"struct", 6u, TST_KW_STRUCT_UNION},
    {"union", 5u, TST_KW_STRUCT_UNION},
    {"enum", 4u, TST_KW_ENUM},
    {"void", 4u, TST_KW_VOID},
    {"char", 4u, TST_KW_ARITH},
    {"short", 5u, TST_KW_ARITH},
    {"int", 3u, TST_KW_ARITH},
    {"long", 4u, TST_KW_ARITH},
    {"float", 5u, TST_KW_ARITH},
    {"double", 6u, TST_KW_ARITH},
    {"signed", 6u, TST_KW_ARITH},
    {"unsigned", 8u, TST_KW_ARITH},
    {"_Bool", 5u, TST_KW_ARITH},
    {"bool", 4u, TST_KW_ARITH},
    {"__int64", 7u, TST_KW_ARITH},
    {"__int128", 8u, TST_KW_ARITH},
    {"if", 2u, TST_KW_CTRL},
    {"else", 4u, TST_KW_CTRL},
    {"for", 3u, TST_KW_CTRL},
    {"while", 5u, TST_KW_CTRL},
    {"do", 2u, TST_KW_CTRL},
    {"switch", 6u, TST_KW_CTRL},
    {"case", 4u, TST_KW_CTRL},
    {"default", 7u, TST_KW_CTRL},
    {"return", 6u, TST_KW_CTRL},
    {"goto", 4u, TST_KW_CTRL},
    {"break", 5u, TST_KW_CTRL},
    {"continue", 8u, TST_KW_CTRL},
    {"sizeof", 6u, TST_KW_CTRL}};

/**
 * @brief Built-in standard C / POSIX library prototype template for
 * `--hook-calls` forward `extern` declaration synthesis.
 */
struct tst_crt_proto_t {
  const char *orig_name; /**< Standard C or POSIX function identifier */
  const char *ret_type;  /**< Exact C89 return type prefix */
  const char *params;    /**< Exact C89 parameter list including `(...)` */
  int is_noreturn;       /**< 1 if function never returns (`exit`, `abort`) */
};

/** @brief Canonical C89 / POSIX CRT signatures for `--hook-calls`. */
static const struct tst_crt_proto_t k_tst_crt_protos[] = {
    {"exit", "void", "(int)", 1},
    {"_exit", "void", "(int)", 1},
    {"_Exit", "void", "(int)", 1},
    {"abort", "void", "(void)", 1},
    {"fwrite", "size_t", "(const void *, size_t, size_t, FILE *)", 0},
    {"fwrite_unlocked", "size_t", "(const void *, size_t, size_t, FILE *)", 0},
    {"fread", "size_t", "(void *, size_t, size_t, FILE *)", 0},
    {"fread_unlocked", "size_t", "(void *, size_t, size_t, FILE *)", 0},
    {"fflush", "int", "(FILE *)", 0},
    {"fflush_unlocked", "int", "(FILE *)", 0},
    {"ferror", "int", "(FILE *)", 0},
    {"ferror_unlocked", "int", "(FILE *)", 0},
    {"feof", "int", "(FILE *)", 0},
    {"feof_unlocked", "int", "(FILE *)", 0},
    {"fclose", "int", "(FILE *)", 0},
    {"fgetc", "int", "(FILE *)", 0},
    {"getc", "int", "(FILE *)", 0},
    {"fputc", "int", "(int, FILE *)", 0},
    {"putc", "int", "(int, FILE *)", 0},
    {"fputs", "int", "(const char *, FILE *)", 0},
    {"fgets", "char *", "(char *, int, FILE *)", 0},
    {"fopen", "FILE *", "(const char *, const char *)", 0},
    {"freopen", "FILE *", "(const char *, const char *, FILE *)", 0},
    {"fdopen", "FILE *", "(int, const char *)", 0},
    {"_fdopen", "FILE *", "(int, const char *)", 0},
    {"popen", "FILE *", "(const char *, const char *)", 0},
    {"_popen", "FILE *", "(const char *, const char *)", 0},
    {"pclose", "int", "(FILE *)", 0},
    {"_pclose", "int", "(FILE *)", 0},
    {"fileno", "int", "(FILE *)", 0},
    {"_fileno", "int", "(FILE *)", 0},
    {"mkostemp", "int", "(char *, int)", 0},
    {"mkstemp", "int", "(char *)", 0},
    {"rename", "int", "(const char *, const char *)", 0},
    {"remove", "int", "(const char *)", 0},
    {"unlink", "int", "(const char *)", 0},
    {"_unlink", "int", "(const char *)", 0},
    {"puts", "int", "(const char *)", 0},
    {"system", "int", "(const char *)", 0},
    {"mbrtowc", "size_t", "(wchar_t *, const char *, size_t, mbstate_t *)", 0},
    {"wcrtomb", "size_t", "(char *, wchar_t, mbstate_t *)", 0},
    {"isatty", "int", "(int)", 0},
    {"_isatty", "int", "(int)", 0},
    {"close", "int", "(int)", 0},
    {"_close", "int", "(int)", 0},
    {"dup", "int", "(int)", 0},
    {"_dup", "int", "(int)", 0},
    {"dup2", "int", "(int, int)", 0},
    {"_dup2", "int", "(int, int)", 0},
    {"malloc", "void *", "(size_t)", 0},
    {"calloc", "void *", "(size_t, size_t)", 0},
    {"realloc", "void *", "(void *, size_t)", 0},
    {"free", "void", "(void *)", 0},
    {"strdup", "char *", "(const char *)", 0},
    {"_strdup", "char *", "(const char *)", 0},
    {"getenv", "char *", "(const char *)", 0}};

/**
 * @brief Active preprocessor conditional frame for `#if` / `#elif` / `#else`.
 */
struct tst_pp_frame_t {
  char *cur_cond;   /**< Current branch boolean `#if` expression or NULL */
  char *prior_arms; /**< Disjunction of preceding `#if`/`#elif` conditions */
  int is_inc_guard; /**< 1 if file-level `#ifndef G` include guard */
  char *guard_sym;  /**< Candidate `#ifndef` identifier awaiting `#define` */
};

/**
 * @brief Dynamic stack of preprocessor conditional frames.
 */
struct tst_pp_stack_t {
  struct tst_pp_frame_t *items; /**< Heap array of conditional frames */
  size_t count;                 /**< Current nesting depth */
  size_t cap;                   /**< Allocated frame capacity */
};

/**
 * @brief Captured lifecycle teardown call expression for a tracked object.
 */
struct tst_live_drain_t {
  char *arg_ident; /**< Tracked variable name (e.g. `"obs"`) */
  char *free_call; /**< Canonical teardown call (e.g. `"obstack_free(...)"`) */
};

/**
 * @brief Single synthesized statement entry for a TU reset function.
 */
struct tst_reset_stmt_t {
  char *pp_guard; /**< Enclosing `#if` condition string or NULL */
  char *stmt;     /**< C89 reset statement ending with `;` */
};

/**
 * @brief Lexicographically compares a character slice `s[0..len)` against
 * NUL-terminated `lit`.
 *
 * @param[in] s Character slice start.
 * @param[in] len Byte length of `s`.
 * @param[in] lit NUL-terminated target string.
 * @return 0 if equal, negative if `s < lit`, positive if `s > lit`.
 */
static int tst_slice_cmp(const char *s, size_t len, const char *lit) {
  size_t n = strlen(lit);
  if (len != n) {
    return (len < n) ? -1 : 1;
  }
  return memcmp(s, lit, n);
}

/**
 * @brief Lexicographically compares token `tk` against NUL-terminated `lit`.
 *
 * @param[in] tk Token to inspect.
 * @param[in] lit NUL-terminated target string.
 * @return 0 if equal, negative if `tk < lit`, positive if `tk > lit`.
 */
static int tst_tok_cmp(const cdd_token_t *tk, const char *lit) {
  return tst_slice_cmp((const char *)tk->start, tk->length, lit);
}

/**
 * @brief Lexicographically compares two tokens `a` and `b`.
 *
 * @param[in] a First token.
 * @param[in] b Second token.
 * @return 0 if equal, negative if `a < b`, positive if `a > b`.
 */
static int tst_tok_tok_cmp(const cdd_token_t *a, const cdd_token_t *b) {
  if (a->length != b->length) {
    return (a->length < b->length) ? -1 : 1;
  }
  return memcmp(a->start, b->start, a->length);
}

/**
 * @brief Duplicates `src[0..len)` into a NUL-terminated heap string.
 *
 * @param[in] src Source bytes.
 * @param[in] len Byte length to copy.
 * @param[out] out_str Receives newly allocated heap string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t tst_strndup(const char *src, size_t len,
                                            char **out_str) {
  char *buf;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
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
 * @brief Classifies token `tk` into `TST_KW_*` flags via `k_tst_kw_table`.
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_flags Receives matching `TST_KW_*` bitmask (0 if none).
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_tok_kw_flags(const cdd_token_t *tk,
                                                 unsigned int *out_flags) {
  size_t i;
  unsigned int fl = 0u;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  for (i = 0u; i < sizeof(k_tst_kw_table) / sizeof(k_tst_kw_table[0]); i++) {
    if (tk->length == k_tst_kw_table[i].len &&
        memcmp(tk->start, k_tst_kw_table[i].name, tk->length) == 0) {
      fl = k_tst_kw_table[i].flags;
      break;
    }
  }
  *out_flags = fl;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether token `tk` is a valid C identifier (not a C control
 * keyword or declaration keyword).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_ok Receives 1 if `tk` is a user identifier, 0 otherwise.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_is_user_ident(const cdd_token_t *tk,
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
  rc = tst_tok_kw_flags(tk, &fl);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  *out_ok = (fl == 0u) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a single preprocessor frame's heap strings.
 *
 * @param[in,out] f Preprocessor frame to clear.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_pp_frame_free(struct tst_pp_frame_t *f) {
  C_CDD_FREE(f->cur_cond);
  C_CDD_FREE(f->prior_arms);
  C_CDD_FREE(f->guard_sym);
  memset(f, 0, sizeof(*f));
  return CDD_C_SUCCESS;
}

/**
 * @brief Releases all heap memory owned by preprocessor stack `st`.
 *
 * @param[in,out] st Preprocessor stack to free.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_pp_stack_free(struct tst_pp_stack_t *st) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  for (i = 0u; i < st->count; i++) {
    rc = CDD_C_FIRST_ERR(rc, tst_pp_frame_free(&st->items[i]));
  }
  C_CDD_FREE(st->items);
  memset(st, 0, sizeof(*st));
  return rc;
}

/**
 * @brief Extracts a single-line normalized preprocessor expression after
 * directive keyword `kw_end` from directive text `raw[0..raw_len)` (stripping
 * comments and collapsing backslash-newlines to spaces).
 *
 * @param[in] raw Directive text starting at `'#'`.
 * @param[in] raw_len Length of `raw` in bytes.
 * @param[in] kw_end Offset immediately after directive keyword (`if`, `ifdef`).
 * @param[out] out_expr Receives trimmed heap string expression.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_extract_pp_tail(const char *raw,
                                                    size_t raw_len,
                                                    size_t kw_end,
                                                    char **out_expr) {
  struct c_low_strbuf_t sb;
  size_t i = kw_end;
  size_t trim_len;
  cdd_c_error_t rc;

  *out_expr = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "");
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  while (i < raw_len && TST_IS_WS(raw[i])) {
    i++;
  }
  while (i < raw_len) {
    if (raw[i] == '\\' && i + 1u < raw_len &&
        ((raw[i + 1u] == '\n') | (raw[i + 1u] == '\r'))) {
      i += (raw[i + 1u] == '\r' && i + 2u < raw_len && raw[i + 2u] == '\n')
               ? 3u
               : 2u;
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      continue;
    }
    if (raw[i] == '/' && i + 1u < raw_len && raw[i + 1u] == '*') {
      i += 2u;
      while (i + 1u < raw_len && !((raw[i] == '*') & (raw[i + 1u] == '/'))) {
        i++;
      }
      i = (i + 1u < raw_len) ? (i + 2u) : raw_len;
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      continue;
    }
    if (raw[i] == '/' && i + 1u < raw_len && raw[i + 1u] == '/') {
      break;
    }
    if ((raw[i] == '\r') | (raw[i] == '\n')) {
      break;
    }
    rc = c_low_sb_append_len(&sb, raw + i, 1u);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    i++;
  }
  trim_len = sb.len;
  while (trim_len > 0u && TST_IS_WS(sb.data[trim_len - 1u])) {
    trim_len--;
  }
  rc = tst_strndup(sb.data, trim_len, out_expr);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_expr);
    *out_expr = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Updates preprocessor conditional stack `st` on directive token `tk`.
 *
 * @param[in,out] st Active preprocessor conditional stack.
 * @param[in] tk Preprocessor token (`tk->start[0] == '#'`).
 * @param[in] saw_code_tok 1 if any non-preprocessor C token preceded `tk`.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_pp_stack_step(struct tst_pp_stack_t *st,
                                                  const cdd_token_t *tk,
                                                  int saw_code_tok) {
  const char *s = (const char *)tk->start;
  size_t len = tk->length;
  size_t p = 1u;
  size_t kw_s;
  size_t kw_len;
  char *tail = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  while (p < len && ((s[p] == ' ') | (s[p] == '\t'))) {
    p++;
  }
  kw_s = p;
  while (p < len && C_LOW_IS_ID_CHAR(s[p])) {
    p++;
  }
  kw_len = p - kw_s;

  if (tst_slice_cmp(s + kw_s, kw_len, "define") == 0) {
    if ((!saw_code_tok) & (st->count > 0u)) {
      struct tst_pp_frame_t *top = &st->items[st->count - 1u];
      if (top->guard_sym) {
        size_t g_len = strlen(top->guard_sym);
        while (p < len && ((s[p] == ' ') | (s[p] == '\t'))) {
          p++;
        }
        if (p + g_len <= len && memcmp(s + p, top->guard_sym, g_len) == 0 &&
            ((p + g_len == len) || !C_LOW_IS_ID_CHAR(s[p + g_len]))) {
          top->is_inc_guard = 1;
        }
        C_CDD_FREE(top->guard_sym);
        top->guard_sym = NULL;
      }
    }
    return CDD_C_SUCCESS;
  }

  if (((int)(tst_slice_cmp(s + kw_s, kw_len, "if") == 0) |
       (int)(tst_slice_cmp(s + kw_s, kw_len, "ifdef") == 0) |
       (int)(tst_slice_cmp(s + kw_s, kw_len, "ifndef") == 0)) != 0) {
    struct c_low_strbuf_t csb;
    struct tst_pp_frame_t *f;
    const char *lp_pfx =
        (kw_len == 2u) ? "(" : ((kw_len == 5u) ? "defined(" : "(!defined(");
    const char *rp_sfx = (kw_len == 6u) ? "))" : ")";

    if (st->count == st->cap) {
      size_t ncap = (st->cap == 0u) ? 2u : (st->cap * 2u);
      struct tst_pp_frame_t *nitems = (struct tst_pp_frame_t *)C_CDD_REALLOC(
          st->items, ncap * sizeof(struct tst_pp_frame_t));
      if (!nitems) {
        return CDD_C_ERROR_MEMORY;
      }
      st->items = nitems;
      st->cap = ncap;
    }
    rc = tst_extract_pp_tail(s, len, p, &tail);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    memset(&csb, 0, sizeof(csb));
    rc = c_low_sb_append_n(&csb, 3u, lp_pfx, tail, rp_sfx);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(tail);
      return cdd_c_keep_err(rc, c_low_sb_free(&csb));
    }

    f = &st->items[st->count];
    memset(f, 0, sizeof(*f));
    rc = tst_strndup(csb.data, csb.len, &f->cur_cond);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(tail);
      return cdd_c_keep_err(rc, c_low_sb_free(&csb));
    }
    rc = c_low_sb_free(&csb);
    if (kw_len == 6u && !saw_code_tok) {
      f->guard_sym = tail;
    } else {
      C_CDD_FREE(tail);
    }
    st->count++;
    return rc;
  }

  if (((int)(tst_slice_cmp(s + kw_s, kw_len, "elif") == 0) |
       (int)(tst_slice_cmp(s + kw_s, kw_len, "else") == 0)) != 0) {
    if (st->count > 0u) {
      struct tst_pp_frame_t *top = &st->items[st->count - 1u];
      struct c_low_strbuf_t psb;
      struct c_low_strbuf_t nsb;
      char *new_prior = NULL;
      char *new_cur = NULL;
      top->is_inc_guard = 0;
      C_CDD_FREE(top->guard_sym);
      top->guard_sym = NULL;

      memset(&psb, 0, sizeof(psb));
      if (top->prior_arms) {
        rc = c_low_sb_append_n(&psb, 5u, "(", top->prior_arms, ") || (",
                               top->cur_cond, ")");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
      } else {
        rc = c_low_sb_append_n(&psb, 3u, "(", top->cur_cond, ")");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
      }
      rc = tst_strndup(psb.data, psb.len, &new_prior);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&psb));
      }
      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(new_prior);
        return rc;
      }

      memset(&nsb, 0, sizeof(nsb));
      if (s[kw_s + 2u] == 'i') {
        rc = tst_extract_pp_tail(s, len, p, &tail);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(new_prior);
          return rc;
        }
        rc =
            c_low_sb_append_n(&nsb, 5u, "(!(", new_prior, ")) && (", tail, ")");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(tail);
          C_CDD_FREE(new_prior);
          return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
        }
        C_CDD_FREE(tail);
      } else {
        rc = c_low_sb_append_n(&nsb, 3u, "(!(", new_prior, "))");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(new_prior);
          return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
        }
      }
      rc = tst_strndup(nsb.data, nsb.len, &new_cur);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(new_prior);
        return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
      }
      rc = c_low_sb_free(&nsb);
      C_CDD_FREE(top->prior_arms);
      C_CDD_FREE(top->cur_cond);
      top->prior_arms = new_prior;
      top->cur_cond = new_cur;
      return rc;
    }
    return CDD_C_SUCCESS;
  }

  if (tst_slice_cmp(s + kw_s, kw_len, "endif") == 0) {
    if (st->count > 0u) {
      st->count--;
      return tst_pp_frame_free(&st->items[st->count]);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Combines active non-include-guard `#if` conditions in
 * `st[base..count)` into a single conjunction string (or NULL if
 * unconditional).
 *
 * @param[in] st Active preprocessor stack.
 * @param[in] base Starting stack index (0 for file-wide, >0 for block-local).
 * @param[out] out_guard Receives heap-allocated guard expression or NULL.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_pp_build_guard(
    const struct tst_pp_stack_t *st, size_t base, char **out_guard) {
  struct c_low_strbuf_t sb;
  size_t i;
  int any = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_guard = NULL;
  memset(&sb, 0, sizeof(sb));
  for (i = base; i < st->count; i++) {
    if (st->items[i].is_inc_guard) {
      continue;
    }
    if (any) {
      rc = c_low_sb_append(&sb, " && ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_append(&sb, st->items[i].cur_cond);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    any = 1;
  }
  if (!any) {
    return c_low_sb_free(&sb);
  }
  rc = tst_strndup(sb.data, sb.len, out_guard);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_guard);
    *out_guard = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans declaration specifiers starting at `start` up to `limit`,
 * recording `TST_KW_*` flags, untagged `struct`/`union` keyword index, and the
 * index `out_specs_end` where the first declarator begins.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive start index of the declaration.
 * @param[in] limit Exclusive upper bound (typically `;` index).
 * @param[out] out_flags Bitmask of `TST_KW_*` flags seen in specifiers.
 * @param[out] out_has_td_noun 1 if a typedef-name identifier acted as type
 * noun.
 * @param[out] out_untagged_agg_idx Index of `struct`/`union` before `{` when
 * untagged, else `(size_t)-1`.
 * @param[out] out_specs_end Index where the first declarator starts.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t
tst_scan_decl_specs(const cdd_token_t *toks, size_t start, size_t limit,
                    unsigned int *out_flags, int *out_has_td_noun,
                    size_t *out_untagged_agg_idx, size_t *out_specs_end) {
  size_t k = start;
  unsigned int flags = 0u;
  int have_type_noun = 0;
  int has_td_noun = 0;
  size_t untagged_idx = (size_t)-1;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  while (k < limit) {
    unsigned int fl = 0u;
    int is_id = 0;
    rc = c_low_next_code_tok(toks, k, limit, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (k >= limit) {
      break;
    }

    rc = tst_tok_kw_flags(&toks[k], &fl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (fl & TST_KW_ATTR) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t rp;
        rc = c_low_find_matching_delim(toks, nx, limit, &rp);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        k = rp + 1u;
        continue;
      }
    }

    if (fl & (TST_KW_STRUCT_UNION | TST_KW_ENUM)) {
      size_t nx;
      size_t agg_kw = k;
      int has_tag = 0;
      flags |= fl;
      have_type_noun = 1;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = c_low_is_ident_tok(&toks[nx], &has_tag);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (has_tag) {
        rc = c_low_next_code_tok(toks, nx + 1u, limit, &nx);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      }
      if (toks[nx].kind == CDD_TOKEN_LBRACE) {
        size_t rb;
        if (!has_tag && (fl & TST_KW_STRUCT_UNION)) {
          untagged_idx = agg_kw;
        }
        rc = c_low_find_matching_rbrace(toks, nx, limit, &rb);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        k = rb + 1u;
        continue;
      }
      k = nx;
      continue;
    }

    if (fl & (TST_KW_VOID | TST_KW_ARITH)) {
      flags |= fl;
      have_type_noun = 1;
      k++;
      continue;
    }

    if (fl & (TST_KW_TYPEDEF | TST_KW_MOD)) {
      flags |= fl;
      k++;
      continue;
    }

    rc = tst_is_user_ident(&toks[k], &is_id);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (is_id && !have_type_noun) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (((toks[nx].kind == CDD_TOKEN_STAR) |
           (toks[nx].kind == CDD_TOKEN_LPAREN) |
           C_LOW_IS_ID_START(toks[nx].start[0])) != 0) {
        have_type_noun = 1;
        has_td_noun = 1;
        k++;
        continue;
      }
    }
    break;
  }

  *out_flags = flags;
  *out_has_td_noun = has_td_noun;
  *out_untagged_agg_idx = untagged_idx;
  *out_specs_end = k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Analyzes a single declarator slice `toks[d_start..d_end)` (prior to
 * any `=` initializer) to extract the declared identifier, whether it is a
 * function declaration, whether it is an array, pointer count, and whether the
 * declared object itself is `const`-qualified.
 *
 * @param[in] toks Base token array.
 * @param[in] d_start Inclusive start index of declarator.
 * @param[in] d_end Exclusive end index of declarator (before `=` or `,` or
 * `;`).
 * @param[in] specs_has_const Non-zero if `const` appeared in declaration
 * specifiers.
 * @param[out] out_var_idx Receives token index of declared identifier, or
 * `(size_t)-1`.
 * @param[out] out_is_fn Receives 1 if declarator is a function prototype.
 * @param[out] out_is_arr Receives 1 if declared object is an array.
 * @param[out] out_ptr_cnt Receives effective pointer indirection count on
 * object.
 * @param[out] out_top_const Receives 1 if declared object is top-level `const`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_analyze_declarator(
    const cdd_token_t *toks, size_t d_start, size_t d_end, int specs_has_const,
    size_t *out_var_idx, int *out_is_fn, int *out_is_arr, size_t *out_ptr_cnt,
    int *out_top_const) {
  size_t k;
  int pd = 0;
  int bd = 0;
  size_t depth0_id = (size_t)-1;
  size_t depth1_id = (size_t)-1;
  size_t depth1_lp = (size_t)-1;
  size_t var_idx = (size_t)-1;
  int var_in_paren = 0;
  size_t ptr_cnt = 0u;
  int const_after_last_star = 0;
  size_t nx;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_var_idx = (size_t)-1;
  *out_is_fn = 0;
  *out_is_arr = 0;
  *out_ptr_cnt = 0u;
  *out_top_const = 0;

  for (k = d_start; k < d_end; k++) {
    int is_id = 0;
    if (TST_IS_SKIP_TOK(&toks[k])) {
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      pd++;
      if (pd == 1 && depth0_id == (size_t)-1 && depth1_lp == (size_t)-1) {
        depth1_lp = k;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd -= (pd > 0);
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACKET) {
      bd++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RBRACKET) {
      bd -= (bd > 0);
      continue;
    }
    if (bd == 0) {
      rc = tst_is_user_ident(&toks[k], &is_id);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (is_id) {
        if (pd == 0 && depth0_id == (size_t)-1) {
          depth0_id = k;
        } else if (pd == 1 && depth0_id == (size_t)-1 &&
                   depth1_id == (size_t)-1) {
          depth1_id = k;
        }
      }
    }
  }

  if (depth0_id != (size_t)-1) {
    var_idx = depth0_id;
    var_in_paren = 0;
  } else if (depth1_id != (size_t)-1) {
    var_idx = depth1_id;
    var_in_paren = 1;
  } else {
    return CDD_C_SUCCESS;
  }

  rc = c_low_next_code_tok(toks, var_idx + 1u, d_end, &nx);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  if (!var_in_paren && nx < d_end && toks[nx].kind == CDD_TOKEN_LPAREN) {
    *out_var_idx = var_idx;
    *out_is_fn = 1;
    return CDD_C_SUCCESS;
  }
  if (nx < d_end && toks[nx].kind == CDD_TOKEN_LBRACKET) {
    *out_is_arr = 1;
  }

  {
    size_t scan_s = var_in_paren ? (depth1_lp + 1u) : d_start;
    for (k = scan_s; k < var_idx; k++) {
      unsigned int fl = 0u;
      if (TST_IS_SKIP_TOK(&toks[k])) {
        continue;
      }
      if (toks[k].kind == CDD_TOKEN_STAR) {
        ptr_cnt++;
        const_after_last_star = 0;
        continue;
      }
      rc = tst_tok_kw_flags(&toks[k], &fl);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (fl & TST_KW_CONST) {
        const_after_last_star = 1;
      }
    }
  }

  *out_var_idx = var_idx;
  *out_ptr_cnt = ptr_cnt;
  *out_top_const =
      (ptr_cnt == 0u) ? (specs_has_const ? 1 : 0) : const_after_last_star;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[init_s..init_e)` is a brace-enclosed single zero
 * initializer `{ 0 }`, `{ 0, }`, or `{}` (which resets cleanly via `memset`).
 *
 * @param[in] toks Base token array.
 * @param[in] init_s Inclusive start index of initializer.
 * @param[in] init_e Exclusive end index of initializer.
 * @param[out] out_is_zero Receives 1 if zero brace initializer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t tst_is_zero_brace_init(const cdd_token_t *toks,
                                                       size_t init_s,
                                                       size_t init_e,
                                                       int *out_is_zero) {
  size_t k;
  cdd_c_error_t rc;
  *out_is_zero = 0;
  rc = c_low_next_code_tok(toks, init_s, init_e, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (toks[k].kind != CDD_TOKEN_LBRACE) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (TST_TOK_EQ(&toks[k], "0")) {
    rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (toks[k].kind == CDD_TOKEN_COMMA) {
      rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }
  if (toks[k].kind == CDD_TOKEN_RBRACE) {
    rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    *out_is_zero = (k == init_e) ? 1 : 0;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether any token in `toks[0..ntoks)` already declares or
 * defines identifier `sym_name` at file scope (`brace_depth == 0`).
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] sym_name Identifier to search for.
 * @param[out] out_has Receives 1 if `sym_name` appears at `brace_depth == 0`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_has_top_level_ident(const cdd_token_t *toks,
                                                        size_t ntoks,
                                                        const char *sym_name,
                                                        int *out_has) {
  size_t i;
  int bd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_has = 0;
  for (i = 0u; i < ntoks; i++) {
    if (TST_IS_SKIP_TOK(&toks[i])) {
      continue;
    }
    if (toks[i].kind == CDD_TOKEN_LBRACE) {
      bd++;
    } else if (toks[i].kind == CDD_TOKEN_RBRACE) {
      bd -= (bd > 0);
    } else if (bd == 0 && TST_TOK_EQ(&toks[i], sym_name)) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a single top-level declaration or function definition starting
 * at `item_s` (`brace_depth == 0`), distinguishing aggregate `{ ... }` blocks
 * and `= { ... }` initializers from function bodies.
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] item_s Start token index of top-level item.
 * @param[out] out_is_fn_def Receives 1 if item is a function definition.
 * @param[out] out_fn_name_idx Receives function name token index (if fn def).
 * @param[out] out_param_lp Receives parameter list `(` index (if fn def).
 * @param[out] out_param_rp Receives parameter list `)` index (if fn def).
 * @param[out] out_body_lb Receives function body `{` index (if fn def).
 * @param[out] out_end_incl Receives inclusive end token (`;` or `}`) of item.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_scan_top_item(
    const cdd_token_t *toks, size_t ntoks, size_t item_s, int *out_is_fn_def,
    size_t *out_fn_name_idx, size_t *out_param_lp, size_t *out_param_rp,
    size_t *out_body_lb, size_t *out_end_incl) {
  size_t k = item_s;
  int pd = 0;
  int saw_eq = 0;
  size_t cand_name = (size_t)-1;
  size_t cand_lp = (size_t)-1;
  size_t cand_rp = (size_t)-1;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_is_fn_def = 0;
  *out_fn_name_idx = (size_t)-1;
  *out_param_lp = (size_t)-1;
  *out_param_rp = (size_t)-1;
  *out_body_lb = (size_t)-1;
  *out_end_incl = item_s;

  while (k < ntoks) {
    if (TST_IS_SKIP_TOK(&toks[k])) {
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      if (pd == 0 && !saw_eq) {
        size_t prev_i;
        rc = c_low_prev_nz(toks, k, &prev_i);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (prev_i > item_s) {
          int is_uid = 0;
          rc = tst_is_user_ident(&toks[prev_i - 1u], &is_uid);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (is_uid) {
            size_t rp;
            rc = c_low_find_matching_delim(toks, k, ntoks, &rp);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            cand_name = prev_i - 1u;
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
      if (cand_name == (size_t)-1) {
        *out_end_incl = rb;
        return CDD_C_SUCCESS;
      }
      *out_is_fn_def = 1;
      *out_fn_name_idx = cand_name;
      *out_param_lp = cand_lp;
      *out_param_rp = cand_rp;
      *out_body_lb = k;
      *out_end_incl = rb;
      return CDD_C_SUCCESS;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
      if (cand_rp != (size_t)-1) {
        size_t after_rp;
        rc = c_low_next_code_tok(toks, cand_rp + 1u, ntoks, &after_rp);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (after_rp < k) {
          unsigned int kfl = 0u;
          rc = tst_tok_kw_flags(&toks[after_rp], &kfl);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if ((kfl & (TST_KW_ARITH | TST_KW_STRUCT_UNION | TST_KW_ENUM |
                      TST_KW_CONST | TST_KW_MOD)) != 0u) {
            k++;
            continue;
          }
        }
      }
      *out_end_incl = k;
      return CDD_C_SUCCESS;
    }
    k++;
  }
  *out_end_incl = ntoks - 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats a unique file-scope hoisted identifier
 * `__cdd_static_<fn>_<var>[_<seq>]`.
 *
 * @param[in] fn_tk Enclosing function identifier token.
 * @param[in] var_tk Local `static` variable identifier token.
 * @param[in] seq 1-based hoist sequence number.
 * @param[out] out_name Receives heap-allocated identifier string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_format_hoisted_static_name(
    const cdd_token_t *fn_tk, const cdd_token_t *var_tk, int seq,
    char **out_name) {
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;
  *out_name = NULL;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "__cdd_static_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append_len(&sb, (const char *)fn_tk->start, fn_tk->length);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append(&sb, "_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append_len(&sb, (const char *)var_tk->start, var_tk->length);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  if (seq > 1) {
    rc = c_low_sb_append(&sb, "_");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_append_int(&sb, seq);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
  }
  rc = tst_strndup(sb.data, sb.len, out_name);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_name);
    *out_name = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Hoists single-declarator mutable function-local `static` variables
 * (`static struct re_registers regs;`, `static int counter = 1;`) to file scope
 * directly above their enclosing function definition so the TU reset function
 * can deterministically restore them between in-process runs.
 *
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t
testable_hoist_local_statics(cdd_cst_tree_t *tree) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t ntoks = tree->base_tokens->size;
  size_t i = 0u;
  int hoist_seq = 0;
  int changed = 0;
  cdd_c_error_t rc;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                           &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (is_fn) {
      struct c_low_strbuf_t hoisted_sb;
      struct tst_pp_stack_t fn_pp;
      size_t k = body_lb + 1u;
      int at_stmt = 1;
      cdd_c_error_t pp_rc;

      memset(&hoisted_sb, 0, sizeof(hoisted_sb));
      memset(&fn_pp, 0, sizeof(fn_pp));

      while (k < end_incl) {
        if (toks[k].start[0] == '#') {
          rc = tst_pp_stack_step(&fn_pp, &toks[k], 1);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                                 c_low_sb_free(&hoisted_sb)));
          }
          k++;
          continue;
        }

        if (at_stmt) {
          unsigned int kw_fl = 0u;
          rc = tst_tok_kw_flags(&toks[k], &kw_fl);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                                 c_low_sb_free(&hoisted_sb)));
          }
          if (kw_fl & TST_KW_STATIC) {
            size_t semi_excl = k;
            rc = c_low_find_stmt_end(toks, k, end_incl, &semi_excl);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc,
                                    cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                                   c_low_sb_free(&hoisted_sb)));
            }
            if (toks[semi_excl - 1u].kind == CDD_TOKEN_SEMICOLON) {
              size_t semi = semi_excl - 1u;
              unsigned int sp_flags = 0u;
              int has_td = 0;
              size_t untagged = (size_t)-1;
              size_t specs_end = k;
              size_t item_end = semi;

              rc = tst_scan_decl_specs(toks, k, semi, &sp_flags, &has_td,
                                       &untagged, &specs_end);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                       c_low_sb_free(&hoisted_sb)));
              }
              rc =
                  c_low_scan_init_item_end(toks, specs_end, semi, 0, &item_end);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                       c_low_sb_free(&hoisted_sb)));
              }

              if (untagged == (size_t)-1 && specs_end < semi &&
                  item_end == semi) {
                size_t eq_idx = semi;
                size_t m;
                int mpd = 0;
                size_t var_idx = (size_t)-1;
                int is_decl_fn = 0;
                int is_arr = 0;
                size_t ptr_cnt = 0u;
                int top_const = 0;

                for (m = specs_end; m < semi; m++) {
                  if (TST_IS_SKIP_TOK(&toks[m])) {
                    continue;
                  }
                  mpd += C_LOW_TOK_NEST_DELTA(toks[m].kind);
                  if (mpd == 0 && toks[m].kind == CDD_TOKEN_ASSIGN) {
                    eq_idx = m;
                    break;
                  }
                }

                rc = tst_analyze_declarator(
                    toks, specs_end, eq_idx, (sp_flags & TST_KW_CONST) != 0u,
                    &var_idx, &is_decl_fn, &is_arr, &ptr_cnt, &top_const);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(
                      rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                         c_low_sb_free(&hoisted_sb)));
                }

                if (var_idx != (size_t)-1 && !is_decl_fn && !top_const) {
                  size_t blk_rb = end_incl;
                  size_t bscan;
                  int bdepth = 0;
                  char *new_name = NULL;
                  const char *pooled_name = NULL;
                  char *blk_guard = NULL;
                  char *pre_var = NULL;
                  char *post_var = NULL;

                  for (bscan = k; bscan < end_incl; bscan++) {
                    if (TST_IS_SKIP_TOK(&toks[bscan])) {
                      continue;
                    }
                    if (toks[bscan].kind == CDD_TOKEN_LBRACE) {
                      bdepth++;
                    } else if (toks[bscan].kind == CDD_TOKEN_RBRACE) {
                      if (bdepth == 0) {
                        blk_rb = bscan;
                        break;
                      }
                      bdepth--;
                    }
                  }

                  hoist_seq++;
                  rc = tst_format_hoisted_static_name(
                      &toks[fn_name_idx], &toks[var_idx], hoist_seq, &new_name);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }

                  rc = tst_pp_build_guard(&fn_pp, 0u, &blk_guard);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  rc = c_low_slice_text_dup(toks, k, var_idx, &pre_var);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  rc = c_low_slice_text_dup(toks, var_idx + 1u, semi + 1u,
                                            &post_var);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(pre_var);
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }

                  rc = c_low_sb_append_n(
                      &hoisted_sb, 8u, blk_guard ? "#if " : "",
                      blk_guard ? blk_guard : "", blk_guard ? "\n" : "",
                      pre_var, " ", new_name, post_var,
                      blk_guard ? "\n#endif\n" : "\n");
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(post_var);
                    C_CDD_FREE(pre_var);
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  C_CDD_FREE(post_var);
                  C_CDD_FREE(pre_var);
                  C_CDD_FREE(blk_guard);

                  rc = cdd_pool_string_safe(tree, new_name, &pooled_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  C_CDD_FREE(new_name);

                  for (bscan = semi + 1u; bscan < blk_rb; bscan++) {
                    if (TST_IS_SKIP_TOK(&toks[bscan])) {
                      continue;
                    }
                    if (toks[bscan].length == toks[var_idx].length &&
                        memcmp(toks[bscan].start, toks[var_idx].start,
                               toks[var_idx].length) == 0) {
                      size_t prev_t;
                      rc = c_low_prev_nz(toks, bscan, &prev_t);
                      if (rc != CDD_C_SUCCESS) {
                        return cdd_c_keep_err(
                            rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                               c_low_sb_free(&hoisted_sb)));
                      }
                      if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
                          (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
                        continue;
                      }
                      rc = replace_token_with_text(
                          tree, &toks[bscan], CDD_TOKEN_IDENTIFIER, pooled_name,
                          strlen(pooled_name));
                      if (rc != CDD_C_SUCCESS) {
                        return cdd_c_keep_err(
                            rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                               c_low_sb_free(&hoisted_sb)));
                      }
                    }
                  }

                  rc = c_low_replace_span(tree, k, semi, "");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  changed = 1;
                  k = semi + 1u;
                  at_stmt = 1;
                  continue;
                }
              }
            }
          }
        }

        at_stmt = ((toks[k].kind == CDD_TOKEN_SEMICOLON) |
                   (toks[k].kind == CDD_TOKEN_LBRACE) |
                   (toks[k].kind == CDD_TOKEN_RBRACE) |
                   (toks[k].kind == CDD_TOKEN_COLON));
        k++;
      }

      pp_rc = tst_pp_stack_free(&fn_pp);
      if (hoisted_sb.len > 0u) {
        rc = c_low_prepend_tok(tree, &toks[i], hoisted_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(pp_rc, c_low_sb_free(&hoisted_sb)));
        }
      }
      rc = cdd_c_keep_err(pp_rc, c_low_sb_free(&hoisted_sb));
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }

    i = end_incl + 1u;
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if token range `toks[s..e_excl)` is a C89 local variable or
 * `typedef` declaration statement (as opposed to an executable statement).
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index of statement.
 * @param[in] e_excl Exclusive end index of statement.
 * @param[out] out_is_decl Receives 1 if `toks[s..e_excl)` is a declaration.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_stmt_is_local_decl(const cdd_token_t *toks,
                                                       size_t s, size_t e_excl,
                                                       int *out_is_decl) {
  size_t k;
  unsigned int fl = 0u;
  int is_uid = 0;
  cdd_c_error_t rc;

  rc = c_low_next_code_tok(toks, s, e_excl, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = tst_tok_kw_flags(&toks[k], &fl);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (fl & TST_KW_CTRL) {
    *out_is_decl = 0;
    return CDD_C_SUCCESS;
  }
  if (fl & (TST_KW_TYPEDEF | TST_KW_EXTERN | TST_KW_STATIC | TST_KW_CONST |
            TST_KW_MOD | TST_KW_STRUCT_UNION | TST_KW_ENUM | TST_KW_VOID |
            TST_KW_ARITH)) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }
  rc = tst_is_user_ident(&toks[k], &is_uid);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (is_uid) {
    size_t nx;
    int nx_uid = 0;
    rc = c_low_next_code_tok(toks, k + 1u, e_excl, &nx);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = tst_is_user_ident(&toks[nx], &nx_uid);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (nx_uid) {
      *out_is_decl = 1;
      return CDD_C_SUCCESS;
    }
    if (toks[nx].kind == CDD_TOKEN_STAR) {
      size_t after_star = nx + 1u;
      int star_uid = 0;
      while ((TST_IS_SKIP_TOK(&toks[after_star]) |
              (toks[after_star].kind == CDD_TOKEN_STAR)) != 0) {
        after_star++;
      }
      rc = tst_is_user_ident(&toks[after_star], &star_uid);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (star_uid) {
        size_t after_id;
        rc = c_low_next_code_tok(toks, after_star + 1u, e_excl, &after_id);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (((toks[after_id].kind == CDD_TOKEN_SEMICOLON) |
             (toks[after_id].kind == CDD_TOKEN_ASSIGN) |
             (toks[after_id].kind == CDD_TOKEN_COMMA) |
             (toks[after_id].kind == CDD_TOKEN_LBRACKET)) != 0) {
          *out_is_decl = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  *out_is_decl = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps pointer-dereferencing executable statements inside functions
 * listed in `config->null_guard_fns` (`--null-guard-fn=<fn_name>`) in
 * `if (<ptr_param> != 0) { ... }` guards while preserving leading C89 local
 * declarations and parameter-independent cleanup statements.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_null_guards(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  cdd_token_t *toks;
  size_t ntoks;
  size_t i = 0u;
  int changed = 0;
  cdd_c_error_t rc;

  if (config->num_null_guard_fns == 0u) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                           &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (is_fn) {
      size_t gi;
      int match_fn = 0;
      for (gi = 0u; gi < config->num_null_guard_fns; gi++) {
        if (TST_TOK_EQ(&toks[fn_name_idx], config->null_guard_fns[gi])) {
          match_fn = 1;
          break;
        }
      }

      if (match_fn) {
        size_t ptr_params[16];
        size_t num_ptr_params = 0u;
        size_t pcur = lp + 1u;
        int is_void_ret = 0;
        size_t hscan;

        for (hscan = i; hscan < fn_name_idx; hscan++) {
          if (TST_IS_SKIP_TOK(&toks[hscan])) {
            continue;
          }
          if (toks[hscan].kind == CDD_TOKEN_STAR) {
            is_void_ret = 0;
          } else if (TST_TOK_EQ(&toks[hscan], "void")) {
            is_void_ret = 1;
          }
        }

        while (pcur < rp && num_ptr_params < 16u) {
          size_t pend = rp;
          unsigned int pfl = 0u;
          int ptd = 0;
          size_t putag = (size_t)-1;
          size_t pspec_end = pcur;
          size_t pvar = (size_t)-1;
          int pfn = 0;
          int parr = 0;
          size_t pptrs = 0u;
          int ptc = 0;

          rc = c_low_scan_init_item_end(toks, pcur, rp, 0, &pend);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = tst_scan_decl_specs(toks, pcur, pend, &pfl, &ptd, &putag,
                                   &pspec_end);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (pspec_end < pend) {
            rc = tst_analyze_declarator(toks, pspec_end, pend, 0, &pvar, &pfn,
                                        &parr, &pptrs, &ptc);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            if (pvar != (size_t)-1 && (pptrs > 0u || parr)) {
              ptr_params[num_ptr_params++] = pvar;
            }
          }
          pcur = (pend < rp) ? (pend + 1u) : rp;
        }

        if (num_ptr_params > 0u) {
          size_t scur = body_lb + 1u;
          int past_decls = 0;
          int wrapped_return = 0;

          while (scur < end_incl) {
            size_t send;
            int is_decl = 0;
            int stmt_has_return = 0;
            unsigned int used_mask = 0u;
            size_t t;

            rc = c_low_next_code_tok(toks, scur, end_incl, &scur);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            if (scur >= end_incl) {
              break;
            }

            rc = c_low_find_stmt_end(toks, scur, end_incl, &send);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }

            if (!past_decls) {
              rc = tst_stmt_is_local_decl(toks, scur, send, &is_decl);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              if (is_decl) {
                scur = send;
                continue;
              }
              past_decls = 1;
            }

            {
              int already_guarded = 0;
              if (TST_TOK_EQ(&toks[scur], "if")) {
                size_t if_lp;
                size_t c1;
                size_t pi;
                rc = c_low_next_code_tok(toks, scur + 1u, send, &if_lp);
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
                rc = c_low_next_code_tok(toks, if_lp + 1u, send, &c1);
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
                if (TST_TOK_EQ(&toks[c1], "!")) {
                  rc = c_low_next_code_tok(toks, c1 + 1u, send, &c1);
                  if (rc != CDD_C_SUCCESS) {
                    return rc;
                  }
                }
                for (pi = 0u; pi < num_ptr_params; pi++) {
                  if (tst_tok_tok_cmp(&toks[c1], &toks[ptr_params[pi]]) == 0) {
                    size_t c2;
                    rc = c_low_next_code_tok(toks, c1 + 1u, send, &c2);
                    if (rc != CDD_C_SUCCESS) {
                      return rc;
                    }
                    if (((toks[c2].kind == CDD_TOKEN_RPAREN) |
                         (toks[c2].kind == CDD_TOKEN_EQ) |
                         (toks[c2].kind == CDD_TOKEN_NEQ) |
                         TST_TOK_EQ(&toks[c2], "&&") |
                         TST_TOK_EQ(&toks[c2], "||")) != 0) {
                      already_guarded = 1;
                    }
                  }
                }
              }

              if (!already_guarded) {
                for (t = scur; t < send; t++) {
                  size_t pi;
                  if (TST_IS_SKIP_TOK(&toks[t])) {
                    continue;
                  }
                  if (TST_TOK_EQ(&toks[t], "return")) {
                    stmt_has_return = 1;
                  }
                  for (pi = 0u; pi < num_ptr_params; pi++) {
                    if (tst_tok_tok_cmp(&toks[t], &toks[ptr_params[pi]]) == 0) {
                      size_t pv;
                      rc = c_low_prev_nz(toks, t, &pv);
                      if (rc != CDD_C_SUCCESS) {
                        return rc;
                      }
                      if ((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
                          (toks[pv - 1u].kind == CDD_TOKEN_ARROW)) {
                        continue;
                      }
                      used_mask |= (1u << pi);
                    }
                  }
                }
              }
            }

            if (used_mask != 0u) {
              struct c_low_strbuf_t gsb;
              size_t pi;
              int first_c = 1;
              size_t last_t;
              wrapped_return |= stmt_has_return;
              rc = c_low_prev_nz(toks, send, &last_t);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              last_t -= 1u;

              memset(&gsb, 0, sizeof(gsb));
              rc = c_low_sb_append(&gsb, "if (");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              for (pi = 0u; pi < num_ptr_params; pi++) {
                if (used_mask & (1u << pi)) {
                  if (!first_c) {
                    rc = c_low_sb_append(&gsb, " && ");
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                    }
                  }
                  rc = c_low_sb_append_len(
                      &gsb, (const char *)toks[ptr_params[pi]].start,
                      toks[ptr_params[pi]].length);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                  }
                  rc = c_low_sb_append(&gsb, " != 0");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                  }
                  first_c = 0;
                }
              }
              rc = c_low_sb_append(&gsb, ") { ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              rc = c_low_prepend_tok(tree, &toks[scur], gsb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              rc = c_low_sb_free(&gsb);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              rc = c_low_append_tok(tree, &toks[last_t], " }");
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              changed = 1;
            }
            scur = send;
          }

          if (!is_void_ret && wrapped_return) {
            rc = c_low_prepend_tok(tree, &toks[end_incl], " return 0; ");
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            changed = 1;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether the first argument of a call starting at `lp_idx`
 * (`(` token, matching `rp_idx`) contains identifier `target_ident`.
 *
 * @param[in] toks Base token array.
 * @param[in] lp_idx Index of call's opening `(`.
 * @param[in] rp_idx Index of call's matching `)`.
 * @param[in] target_ident Target object identifier (e.g. `"obs"`).
 * @param[out] out_matches Receives 1 if first argument references
 * `target_ident`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t
tst_first_arg_has_ident(const cdd_token_t *toks, size_t lp_idx, size_t rp_idx,
                        const char *target_ident, int *out_matches) {
  size_t arg0_end = rp_idx;
  size_t k;
  cdd_c_error_t rc;

  rc = c_low_scan_init_item_end(toks, lp_idx + 1u, rp_idx, 0, &arg0_end);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  for (k = lp_idx + 1u; k < arg0_end; k++) {
    if (!TST_IS_SKIP_TOK(&toks[k]) && TST_TOK_EQ(&toks[k], target_ident)) {
      *out_matches = 1;
      return CDD_C_SUCCESS;
    }
  }
  *out_matches = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies `--track-lifecycle=<init_fn>:<free_fn>:<arg_ident>` guards
 * across `tree`, injecting per-TU `static int __cdd_live_<ident> = 0;` flags
 * and recording canonical `<free_fn>(...)` calls in `io_drains` for TU reset
 * functions.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @param[in,out] io_drains Dynamic vector of captured lifecycle teardown calls.
 * @param[in,out] io_num_drains Number of entries in `*io_drains`.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_lifecycle(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct tst_live_drain_t **io_drains, size_t *io_num_drains) {
  size_t si;
  cdd_c_error_t rc;

  if (config->num_lifecycle_specs == 0u) {
    return CDD_C_SUCCESS;
  }

  for (si = 0u; si < config->num_lifecycle_specs; si++) {
    const cdd_lifecycle_spec_t *sp = &config->lifecycle_specs[si];
    cdd_token_t *toks = tree->base_tokens->tokens;
    size_t ntoks = tree->base_tokens->size;
    size_t first_fn_tok = (size_t)-1;
    size_t i = 0u;
    int spec_matched = 0;
    char *captured_free = NULL;

    if (((!sp->init_fn) | (!sp->free_fn) | (!sp->arg_ident)) != 0) {
      continue;
    }

    while (i < ntoks) {
      int is_fn = 0;
      size_t fn_name_idx = (size_t)-1;
      size_t lp = (size_t)-1;
      size_t rp = (size_t)-1;
      size_t body_lb = (size_t)-1;
      size_t end_incl = i;

      rc = c_low_next_code_tok(toks, i, ntoks, &i);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }
      if (i >= ntoks) {
        break;
      }

      rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                             &body_lb, &end_incl);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }

      if (is_fn) {
        size_t k;
        if (first_fn_tok == (size_t)-1) {
          first_fn_tok = i;
        }
        for (k = body_lb + 1u; k < end_incl; k++) {
          int is_init;
          int is_free;
          size_t call_lp;
          size_t call_rp;
          size_t prev_t;
          int arg_ok = 0;

          if (TST_IS_SKIP_TOK(&toks[k])) {
            continue;
          }
          is_init = TST_TOK_EQ(&toks[k], sp->init_fn) ? 1 : 0;
          is_free = (!is_init && TST_TOK_EQ(&toks[k], sp->free_fn)) ? 1 : 0;
          if (!is_init && !is_free) {
            continue;
          }

          rc = c_low_prev_nz(toks, k, &prev_t);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
              (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
            continue;
          }

          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &call_lp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if (toks[call_lp].kind != CDD_TOKEN_LPAREN) {
            continue;
          }

          rc = c_low_find_matching_delim(toks, call_lp, end_incl, &call_rp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }

          rc = tst_first_arg_has_ident(toks, call_lp, call_rp, sp->arg_ident,
                                       &arg_ok);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if (!arg_ok) {
            continue;
          }

          {
            char *orig_call = NULL;
            struct c_low_strbuf_t rsb;
            size_t after_rp;
            int is_stmt_ctx = 0;

            rc = c_low_slice_text_dup(toks, k, call_rp + 1u, &orig_call);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return rc;
            }
            if (is_free && !captured_free) {
              rc = tst_strndup(orig_call, strlen(orig_call), &captured_free);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                return rc;
              }
            }

            rc = c_low_next_code_tok(toks, call_rp + 1u, end_incl, &after_rp);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_call);
              C_CDD_FREE(captured_free);
              return rc;
            }
            if (toks[after_rp].kind == CDD_TOKEN_SEMICOLON &&
                (((toks[prev_t - 1u].kind == CDD_TOKEN_LBRACE) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_RBRACE) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_SEMICOLON) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_COLON) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_RPAREN) |
                  TST_TOK_EQ(&toks[prev_t - 1u], "else") |
                  TST_TOK_EQ(&toks[prev_t - 1u], "do")) != 0)) {
              is_stmt_ctx = 1;
            }

            memset(&rsb, 0, sizeof(rsb));
            if (is_init) {
              rc = c_low_sb_append_n(
                  &rsb, 5u, is_stmt_ctx ? "{ __cdd_live_" : "((__cdd_live_",
                  sp->arg_ident, is_stmt_ctx ? " = 1; " : " = 1), ", orig_call,
                  is_stmt_ctx ? "; }" : ")");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                C_CDD_FREE(captured_free);
                return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
              }
            } else {
              rc = c_low_sb_append_n(
                  &rsb, 7u, is_stmt_ctx ? "{ if (__cdd_live_" : "(__cdd_live_",
                  sp->arg_ident,
                  is_stmt_ctx ? ") { __cdd_live_" : " ? ((__cdd_live_",
                  sp->arg_ident, is_stmt_ctx ? " = 0; " : " = 0), ", orig_call,
                  is_stmt_ctx ? "; } }" : ") : 0)");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                C_CDD_FREE(captured_free);
                return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
              }
            }
            C_CDD_FREE(orig_call);

            rc = c_low_replace_span(tree, k, is_stmt_ctx ? after_rp : call_rp,
                                    rsb.data);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
            }
            rc = c_low_sb_free(&rsb);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return rc;
            }
            spec_matched = 1;
            k = is_stmt_ctx ? after_rp : call_rp;
          }
        }
      }
      i = end_incl + 1u;
    }

    if (spec_matched) {
      struct c_low_strbuf_t fsb;
      memset(&fsb, 0, sizeof(fsb));
      rc = c_low_sb_append_n(&fsb, 3u, "static int __cdd_live_", sp->arg_ident,
                             " = 0;\n");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return cdd_c_keep_err(rc, c_low_sb_free(&fsb));
      }
      rc = c_low_prepend_tok(tree, &toks[first_fn_tok], fsb.data);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return cdd_c_keep_err(rc, c_low_sb_free(&fsb));
      }
      rc = c_low_sb_free(&fsb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }

      if (captured_free) {
        struct tst_live_drain_t *nd = (struct tst_live_drain_t *)C_CDD_REALLOC(
            *io_drains,
            (*io_num_drains + 1u) * sizeof(struct tst_live_drain_t));
        char *id_dup = NULL;
        if (!nd) {
          C_CDD_FREE(captured_free);
          return CDD_C_ERROR_MEMORY;
        }
        *io_drains = nd;
        rc = tst_strndup(sp->arg_ident, strlen(sp->arg_ident), &id_dup);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(captured_free);
          return rc;
        }
        nd[*io_num_drains].arg_ident = id_dup;
        nd[*io_num_drains].free_call = captured_free;
        *io_num_drains += 1u;
        captured_free = NULL;
      }
    }
    C_CDD_FREE(captured_free);

    if (spec_matched) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Searches `toks[0..ntoks)` at `brace_depth == 0` for a prototype or
 * function definition of `fn_name`, extracting its clean return-type text and
 * `(params)` text when present.
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] fn_name Target function identifier.
 * @param[out] out_found Receives 1 if prototype or definition found, else 0.
 * @param[out] out_ret Receives heap return-type string when found (or NULL).
 * @param[out] out_params Receives heap `(params)` string when found (or NULL).
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t
tst_find_tu_fn_proto(const cdd_token_t *toks, size_t ntoks, const char *fn_name,
                     int *out_found, char **out_ret, char **out_params) {
  size_t i = 0u;
  cdd_c_error_t rc;

  *out_found = 0;
  *out_ret = NULL;
  *out_params = NULL;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &body_lb,
                           &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (!is_fn) {
      unsigned int sp_fl = 0u;
      int has_td = 0;
      size_t utag = (size_t)-1;
      size_t specs_end = i;
      rc = tst_scan_decl_specs(toks, i, end_incl, &sp_fl, &has_td, &utag,
                               &specs_end);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if ((sp_fl & TST_KW_TYPEDEF) == 0u && specs_end < end_incl) {
        size_t pvar = (size_t)-1;
        int pfn = 0;
        int parr = 0;
        size_t pptrs = 0u;
        int ptc = 0;
        rc = tst_analyze_declarator(toks, specs_end, end_incl, 0, &pvar, &pfn,
                                    &parr, &pptrs, &ptc);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (pfn && TST_TOK_EQ(&toks[pvar], fn_name)) {
          size_t plp;
          size_t prp;
          rc = c_low_next_code_tok(toks, pvar + 1u, end_incl, &plp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = c_low_find_matching_delim(toks, plp, end_incl, &prp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          fn_idx = pvar;
          lp = plp;
          rp = prp;
        }
      }
    }

    if (fn_idx != (size_t)-1 && TST_TOK_EQ(&toks[fn_idx], fn_name)) {
      struct c_low_strbuf_t rsb;
      size_t k;
      int need_sp = 0;
      memset(&rsb, 0, sizeof(rsb));
      for (k = i; k < fn_idx; k++) {
        unsigned int fl = 0u;
        if (TST_IS_SKIP_TOK(&toks[k])) {
          continue;
        }
        rc = tst_tok_kw_flags(&toks[k], &fl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
        if (fl & TST_KW_ATTR) {
          size_t nx;
          rc = c_low_next_code_tok(toks, k + 1u, fn_idx, &nx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          if (toks[nx].kind == CDD_TOKEN_LPAREN) {
            size_t arp;
            rc = c_low_find_matching_delim(toks, nx, fn_idx, &arp);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
            }
            k = arp;
            continue;
          }
        }
        if (fl & (TST_KW_STATIC | TST_KW_EXTERN)) {
          continue;
        }
        if (need_sp) {
          rc = c_low_sb_append(&rsb, " ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
        }
        rc = c_low_sb_append_len(&rsb, (const char *)toks[k].start,
                                 toks[k].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
        need_sp = 1;
      }
      if (rsb.len == 0u) {
        rc = c_low_sb_append(&rsb, "int");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
      }
      rc = tst_strndup(rsb.data, rsb.len, out_ret);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
      }
      rc = c_low_sb_free(&rsb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(*out_ret);
        *out_ret = NULL;
        return rc;
      }
      rc = c_low_slice_text_dup(toks, lp, rp + 1u, out_params);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(*out_ret);
        *out_ret = NULL;
        return rc;
      }
      *out_found = 1;
      return CDD_C_SUCCESS;
    }

    i = end_incl + 1u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Synthesizes a fallback C89 parameter list `(...)` from an observed
 * call site `toks[call_lp..call_rp]` when `<orig_fn>` has neither an in-TU
 * declaration nor a standard CRT table entry.
 *
 * @param[in] toks Base token array.
 * @param[in] call_lp Index of call's opening `(`.
 * @param[in] call_rp Index of call's matching `)`.
 * @param[out] out_params Receives heap C89 parameter list string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_infer_call_params(const cdd_token_t *toks,
                                                      size_t call_lp,
                                                      size_t call_rp,
                                                      char **out_params) {
  struct c_low_strbuf_t sb;
  size_t cur = call_lp + 1u;
  size_t argc_seen = 0u;
  cdd_c_error_t rc;

  *out_params = NULL;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "(");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  for (;;) {
    size_t aend = call_rp;
    size_t afirst;
    const char *ptype = "int";

    rc = c_low_next_code_tok(toks, cur, call_rp, &afirst);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (afirst >= call_rp) {
      break;
    }

    rc = c_low_scan_init_item_end(toks, afirst, call_rp, 0, &aend);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }

    if (toks[afirst].kind == CDD_TOKEN_STRING) {
      ptype = "const char *";
    } else if ((TST_TOK_EQ(&toks[afirst], "&") |
                TST_TOK_EQ(&toks[afirst], "NULL")) != 0) {
      ptype = "void *";
    }

    rc = c_low_sb_append_n(&sb, 2u, (argc_seen > 0u) ? ", " : "", ptype);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    argc_seen++;
    cur = (aend < call_rp) ? (aend + 1u) : call_rp;
  }

  rc = c_low_sb_append(&sb, (argc_seen == 0u) ? "void)" : ")");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  rc = tst_strndup(sb.data, sb.len, out_params);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_params);
    *out_params = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites direct function call expressions matching
 * `config->hook_calls` (`--hook-calls=<orig_fn>=<hook_fn>[,...]`) and injects
 * deduplicated `extern` forward prototypes prior to the first calling function.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_hook_calls(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  cdd_token_t *toks;
  size_t ntoks;
  size_t nhooks;
  size_t *first_fn_for_hook = NULL;
  size_t *sample_lp = NULL;
  size_t *sample_rp = NULL;
  int *sample_void = NULL;
  struct c_low_strbuf_t psb;
  size_t i = 0u;
  size_t hi;
  int changed = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(&psb, 0, sizeof(psb));
  if (config->num_hook_calls == 0u) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;
  nhooks = config->num_hook_calls;

  first_fn_for_hook = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_lp = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_rp = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_void = (int *)C_CDD_MALLOC(nhooks * sizeof(int));
  if (!first_fn_for_hook || !sample_lp || !sample_rp || !sample_void) {
    C_CDD_FREE(first_fn_for_hook);
    C_CDD_FREE(sample_lp);
    C_CDD_FREE(sample_rp);
    C_CDD_FREE(sample_void);
    return CDD_C_ERROR_MEMORY;
  }
  for (hi = 0u; hi < nhooks; hi++) {
    first_fn_for_hook[hi] = (size_t)-1;
    sample_lp[hi] = (size_t)-1;
    sample_rp[hi] = (size_t)-1;
    sample_void[hi] = 1;
  }

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (i >= ntoks) {
      break;
    }

    rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                           &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }

    if (is_fn) {
      size_t k;
      for (k = body_lb + 1u; k < end_incl; k++) {
        size_t call_lp;
        size_t call_rp;
        size_t prev_t;
        unsigned int pfl = 0u;

        if (TST_IS_SKIP_TOK(&toks[k])) {
          continue;
        }

        rc = c_low_next_code_tok(toks, k + 1u, end_incl, &call_lp);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (toks[call_lp].kind != CDD_TOKEN_LPAREN) {
          continue;
        }

        rc = c_low_prev_nz(toks, k, &prev_t);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
            (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
          continue;
        }
        rc = tst_tok_kw_flags(&toks[prev_t - 1u], &pfl);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (pfl & (TST_KW_EXTERN | TST_KW_VOID | TST_KW_ARITH)) {
          continue;
        }

        for (hi = 0u; hi < nhooks; hi++) {
          const char *orig = config->hook_calls[hi].key;
          const char *hook = config->hook_calls[hi].value;
          if (((!orig) | (!hook)) != 0) {
            continue;
          }
          if (TST_TOK_EQ(&toks[fn_name_idx], hook)) {
            continue;
          }
          if (TST_TOK_EQ(&toks[k], orig)) {
            const char *pooled_hook = NULL;
            rc = c_low_find_matching_delim(toks, call_lp, end_incl, &call_rp);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }

            rc = cdd_pool_string_safe(tree, hook, &pooled_hook);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                         pooled_hook, strlen(pooled_hook));
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }

            if (first_fn_for_hook[hi] == (size_t)-1) {
              first_fn_for_hook[hi] = i;
              sample_lp[hi] = call_lp;
              sample_rp[hi] = call_rp;
            }
            if (((toks[prev_t - 1u].kind == CDD_TOKEN_ASSIGN) |
                 (toks[prev_t - 1u].kind == CDD_TOKEN_LPAREN) |
                 (toks[prev_t - 1u].kind == CDD_TOKEN_COMMA) |
                 TST_TOK_EQ(&toks[prev_t - 1u], "return")) != 0) {
              sample_void[hi] = 0;
            }
            changed = 1;
            break;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  for (hi = 0u; hi < nhooks; hi++) {
    const char *orig = config->hook_calls[hi].key;
    const char *hook = config->hook_calls[hi].value;
    size_t dup_j;
    int already_emitted = 0;
    int has_top = 0;
    size_t min_fn_tok;

    if (first_fn_for_hook[hi] == (size_t)-1) {
      continue;
    }

    min_fn_tok = first_fn_for_hook[hi];
    for (dup_j = 0u; dup_j < hi; dup_j++) {
      if (first_fn_for_hook[dup_j] != (size_t)-1 &&
          strcmp(config->hook_calls[dup_j].value, hook) == 0) {
        already_emitted = 1;
        break;
      }
    }
    if (already_emitted) {
      continue;
    }
    for (dup_j = hi + 1u; dup_j < nhooks; dup_j++) {
      if (first_fn_for_hook[dup_j] != (size_t)-1 &&
          strcmp(config->hook_calls[dup_j].value, hook) == 0 &&
          first_fn_for_hook[dup_j] < min_fn_tok) {
        min_fn_tok = first_fn_for_hook[dup_j];
      }
    }

    rc = tst_has_top_level_ident(toks, ntoks, hook, &has_top);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (has_top) {
      continue;
    }

    {
      int found_tu = 0;
      char *tu_ret = NULL;
      char *tu_params = NULL;
      const struct tst_crt_proto_t *crt = NULL;
      size_t ci;

      for (ci = 0u; ci < sizeof(k_tst_crt_protos) / sizeof(k_tst_crt_protos[0]);
           ci++) {
        if (strcmp(orig, k_tst_crt_protos[ci].orig_name) == 0) {
          crt = &k_tst_crt_protos[ci];
          break;
        }
      }

      if (!crt) {
        rc = tst_find_tu_fn_proto(toks, ntoks, orig, &found_tu, &tu_ret,
                                  &tu_params);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (!found_tu) {
          rc = tst_strndup(sample_void[hi] ? "void" : "int",
                           sample_void[hi] ? 4u : 3u, &tu_ret);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          rc = tst_infer_call_params(toks, sample_lp[hi], sample_rp[hi],
                                     &tu_params);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(tu_ret);
            goto cleanup;
          }
        }
      }

      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(tu_ret);
        C_CDD_FREE(tu_params);
        goto cleanup;
      }
      if (crt && crt->is_noreturn) {
        rc = c_low_sb_append_n(
            &psb, 15u, "#if defined(__GNUC__) || defined(__clang__)\nextern ",
            crt->ret_type, " ", hook, crt->params,
            " __attribute__((__noreturn__));\n#elif defined(_MSC_VER)\nextern "
            "__declspec(noreturn) ",
            crt->ret_type, " ", hook, crt->params, ";\n#else\nextern ",
            crt->ret_type, " ", hook, crt->params);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc = c_low_sb_append(&psb, ";\n#endif\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      } else if (crt) {
        rc = c_low_sb_append_n(&psb, 6u, "extern ", crt->ret_type, " ", hook,
                               crt->params, ";\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      } else {
        rc = c_low_sb_append_n(&psb, 6u, "extern ", tu_ret, " ", hook,
                               tu_params, ";\n");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(tu_ret);
          C_CDD_FREE(tu_params);
          goto cleanup;
        }
        C_CDD_FREE(tu_ret);
        C_CDD_FREE(tu_params);
      }

      rc = c_low_prepend_tok(tree, &toks[min_fn_tok], psb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

cleanup:
  C_CDD_FREE(first_fn_for_hook);
  C_CDD_FREE(sample_lp);
  C_CDD_FREE(sample_rp);
  C_CDD_FREE(sample_void);
  return cdd_c_keep_err(rc, c_low_sb_free(&psb));
}

/**
 * @brief Appends a `(pp_guard, stmt)` entry to dynamic reset-statement vector
 * `io_stmts`.
 *
 * @param[in,out] io_stmts Dynamic array of `struct tst_reset_stmt_t`.
 * @param[in,out] io_count Number of entries in `*io_stmts`.
 * @param[in] pp_guard Active `#if` guard string (or NULL).
 * @param[in] stmt C89 reset statement string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
tst_append_reset_stmt(struct tst_reset_stmt_t **io_stmts, size_t *io_count,
                      const char *pp_guard, const char *stmt) {
  struct tst_reset_stmt_t *narr;
  char *gdup = NULL;
  char *sdup = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  if (pp_guard) {
    rc = tst_strndup(pp_guard, strlen(pp_guard), &gdup);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  rc = tst_strndup(stmt, strlen(stmt), &sdup);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(gdup);
    return rc;
  }
  narr = (struct tst_reset_stmt_t *)C_CDD_REALLOC(
      *io_stmts, (*io_count + 1u) * sizeof(struct tst_reset_stmt_t));
  if (!narr) {
    C_CDD_FREE(gdup);
    C_CDD_FREE(sdup);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_count].pp_guard = gdup;
  narr[*io_count].stmt = sdup;
  *io_stmts = narr;
  *io_count += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a dynamic array of `struct tst_reset_stmt_t`.
 *
 * @param[in,out] stmts Statement array (or NULL).
 * @param[in] count Number of entries in `stmts`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_reset_stmts_free(struct tst_reset_stmt_t *stmts,
                                          size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(stmts[i].pp_guard);
    C_CDD_FREE(stmts[i].stmt);
  }
  C_CDD_FREE(stmts);
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes the target reset function identifier (`void <name>(void)`)
 * from `config`, or sets `*out_name = NULL` when reset synthesis is inactive or
 * `config->is_header_tu != 0`.
 *
 * @param[in] config Transformation configuration.
 * @param[out] out_name Receives heap function name string, or NULL.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_resolve_reset_fn_name(
    const cdd_transform_config_t *config, char **out_name) {
  const char *pfx;
  const char *stem;
  struct c_low_strbuf_t sb;
  size_t i;
  cdd_c_error_t rc;

  *out_name = NULL;
  if (config->emit_reset_fn && config->emit_reset_fn[0] != '\0') {
    return tst_strndup(config->emit_reset_fn, strlen(config->emit_reset_fn),
                       out_name);
  }

  pfx =
      (config->emit_tu_reset_prefix && config->emit_tu_reset_prefix[0] != '\0')
          ? config->emit_tu_reset_prefix
          : "cdd_testable_reset";
  stem =
      (config->tu_stem && config->tu_stem[0] != '\0') ? config->tu_stem : "tu";

  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 2u, pfx, "_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  for (i = 0u; stem[i] != '\0'; i++) {
    char ch = C_LOW_IS_ID_CHAR(stem[i]) ? stem[i] : '_';
    rc = c_low_sb_append_len(&sb, &ch, 1u);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
  }
  rc = tst_strndup(sb.data, sb.len, out_name);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_name);
    *out_name = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts clean base-type specifiers for a `static const` snapshot
 * companion declaration (`static const <base_type> ...`), stripping storage
 * classes (`static`, `extern`) and inline `struct { ... }` bodies when replaced
 * by `synth_tag`.
 *
 * @param[in] toks Base token array.
 * @param[in] decl_s Inclusive start of declaration specifiers.
 * @param[in] specs_e Exclusive end of declaration specifiers.
 * @param[in] untagged_idx Token index of untagged `struct`/`union`, or
 * `(size_t)-1`.
 * @param[in] synth_tag Synthetic tag name injected on `untagged_idx` (or NULL).
 * @param[out] out_base Receives heap base-type string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_build_snapshot_base_type(
    const cdd_token_t *toks, size_t decl_s, size_t specs_e, size_t untagged_idx,
    const char *synth_tag, char **out_base) {
  struct c_low_strbuf_t sb;
  size_t k;
  int need_sp = 0;
  cdd_c_error_t rc;

  *out_base = NULL;
  memset(&sb, 0, sizeof(sb));
  if (synth_tag != NULL) {
    rc = c_low_sb_append_len(&sb, (const char *)toks[untagged_idx].start,
                             toks[untagged_idx].length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_append_n(&sb, 2u, " ", synth_tag);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = tst_strndup(sb.data, sb.len, out_base);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(*out_base);
      *out_base = NULL;
      return rc;
    }
    return CDD_C_SUCCESS;
  }

  for (k = decl_s; k < specs_e; k++) {
    unsigned int fl = 0u;
    if (TST_IS_SKIP_TOK(&toks[k])) {
      continue;
    }
    rc = tst_tok_kw_flags(&toks[k], &fl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (fl & (TST_KW_STATIC | TST_KW_EXTERN | TST_KW_CONST)) {
      continue;
    }
    if (fl & TST_KW_ATTR) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, specs_e, &nx);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t arp;
        rc = c_low_find_matching_delim(toks, nx, specs_e, &arp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        k = arp;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACE) {
      size_t rb;
      rc = c_low_find_matching_rbrace(toks, k, specs_e, &rb);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      k = rb;
      continue;
    }
    if (need_sp) {
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_append_len(&sb, (const char *)toks[k].start, toks[k].length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    need_sp = 1;
  }
  rc = tst_strndup((sb.len > 0u) ? sb.data : "int", (sb.len > 0u) ? sb.len : 3u,
                   out_base);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_base);
    *out_base = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Injects a synthetic struct/union tag ` __cdd_rst_tag_<seq>` onto
 * `toks[untagged_idx]` and outputs the tag string into `*out_tag`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] toks Base token array.
 * @param[in] untagged_idx Token index of `struct` or `union`.
 * @param[in] seq 1-based synthetic tag counter.
 * @param[out] out_tag Receives heap synthetic tag identifier.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_inject_synthetic_tag(cdd_cst_tree_t *tree,
                                                         cdd_token_t *toks,
                                                         size_t untagged_idx,
                                                         int seq,
                                                         char **out_tag) {
  struct c_low_strbuf_t tsb;
  cdd_c_error_t rc;
  *out_tag = NULL;
  memset(&tsb, 0, sizeof(tsb));
  rc = c_low_sb_append(&tsb, " __cdd_rst_tag_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_sb_append_int(&tsb, seq);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_append_tok(tree, &toks[untagged_idx], tsb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = tst_strndup(tsb.data + 1, tsb.len - 1u, out_tag);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_sb_free(&tsb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_tag);
    *out_tag = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `--reset-helper-call` entry `kv` applies to `tu_stem`.
 *
 * @param[in] kv `(tu_stem_filter, helper_fn)` entry.
 * @param[in] tu_stem Active TU stem (or NULL).
 * @param[out] out_ok Receives 1 if `kv` should run in this TU, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t tst_helper_matches_tu(const cdd_key_val_t *kv,
                                                      const char *tu_stem,
                                                      int *out_ok) {
  const char *h_stem = kv->key;
  const char *h_fn = kv->value;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  if (!h_fn || h_fn[0] == '\0') {
    *out_ok = 0;
    return CDD_C_SUCCESS;
  }
  if (!h_stem || h_stem[0] == '\0' || strcmp(h_stem, "*") == 0 ||
      (tu_stem && strcmp(tu_stem, h_stem) == 0)) {
    *out_ok = 1;
    return CDD_C_SUCCESS;
  }
  *out_ok = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Discovers all mutable file-scope (and hoisted function-local `static`)
 * state in `tree` and appends an external C89 reset function at the bottom of
 * the translation unit.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @param[in] drains Captured `--track-lifecycle` teardown calls.
 * @param[in] num_drains Number of entries in `drains`.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_emit_reset_function(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct tst_live_drain_t *drains, size_t num_drains) {
  char *reset_fn = NULL;
  cdd_token_t *toks;
  size_t ntoks;
  struct tst_pp_stack_t pp;
  struct tst_reset_stmt_t *stmts = NULL;
  size_t num_stmts = 0u;
  struct c_low_strbuf_t fn_sb;
  struct c_low_strbuf_t hsb;
  struct c_low_strbuf_t companion_sb;
  struct c_low_strbuf_t ssb;
  struct c_low_strbuf_t dsb;
  int saw_code = 0;
  int need_string_h = 0;
  int tag_seq = 0;
  size_t i = 0u;
  size_t hi;
  cdd_c_error_t rc;

  rc = tst_resolve_reset_fn_name(config, &reset_fn);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;
  memset(&pp, 0, sizeof(pp));
  memset(&fn_sb, 0, sizeof(fn_sb));
  memset(&hsb, 0, sizeof(hsb));
  memset(&companion_sb, 0, sizeof(companion_sb));
  memset(&ssb, 0, sizeof(ssb));
  memset(&dsb, 0, sizeof(dsb));

  for (hi = 0u; hi < config->num_reset_helper_calls; hi++) {
    int stem_ok = 0;
    rc = tst_helper_matches_tu(&config->reset_helper_calls[hi], config->tu_stem,
                               &stem_ok);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (stem_ok) {
      rc = c_low_sb_free(&hsb);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_append_n(&hsb, 2u, config->reset_helper_calls[hi].value,
                             "();");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = tst_append_reset_stmt(&stmts, &num_stmts, NULL, hsb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    while (i < ntoks && TST_IS_SKIP_TOK(&toks[i])) {
      rc = tst_pp_stack_step(&pp, &toks[i], saw_code);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      i++;
    }
    if (i >= ntoks) {
      break;
    }

    saw_code = 1;
    rc = tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &body_lb,
                           &end_incl);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }

    if (!is_fn && toks[end_incl].kind == CDD_TOKEN_SEMICOLON) {
      unsigned int sp_flags = 0u;
      int has_td = 0;
      size_t untagged_idx = (size_t)-1;
      size_t specs_end = i;

      rc = tst_scan_decl_specs(toks, i, end_incl, &sp_flags, &has_td,
                               &untagged_idx, &specs_end);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      if ((sp_flags & TST_KW_TYPEDEF) == 0u && specs_end < end_incl) {
        char *cur_guard = NULL;
        char *synth_tag_name = NULL;
        size_t dcur = specs_end;

        rc = c_low_sb_free(&companion_sb);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc = tst_pp_build_guard(&pp, 0u, &cur_guard);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }

        while (dcur < end_incl) {
          size_t dend = end_incl;
          size_t eq_idx;
          size_t m;
          int mpd = 0;
          size_t var_idx = (size_t)-1;
          int is_decl_fn = 0;
          int is_arr = 0;
          size_t ptr_cnt = 0u;
          int top_const = 0;

          rc = c_low_scan_init_item_end(toks, dcur, end_incl, 0, &dend);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(synth_tag_name);
            C_CDD_FREE(cur_guard);
            goto cleanup;
          }

          eq_idx = dend;
          for (m = dcur; m < dend; m++) {
            if (TST_IS_SKIP_TOK(&toks[m])) {
              continue;
            }
            mpd += C_LOW_TOK_NEST_DELTA(toks[m].kind);
            if (mpd == 0 && toks[m].kind == CDD_TOKEN_ASSIGN) {
              eq_idx = m;
              break;
            }
          }

          if (!((sp_flags & TST_KW_EXTERN) != 0u && eq_idx == dend)) {
            rc = tst_analyze_declarator(
                toks, dcur, eq_idx, (sp_flags & TST_KW_CONST) != 0u, &var_idx,
                &is_decl_fn, &is_arr, &ptr_cnt, &top_const);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(synth_tag_name);
              C_CDD_FREE(cur_guard);
              goto cleanup;
            }

            if (var_idx != (size_t)-1 && !is_decl_fn && !top_const) {
              char *vname = NULL;
              rc = tst_strndup((const char *)toks[var_idx].start,
                               toks[var_idx].length, &vname);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(synth_tag_name);
                C_CDD_FREE(cur_guard);
                goto cleanup;
              }

              if (strncmp(vname, "__cdd_live_", 11u) != 0 &&
                  strncmp(vname, "__cdd_init_", 11u) != 0) {
                size_t di;

                for (di = 0u; di < num_drains; di++) {
                  if (strcmp(drains[di].arg_ident, vname) == 0) {
                    rc = c_low_sb_free(&dsb);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_sb_append_n(&dsb, 7u, "if (__cdd_live_", vname,
                                           ") { __cdd_live_", vname, " = 0; ",
                                           drains[di].free_call, "; }");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = tst_append_reset_stmt(&stmts, &num_stmts, cur_guard,
                                               dsb.data);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                }

                rc = c_low_sb_free(&ssb);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vname);
                  C_CDD_FREE(synth_tag_name);
                  C_CDD_FREE(cur_guard);
                  goto cleanup;
                }
                if (eq_idx < dend) {
                  size_t init_s;
                  int is_zero_br = 0;
                  rc = c_low_next_code_tok(toks, eq_idx + 1u, dend, &init_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(vname);
                    C_CDD_FREE(synth_tag_name);
                    C_CDD_FREE(cur_guard);
                    goto cleanup;
                  }
                  rc = tst_is_zero_brace_init(toks, init_s, dend, &is_zero_br);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(vname);
                    C_CDD_FREE(synth_tag_name);
                    C_CDD_FREE(cur_guard);
                    goto cleanup;
                  }
                  if (!is_arr && toks[init_s].kind != CDD_TOKEN_LBRACE) {
                    char *init_txt = NULL;
                    size_t init_e = dend;
                    while (TST_IS_SKIP_TOK(&toks[init_e - 1u])) {
                      init_e--;
                    }
                    rc = c_low_slice_text_dup(toks, init_s, init_e, &init_txt);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_sb_append_n(&ssb, 4u, vname, " = ", init_txt,
                                           ";");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(init_txt);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    C_CDD_FREE(init_txt);
                  } else if (is_zero_br) {
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 5u, "memset(&", vname,
                                           ", 0, sizeof(", vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  } else {
                    char *base_ty = NULL;
                    char *pre_id = NULL;
                    char *post_id = NULL;
                    char *init_txt = NULL;

                    if (untagged_idx != (size_t)-1 && !synth_tag_name) {
                      tag_seq++;
                      rc = tst_inject_synthetic_tag(tree, toks, untagged_idx,
                                                    tag_seq, &synth_tag_name);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(vname);
                        C_CDD_FREE(cur_guard);
                        goto cleanup;
                      }
                    }

                    rc = tst_build_snapshot_base_type(toks, i, specs_end,
                                                      untagged_idx,
                                                      synth_tag_name, &base_ty);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, dcur, var_idx, &pre_id);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, var_idx + 1u, eq_idx,
                                              &post_id);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, init_s, dend, &init_txt);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(post_id);
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc =
                        c_low_sb_append_n(&companion_sb, 10u, "\nstatic const ",
                                          base_ty, " ", pre_id, "__cdd_init_",
                                          vname, post_id, " = ", init_txt, ";");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(post_id);
                      C_CDD_FREE(init_txt);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    C_CDD_FREE(base_ty);
                    C_CDD_FREE(pre_id);
                    C_CDD_FREE(post_id);
                    C_CDD_FREE(init_txt);
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 7u, "memcpy(&", vname,
                                           ", &__cdd_init_", vname, ", sizeof(",
                                           vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                } else {
                  if (!is_arr &&
                      (ptr_cnt > 0u ||
                       (sp_flags & (TST_KW_ARITH | TST_KW_ENUM)) != 0u)) {
                    rc = c_low_sb_append_n(&ssb, 2u, vname, " = 0;");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  } else {
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 5u, "memset(&", vname,
                                           ", 0, sizeof(", vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                }

                rc = tst_append_reset_stmt(&stmts, &num_stmts, cur_guard,
                                           ssb.data);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vname);
                  C_CDD_FREE(synth_tag_name);
                  C_CDD_FREE(cur_guard);
                  goto cleanup;
                }
              }
              C_CDD_FREE(vname);
            }
          }

          dcur = (dend < end_incl) ? (dend + 1u) : end_incl;
        }

        if (companion_sb.len > 0u) {
          rc = c_low_append_tok(tree, &toks[end_incl], companion_sb.data);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(synth_tag_name);
            C_CDD_FREE(cur_guard);
            goto cleanup;
          }
        }
        C_CDD_FREE(synth_tag_name);
        C_CDD_FREE(cur_guard);
        rc = c_low_sb_free(&companion_sb);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }

    {
      size_t pwalk;
      for (pwalk = i + 1u; pwalk <= end_incl; pwalk++) {
        if (toks[pwalk].start[0] == '#') {
          rc = tst_pp_stack_step(&pp, &toks[pwalk], 1);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  rc =
      c_low_sb_append(&fn_sb, need_string_h ? "\n#include <string.h>\n" : "\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  for (hi = 0u; hi < config->num_reset_helper_calls; hi++) {
    int stem_ok = 0;
    int has_top = 0;
    rc = tst_helper_matches_tu(&config->reset_helper_calls[hi], config->tu_stem,
                               &stem_ok);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (stem_ok) {
      const char *h_fn = config->reset_helper_calls[hi].value;
      rc = tst_has_top_level_ident(toks, ntoks, h_fn, &has_top);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (!has_top) {
        rc = c_low_sb_append_n(&fn_sb, 3u, "extern void ", h_fn, "(void);\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }
  }

  rc = c_low_sb_append_n(&fn_sb, 5u, "void ", reset_fn, "(void);\nvoid ",
                         reset_fn, "(void) {\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  {
    const char *open_guard = NULL;
    size_t si;
    for (si = 0u; si <= num_stmts; si++) {
      const char *g = (si < num_stmts) ? stmts[si].pp_guard : NULL;
      int same =
          ((open_guard == NULL && g == NULL) ||
           (open_guard != NULL && g != NULL && strcmp(open_guard, g) == 0));
      if (!same) {
        if (open_guard) {
          rc = c_low_sb_append(&fn_sb, "#endif\n");
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
        if (g) {
          rc = c_low_sb_append_n(&fn_sb, 3u, "#if ", g, "\n");
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
        open_guard = g;
      }
      if (si < num_stmts) {
        rc = c_low_sb_append_n(&fn_sb, 3u, "  ", stmts[si].stmt, "\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }
  }

  rc = c_low_sb_append(&fn_sb, "}\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  {
    size_t last_nz;
    rc = c_low_prev_nz(toks, ntoks, &last_nz);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (last_nz > 0u) {
      rc = c_low_append_tok(tree, &toks[last_nz - 1u], fn_sb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    } else {
      rc = c_low_prepend_root(tree, fn_sb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  rc = cdd_cst_reparse_in_place(tree);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup:
  C_CDD_FREE(reset_fn);
  return cdd_c_keep_err(
      rc,
      cdd_c_keep_err(
          tst_pp_stack_free(&pp),
          cdd_c_keep_err(
              tst_reset_stmts_free(stmts, num_stmts),
              cdd_c_keep_err(
                  c_low_sb_free(&fn_sb),
                  cdd_c_keep_err(
                      c_low_sb_free(&hsb),
                      cdd_c_keep_err(c_low_sb_free(&companion_sb),
                                     cdd_c_keep_err(c_low_sb_free(&ssb),
                                                    c_low_sb_free(&dsb))))))));
}

/**
 * @brief Frees a dynamic array of `struct tst_live_drain_t`.
 *
 * @param[in,out] drains Drain vector (or NULL).
 * @param[in] count Number of entries in `drains`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_drains_free(struct tst_live_drain_t *drains,
                                     size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(drains[i].arg_ident);
    C_CDD_FREE(drains[i].free_call);
  }
  C_CDD_FREE(drains);
  return CDD_C_SUCCESS;
}

/*
 * @brief Synthesizes re-entrant file-scope and hoisted function-local `static`
 * state reset functions, NULL-pointer parameter guards, allocator lifecycle
 * guards, and CST call-site fault-injection hooks (`CDD_PASS_TESTABLE`).
 */
cdd_c_error_t cdd_transform_testable(cdd_cst_tree_t *tree,
                                     const cdd_transform_config_t *config) {
  struct tst_live_drain_t *drains = NULL;
  size_t num_drains = 0u;
  int want_reset = 0;
  cdd_c_error_t rc;

  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config) {
    return CDD_C_SUCCESS;
  }

  want_reset = (!config->is_header_tu &&
                ((config->emit_reset_fn && config->emit_reset_fn[0] != '\0') ||
                 config->emit_tu_reset ||
                 (config->emit_tu_reset_prefix &&
                  config->emit_tu_reset_prefix[0] != '\0')));

  if (!want_reset && config->num_null_guard_fns == 0u &&
      config->num_lifecycle_specs == 0u && config->num_hook_calls == 0u) {
    return CDD_C_SUCCESS;
  }

  if (!tree->base_tokens) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }

  if (want_reset) {
    rc = testable_hoist_local_statics(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }

  rc = testable_apply_null_guards(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  rc = testable_apply_lifecycle(tree, config, &drains, &num_drains);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
  }

  rc = testable_apply_hook_calls(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
  }

  if (want_reset) {
    rc = testable_emit_reset_function(tree, config, drains, num_drains);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
    }
  }

  return tst_drains_free(drains, num_drains);
}
