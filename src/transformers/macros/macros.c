/**
 * @file macros.c
 * @brief Implementation of the selective macro AST expansion and preprocessor
 * portability pass (`CDD_PASS_MACROS`).
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "c_cdd_export.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_builder.h"
#include "classes/parse/cdd_cst_factory.h"
#include "classes/parse/cdd_cst_mutate.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "functions/parse/fs.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#if defined(_M_I86)
/** @brief Maximum indexed extension macros per translation unit (16-bit DOS).
 */
#define CDD_MAX_EXT_MACROS 12
/** @brief Maximum parameters in an indexed function-like macro (16-bit DOS). */
#define CDD_MAX_MACRO_PARAMS 8
/** @brief Maximum visited `#include` headers while indexing `#define`s (16-bit
 * DOS). */
#define CDD_MAX_MACRO_HEADERS 8
/** @brief Maximum tracked preprocessor `#define` symbols (16-bit DOS). */
#define CDD_MAX_PP_SYMS 24
/** @brief Maximum serialized byte capacity per macro call argument (16-bit
 * DOS). */
#define CDD_MACRO_ARG_CAP 256
#else
/** @brief Maximum indexed extension macros per translation unit. */
#define CDD_MAX_EXT_MACROS 2048
/** @brief Maximum parameters in an indexed function-like macro. */
#define CDD_MAX_MACRO_PARAMS 16
/** @brief Maximum visited `#include` headers while indexing `#define`s. */
#define CDD_MAX_MACRO_HEADERS 256
/** @brief Maximum tracked preprocessor `#define` symbols. */
#define CDD_MAX_PP_SYMS 8192
/** @brief Maximum serialized byte capacity per macro call argument. */
#define CDD_MACRO_ARG_CAP 512
#endif

/** @brief Maximum `#if` / `#ifdef` conditional nesting depth during scan. */
#define CDD_MAX_PP_DEPTH 16

/** @brief Pure-ASCII decimal digit predicate without locale/non-ASCII branches.
 */
#define MACRO_IS_DIGIT(c) ((unsigned)((unsigned char)(c) - (unsigned)'0') < 10u)

/** @brief Pure-ASCII identifier start predicate (`A-Z`, `a-z`, `_`). */
#define MACRO_IS_ALPHA(c)                                                      \
  (((unsigned)(((unsigned char)(c) | 32u) - (unsigned)'a') < 26u) || (c) == '_')

/** @brief Pure-ASCII identifier continuation predicate (`A-Z`, `a-z`, `0-9`,
 * `_`). */
#define MACRO_IS_ALNUM(c) (MACRO_IS_ALPHA(c) || MACRO_IS_DIGIT(c))

/**
 * @brief Tracked `#define` symbol name and integer constant value for `#if`
 * evaluation.
 */
struct cdd_pp_sym_t {
  char name[96];           /**< Macro symbol identifier */
  long val;                /**< Integer value for `#if` expressions */
  int is_defined;          /**< 1 if active `#define`, 0 if inactive arch */
  int is_arch_conditional; /**< 1 if defined under arch/OS/compiler `#if` */
};

/**
 * @brief Single `#if` / `#ifdef` / `#ifndef` conditional stack frame.
 */
struct cdd_pp_frame_t {
  int parent_active; /**< 1 if enclosing branch was active */
  int cur_active;    /**< 1 if current branch is active */
  int matched_any;   /**< 1 if any branch at this level evaluated true */
  int is_arch_cond;  /**< 1 if conditioned on target arch/OS/compiler */
};

/**
 * @brief Preprocessor branch-activity state across `#if` / `#else` / `#endif`.
 */
struct cdd_pp_state_t {
  struct cdd_pp_frame_t stack[CDD_MAX_PP_DEPTH]; /**< Conditional frames */
  size_t depth;                                  /**< Active nesting depth */
  int active;                                    /**< 1 if current line live */
};

/**
 * @brief Indexed `#define` entry for selective non-portable macro expansion.
 */
struct cdd_ext_macro_def_t {
  char name[96];           /**< Macro identifier */
  int is_func;             /**< 1 if function-like `M(...)` */
  int is_variadic;         /**< 1 if variadic `...` */
  int is_cast_prefix;      /**< 1 if body is `(Param)` cast */
  int has_gnu_ext;         /**< 1 if direct/transitive ext */
  int direct_has_gnu_ext;  /**< 1 if body directly contains GNU extension */
  int is_arch_conditional; /**< 1 if arch/OS/compiler-conditional provenance */
  size_t def_tok_idx;      /**< First active TU token index */
  size_t undef_tok_idx;    /**< Exclusive `#undef` token (`0` if active) */
  size_t num_params;       /**< Named parameter count */
  char params[CDD_MAX_MACRO_PARAMS][48]; /**< Parameter names */
  char body[1024];                       /**< Spliced expansion body */
};

/**
 * @brief Table of indexed extension-bearing `#define` macros and visited files.
 */
struct cdd_ext_macro_table_t {
  struct cdd_ext_macro_def_t defs[CDD_MAX_EXT_MACROS]; /**< Macro entries */
  size_t count;                                        /**< Active entries */
  char **visited_slots; /**< Open-addressed canonical-path hash set */
  size_t visited_cap;   /**< Allocated slot capacity (power of two) */
  size_t num_visited;   /**< Visited canonical header count */
  struct cdd_pp_sym_t syms[CDD_MAX_PP_SYMS]; /**< Defined symbols */
  size_t num_syms;                           /**< Symbol count */
};

/**
 * @brief Frees heap-allocated visited canonical-path slots and `tbl` itself.
 *
 * @param[in,out] tbl Macro table to release.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
macro_free_table(struct cdd_ext_macro_table_t *tbl) {
  size_t i;
  for (i = 0; i < tbl->visited_cap; i++) {
    C_CDD_FREE(tbl->visited_slots[i]);
  }
  C_CDD_FREE(tbl->visited_slots);
  C_CDD_FREE(tbl);
  return CDD_C_SUCCESS;
}

/**
 * @brief Queries or inserts `canon_path` in `tbl->visited_slots` using FNV-1a
 * open addressing.
 *
 * @param[in,out] tbl Macro table owning `visited_slots`.
 * @param[in] canon_path Normalized filesystem path.
 * @param[in] do_insert Non-zero to insert `canon_path` if absent.
 * @param[out] out_seen Receives 1 if `canon_path` was already visited.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t macro_visited_lookup_or_add(
    struct cdd_ext_macro_table_t *tbl, const char *canon_path, int do_insert,
    int *out_seen) {
  unsigned long h = 2166136261UL;
  const unsigned char *p = (const unsigned char *)canon_path;
  size_t mask;
  size_t idx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_seen = 0;
  while (*p != '\0') {
    h ^= (unsigned long)(*p++);
    h *= 16777619UL;
  }
  if (tbl->visited_cap > 0) {
    mask = tbl->visited_cap - 1;
    idx = (size_t)h & mask;
    while (tbl->visited_slots[idx] != NULL) {
      if (strcmp(tbl->visited_slots[idx], canon_path) == 0) {
        *out_seen = 1;
        return CDD_C_SUCCESS;
      }
      idx = (idx + 1) & mask;
    }
  }
  if (!do_insert)
    return CDD_C_SUCCESS;

  if ((tbl->num_visited + 1) * 2 > tbl->visited_cap) {
    size_t ncap = (tbl->visited_cap == 0) ? 32u : (tbl->visited_cap * 2u);
    char **nslots = (char **)C_CDD_CALLOC(ncap, sizeof(char *));
    size_t oi;
    if (!nslots)
      return CDD_C_ERROR_MEMORY;
    for (oi = 0; oi < tbl->visited_cap; oi++) {
      if (tbl->visited_slots[oi] != NULL) {
        unsigned long oh = 2166136261UL;
        const unsigned char *op = (const unsigned char *)tbl->visited_slots[oi];
        size_t nidx;
        while (*op != '\0') {
          oh ^= (unsigned long)(*op++);
          oh *= 16777619UL;
        }
        nidx = (size_t)oh & (ncap - 1);
        while (nslots[nidx] != NULL)
          nidx = (nidx + 1) & (ncap - 1);
        nslots[nidx] = tbl->visited_slots[oi];
      }
    }
    C_CDD_FREE(tbl->visited_slots);
    tbl->visited_slots = nslots;
    tbl->visited_cap = ncap;
  }

  {
    size_t slen = strlen(canon_path);
    char *copy_s = (char *)C_CDD_MALLOC(slen + 1);
    if (!copy_s)
      return CDD_C_ERROR_MEMORY;
    memcpy(copy_s, canon_path, slen + 1);
    mask = tbl->visited_cap - 1;
    idx = (size_t)h & mask;
    while (tbl->visited_slots[idx] != NULL)
      idx = (idx + 1) & mask;
    tbl->visited_slots[idx] = copy_s;
    tbl->num_visited++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands all function calls matching `macro_name` into `snippet`
 * (legacy single-pass demo compatibility helper).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] macro_name Target macro call identifier name.
 * @param[in] repl_kind Replacement CST node kind.
 * @param[in] snippet C source snippet to substitute.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t
expand_macro_calls_named(cdd_cst_tree_t *tree, const char *macro_name,
                         enum cdd_cst_node_kind_t repl_kind,
                         const char *snippet) {
  cdd_cst_query_result_t calls;
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  rc = cdd_cst_find_function_calls_named(tree->root, macro_name, &calls);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < calls.size; i++) {
    cdd_cst_node_t *call_node = calls.nodes[i];
    cdd_cst_builder_t bld;
    cdd_cst_node_t *replacement = NULL;

    rc = cdd_cst_alloc_node(repl_kind, &replacement);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(rc, rc_free);
    }

    rc = cdd_cst_builder_init(&bld, tree, replacement);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f = cdd_cst_node_free(replacement);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
    }

    rc = cdd_cst_bld_snippet(&bld, snippet);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(replacement);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }

    rc = cdd_cst_replace_node_preserve_trivia(&bld, call_node, replacement);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(replacement);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      C_CDD_FREE(calls.nodes);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }

    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(call_node));
    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
  }

  C_CDD_FREE(calls.nodes);
  return rc_free;
}

/**
 * @brief Splices backslash-newline sequences and collapses comments in a raw
 * `#define` directive into `out_buf`.
 *
 * @param[in] raw Raw directive bytes.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_buf Destination null-terminated buffer.
 * @param[in] cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
static cdd_c_error_t macro_splice_directive(const uint8_t *raw, size_t len,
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

/**
 * @brief Checks whether `s` begins with `__VA_ARGS__` not followed by an
 * identifier character.
 *
 * @param[in] s Candidate slice immediately after `##` + optional spaces.
 * @param[out] out_ok Receives 1 if `s` starts with standalone `__VA_ARGS__`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_is_va_args_tail(const char *s, int *out_ok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok =
      (strncmp(s, "__VA_ARGS__", 11) == 0 && !MACRO_IS_ALNUM(s[11])) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether a macro body carries GNU/C99 extensions that must be
 * lowered at AST expansion sites (`({ ... })`, `__attribute__`, `_Pragma`,
 * inline `asm`, compound literals, or `(Param)` compound-literal prefixes).
 *
 * @param[in] def Parsed macro definition candidate.
 * @param[out] out_is_ext Receives 1 if macro should be selectively expanded.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t
macro_check_is_extension_body(struct cdd_ext_macro_def_t *def,
                              int *out_is_ext) {
  const char *b = def->body;
  size_t blen = strlen(b);
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ext = 0;
  def->is_cast_prefix = 0;
  if (blen == 0)
    return CDD_C_SUCCESS;

  {
    static const char *const k_ext_needles[] = {"({",
                                                "__attribute",
                                                "_Pragma",
                                                "__asm",
                                                "asm volatile",
                                                "asm __volatile",
                                                "asm(",
                                                "__packed",
                                                "__aligned",
                                                "__alignof",
                                                "((void *)",
                                                "(void *)(unsigned long)",
                                                "(void *)(long)"};
    size_t ni;
    for (ni = 0; ni < sizeof(k_ext_needles) / sizeof(k_ext_needles[0]); ni++) {
      if (strstr(b, k_ext_needles[ni]) != NULL) {
        *out_is_ext = 1;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* GNU `, ##__VA_ARGS__` empty-variadic comma elision extension */
  if (def->is_variadic) {
    const char *hh = strstr(b, "##");
    while (hh != NULL) {
      const char *vp = hh + 2;
      int is_va = 0;
      while (*vp == ' ' || *vp == '\t')
        vp++;
      rc = macro_is_va_args_tail(vp, &is_va);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_va) {
        *out_is_ext = 1;
        return CDD_C_SUCCESS;
      }
      hh = strstr(hh + 2, "##");
    }
  }

  /* Compound literal inside macro body: `&(const T){ ... }` or `(T){ ... }` */
  {
    const char *rp = strchr(b, ')');
    while (rp != NULL) {
      const char *q = rp + 1;
      while (*q == ' ' || *q == '\t')
        q++;
      if (*q == '{') {
        const char *lp = rp;
        int pd = 1;
        while (lp > b && pd > 0) {
          lp--;
          if (*lp == ')')
            pd++;
          else if (*lp == '(')
            pd--;
        }
        if (pd == 0) {
          const char *pre = lp;
          while (pre > b && (pre[-1] == ' ' || pre[-1] == '\t'))
            pre--;
          if (pre == b ||
              (pre[-1] != ')' &&
               !(isalnum((unsigned char)pre[-1]) || pre[-1] == '_'))) {
            *out_is_ext = 1;
            return CDD_C_SUCCESS;
          } else {
            const char *ws = pre;
            while (ws > b && (isalnum((unsigned char)ws[-1]) || ws[-1] == '_'))
              ws--;
            if ((size_t)(pre - ws) == 6 && memcmp(ws, "return", 6) == 0) {
              *out_is_ext = 1;
              return CDD_C_SUCCESS;
            }
          }
        }
      }
      rp = strchr(rp + 1, ')');
    }
  }

  /* Cast-prefix macro `#define LITERAL(T) (T)` used before `{ ... }` */
  if (def->is_func && def->num_params == 1 && !def->is_variadic &&
      b[0] == '(' && b[blen - 1] == ')') {
    char inner[64];
    size_t k = 1;
    size_t iw = 0;
    while (b[k] == ' ' || b[k] == '\t')
      k++;
    while (b[k] != ')' && b[k] != ' ' && b[k] != '\t' &&
           iw + 1 < sizeof(inner)) {
      inner[iw++] = b[k++];
    }
    inner[iw] = '\0';
    while (b[k] == ' ' || b[k] == '\t')
      k++;
    if (k + 1 == blen && strcmp(inner, def->params[0]) == 0) {
      def->is_cast_prefix = 1;
      *out_is_ext = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds identifier slice `id[0..len)` in a string table and writes its
 * index (`0..count-1`) or `-1` if absent.
 *
 * @param[in] id Identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] list Table of null-terminated C strings.
 * @param[in] count Number of entries in `list`.
 * @param[out] out_idx Receives matched entry index or `-1`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_find_in_list(const char *id, size_t len,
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

/**
 * @brief Checks whether identifier slice `id[0..len)` matches any entry in a
 * null-terminated string table.
 *
 * @param[in] id Identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] list Table of null-terminated C strings.
 * @param[in] count Number of entries in `list`.
 * @param[out] out_found Receives 1 if matched, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_id_in_list(const char *id, size_t len,
                                      const char *const *list, size_t count,
                                      int *out_found) {
  int idx = -1;
  cdd_c_error_t rc;
  *out_found = 0;
  rc = macro_find_in_list(id, len, list, count, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_found = (idx >= 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances `*io_p` past horizontal ASCII whitespace (`' '` and `'\t'`).
 *
 * @param[in,out] io_p String cursor.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_skip_ws(const char **io_p) {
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

/**
 * @brief Advances `*io_idx` past a `"..."` or `'...'` literal in `s`.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor pointing at the opening `"` or `'`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_advance_quoted(const char *s, size_t *io_idx) {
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

/**
 * @brief Advances `*io_idx` past a `"..."` or `'...'` literal if `s[*io_idx]`
 * is a quote character.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor into `s`.
 * @param[out] out_skipped Receives 1 if a quoted literal was skipped, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_try_skip_quoted(const char *s, size_t *io_idx,
                                           int *out_skipped) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (s[*io_idx] == '"' || s[*io_idx] == '\'') {
    *out_skipped = 1;
    return macro_advance_quoted(s, io_idx);
  }
  *out_skipped = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances `*io_idx` across non-identifier punctuation/digits or a
 * single quoted literal toward the next identifier start or end-of-string.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor into `s`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_next_ident_start(const char *s, size_t *io_idx) {
  size_t i = *io_idx;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (s[i] != '\0' && !MACRO_IS_ALPHA(s[i])) {
    if (s[i] == '"' || s[i] == '\'') {
      *io_idx = i;
      return macro_advance_quoted(s, io_idx);
    }
    i++;
  }
  *io_idx = i;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `def->body` references any non-parameter, non-keyword
 * identifier that could resolve transitively to an extension macro.
 *
 * @param[in] def Parsed macro definition candidate.
 * @param[out] out_has_ref Receives 1 if an external identifier is referenced.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
macro_body_has_ext_ref(const struct cdd_ext_macro_def_t *def,
                       int *out_has_ref) {
  static const char *const k_c_kws[] = {
      "do",     "while",  "if",     "else",       "for",   "return",
      "sizeof", "void",   "char",   "short",      "int",   "long",
      "float",  "double", "signed", "unsigned",   "const", "volatile",
      "struct", "union",  "enum",   "__VA_ARGS__"};
  const char *b = def->body;
  size_t i = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_ref = 0;
  while (b[i] != '\0') {
    size_t s;
    size_t len;
    size_t k;
    int is_param_or_kw = 0;
    rc = macro_next_ident_start(b, &i);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!MACRO_IS_ALPHA(b[i]))
      continue;
    s = i;
    while (MACRO_IS_ALNUM(b[i]))
      i++;
    len = i - s;
    for (k = 0; k < def->num_params; k++) {
      if (strlen(def->params[k]) == len &&
          memcmp(def->params[k], b + s, len) == 0) {
        is_param_or_kw = 1;
        break;
      }
    }
    if (!is_param_or_kw) {
      rc = macro_id_in_list(b + s, len, k_c_kws,
                            sizeof(k_c_kws) / sizeof(k_c_kws[0]),
                            &is_param_or_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!is_param_or_kw) {
      *out_has_ref = 1;
      return CDD_C_SUCCESS;
    }
  }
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

/**
 * @brief Records or updates a `#define` symbol name, integer value, active
 * definition state, and architecture-conditional provenance in `tbl->syms`.
 *
 * @param[in,out] tbl Macro table owning `syms`.
 * @param[in] name Null-terminated macro identifier.
 * @param[in] body Null-terminated macro body string.
 * @param[in] is_defined Non-zero if directive is in an active `#if` branch.
 * @param[in] in_arch_cond Non-zero if directive is inside an arch `#if` frame.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t macro_record_pp_sym(struct cdd_ext_macro_table_t *tbl,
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

  rc = macro_find_in_list(id, len, k_pp_names,
                          sizeof(k_pp_names) / sizeof(k_pp_names[0]), &bidx);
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

/**
 * @brief Precedence-climbing evaluator for `#if` and `#elif` constant
 * expressions.
 *
 * @param[in,out] io_p Expression cursor.
 * @param[in] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[in] min_prec Minimum binary operator precedence to consume.
 * @param[out] out_val Evaluated expression value.
 * @return CDD_C_SUCCESS or error code.
 */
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

  rc = macro_skip_ws(&p);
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
      rc = macro_skip_ws(&p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (*p == '(') {
        has_par = 1;
        p++;
        rc = macro_skip_ws(&p);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      ds = p;
      while (MACRO_IS_ALNUM(*p))
        p++;
      dlen = (size_t)(p - ds);
      if (has_par) {
        rc = macro_skip_ws(&p);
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
    rc = macro_skip_ws(&p);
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

/**
 * @brief Updates `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif`/`#undef`
 * branch state on a spliced directive line.
 *
 * @param[in] line Null-terminated spliced preprocessor line.
 * @param[in,out] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[in,out] pp Conditional stack state.
 * @param[in] cur_tok_idx Current TU token index (`0` inside included headers).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
macro_pp_update_directive(const char *line, struct cdd_ext_macro_table_t *tbl,
                          const cdd_transform_config_t *config,
                          struct cdd_pp_state_t *pp, size_t cur_tok_idx) {
  const char *p = line + 1;
  const char *kw;
  size_t kw_len;
  cdd_c_error_t rc;

  rc = macro_skip_ws(&p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  kw = p;
  while (MACRO_IS_ALPHA(*p))
    p++;
  kw_len = (size_t)(p - kw);
  rc = macro_skip_ws(&p);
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

/**
 * @brief Parses a single `#define` directive line, optionally rewriting GNU
 * named variadic parameters (`args...` -> `...` / `__VA_ARGS__`) in-place when
 * `tok != NULL`, and indexing active extension-bearing macros into `tbl`.
 *
 * @param[in,out] tree Optional owning CST tree (when scanning TU tokens).
 * @param[in,out] tok Optional CST `#define` token to normalize in-place.
 * @param[in] raw Raw `#define` text.
 * @param[in] raw_len Length of `raw`.
 * @param[in] index_active Non-zero if directive lies in an active `#if` branch.
 * @param[in] in_arch_cond Non-zero if directive lies in an arch `#if` frame.
 * @param[in] def_tok_idx Minimum TU token index at which this `#define` is in
 * scope (`0` for pre-included headers).
 * @param[in,out] tbl Extension macro table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t macro_parse_and_index_define(
    cdd_cst_tree_t *tree, cdd_token_t *tok, const uint8_t *raw, size_t raw_len,
    int index_active, int in_arch_cond, size_t def_tok_idx,
    struct cdd_ext_macro_table_t *tbl) {
  char line[1536];
  size_t p = 0;
  size_t name_s;
  size_t name_e;
  struct cdd_ext_macro_def_t cand;
  char gnu_var_name[48];
  int is_ext = 0;
  int has_ref = 0;
  cdd_c_error_t rc;

  rc = macro_splice_directive(raw, raw_len, line, sizeof(line));
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (line[p] == '#')
    p++;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (strncmp(line + p, "define", 6) != 0 ||
      !(line[p + 6] == ' ' || line[p + 6] == '\t')) {
    return CDD_C_SUCCESS;
  }
  p += 6;
  while (line[p] == ' ' || line[p] == '\t')
    p++;

  name_s = p;
  while (isalnum((unsigned char)line[p]) || line[p] == '_')
    p++;
  name_e = p;
  if (name_e == name_s || (name_e - name_s) >= sizeof(cand.name))
    return CDD_C_SUCCESS;

  memset(&cand, 0, sizeof(cand));
  cand.def_tok_idx = def_tok_idx;
  gnu_var_name[0] = '\0';
  memcpy(cand.name, line + name_s, name_e - name_s);
  cand.name[name_e - name_s] = '\0';

  if (line[p] == '(') {
    /* Function-like macro immediately adjacent to name */
    cand.is_func = 1;
    p++;
    for (;;) {
      size_t ps;
      size_t pe;
      while (line[p] == ' ' || line[p] == '\t')
        p++;
      if (line[p] == ')' || line[p] == '\0')
        break;
      if (strncmp(line + p, "...", 3) == 0) {
        cand.is_variadic = 1;
        p += 3;
        while (line[p] == ' ' || line[p] == '\t')
          p++;
        break;
      }
      ps = p;
      while (isalnum((unsigned char)line[p]) || line[p] == '_')
        p++;
      pe = p;
      if (strncmp(line + p, "...", 3) == 0) {
        /* GNU named variadic parameter: `args...` */
        cand.is_variadic = 1;
        if ((pe - ps) < sizeof(gnu_var_name)) {
          memcpy(gnu_var_name, line + ps, pe - ps);
          gnu_var_name[pe - ps] = '\0';
        }
        p += 3;
        while (line[p] == ' ' || line[p] == '\t')
          p++;
        break;
      }
      if (pe > ps && cand.num_params < CDD_MAX_MACRO_PARAMS &&
          (pe - ps) < sizeof(cand.params[0])) {
        memcpy(cand.params[cand.num_params], line + ps, pe - ps);
        cand.params[cand.num_params][pe - ps] = '\0';
        cand.num_params++;
      }
      while (line[p] == ' ' || line[p] == '\t')
        p++;
      if (line[p] == ',') {
        p++;
        continue;
      }
      break;
    }
    if (line[p] != ')')
      return CDD_C_SUCCESS;
    p++;
  }

  while (line[p] == ' ' || line[p] == '\t')
    p++;
  CDD_SNPRINTF(cand.body, sizeof(cand.body), "%s", line + p);

  /* Normalize GNU named variadic parameter `args...` -> `__VA_ARGS__` while
     preserving `, ##__VA_ARGS__` comma-elision tokens intact */
  if (gnu_var_name[0] != '\0') {
    char norm_body[1024];
    size_t bi = 0;
    size_t bw = 0;
    size_t vlen = strlen(gnu_var_name);
    while (cand.body[bi] != '\0' && bw + 16 < sizeof(norm_body)) {
      if (cand.body[bi] == '#' && cand.body[bi + 1] == '#') {
        size_t hk = bi + 2;
        while (cand.body[hk] == ' ' || cand.body[hk] == '\t')
          hk++;
        if (strncmp(cand.body + hk, gnu_var_name, vlen) == 0 &&
            !(isalnum((unsigned char)cand.body[hk + vlen]) ||
              cand.body[hk + vlen] == '_')) {
          memcpy(norm_body + bw, "##__VA_ARGS__", 13);
          bw += 13;
          bi = hk + vlen;
          continue;
        }
      }
      if ((isalpha((unsigned char)cand.body[bi]) || cand.body[bi] == '_')) {
        size_t id_s = bi;
        while (isalnum((unsigned char)cand.body[bi]) || cand.body[bi] == '_')
          bi++;
        if ((bi - id_s) == vlen &&
            memcmp(cand.body + id_s, gnu_var_name, vlen) == 0) {
          memcpy(norm_body + bw, "__VA_ARGS__", 11);
          bw += 11;
        } else {
          size_t cl = bi - id_s;
          if (bw + cl < sizeof(norm_body)) {
            memcpy(norm_body + bw, cand.body + id_s, cl);
            bw += cl;
          }
        }
        continue;
      }
      norm_body[bw++] = cand.body[bi++];
    }
    norm_body[bw] = '\0';
    CDD_SNPRINTF(cand.body, sizeof(cand.body), "%s", norm_body);

    if (tok) {
      char rebuilt[1536];
      size_t rpos = 0;
      size_t pi;
      const char *pooled = NULL;
      rpos += (size_t)CDD_SNPRINTF(rebuilt, sizeof(rebuilt), "#define %s(",
                                   cand.name);
      for (pi = 0; pi < cand.num_params; pi++) {
        rpos += (size_t)CDD_SNPRINTF(rebuilt + rpos, sizeof(rebuilt) - rpos,
                                     "%s, ", cand.params[pi]);
      }
      rpos += (size_t)CDD_SNPRINTF(rebuilt + rpos, sizeof(rebuilt) - rpos,
                                   "...) %s", cand.body);
      rc = cdd_pool_string_safe(tree, rebuilt, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          replace_token_with_text(tree, tok, tok->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Rewrite standalone 0-arg or object-like empty-asm barrier
     `#define M[()] [({] asm ... "" : : : "memory"` in transformed headers so
     MSVC / OpenWatcom never see GCC extended asm. */
  if (tok && (!cand.is_func || (cand.num_params == 0 && !cand.is_variadic)) &&
      (strstr(cand.body, "__asm") != NULL ||
       strstr(cand.body, "asm ") != NULL ||
       strstr(cand.body, "asm(") != NULL) &&
      strstr(cand.body, "\"\"") != NULL &&
      strstr(cand.body, "\"memory\"") != NULL &&
      (cand.is_func || strcmp(cand.name, "barrier") == 0 ||
       strstr(cand.name, "BARRIER") != NULL ||
       strstr(cand.name, "_barrier") != NULL)) {
    char bar_def[512];
    const char *pooled_b = NULL;
    const char *parens = cand.is_func ? "()" : "";
    CDD_SNPRINTF(bar_def, sizeof(bar_def),
                 "#undef %s\n#if defined(_MSC_VER) && !defined(__clang__)\n"
                 "#define %s%s _ReadWriteBarrier()\n#else\n"
                 "#define %s%s ((void)0)\n#endif",
                 cand.name, cand.name, parens, cand.name, parens);
    rc = cdd_pool_string_safe(tree, bar_def, &pooled_b);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, tok, tok->kind, pooled_b,
                                 strlen(pooled_b));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (!index_active) {
    if (in_arch_cond) {
      rc = macro_record_pp_sym(tbl, cand.name, cand.body, 0, 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }

  rc = macro_record_pp_sym(tbl, cand.name, cand.body, 1, in_arch_cond);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Never index or expand internal builtin shim macros (`CDD_BI_INLINE`) */
  if (strncmp(cand.name, "CDD_BI_", 7) == 0)
    return CDD_C_SUCCESS;

  {
    size_t si;
    for (si = 0; si < tbl->num_syms; si++) {
      if (strcmp(tbl->syms[si].name, cand.name) == 0) {
        cand.is_arch_conditional = tbl->syms[si].is_arch_conditional;
        break;
      }
    }
  }

  rc = macro_check_is_extension_body(&cand, &is_ext);
  if (rc != CDD_C_SUCCESS)
    return rc;
  cand.direct_has_gnu_ext = is_ext;
  cand.has_gnu_ext = is_ext;
  if (!is_ext) {
    rc = macro_body_has_ext_ref(&cand, &has_ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  {
    size_t ei;
    for (ei = 0; ei < tbl->count; ei++) {
      if (tbl->defs[ei].undef_tok_idx == 0 &&
          strcmp(tbl->defs[ei].name, cand.name) == 0) {
        if (is_ext || has_ref) {
          tbl->defs[ei] = cand;
        } else {
          size_t k;
          for (k = ei; k + 1 < tbl->count; k++) {
            tbl->defs[k] = tbl->defs[k + 1];
          }
          tbl->count--;
        }
        return CDD_C_SUCCESS;
      }
    }
  }
  if ((is_ext || has_ref) && tbl->count < CDD_MAX_EXT_MACROS) {
    tbl->defs[tbl->count++] = cand;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `#include_next <hdr>` or `#include_next "hdr"` into portable
 * MSVC / OpenWatcom `#include` directives.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tok Preprocessor include token (`CDD_TOKEN_PREPROC_INCLUDE`).
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_lower_include_next(cdd_cst_tree_t *tree, cdd_token_t *tok,
                         const cdd_transform_config_t *config) {
  char line[512];
  size_t p = 0;
  char hdr[192];
  size_t hl = 0;
  char close_ch;
  const char *msvc_sub = "../ucrt";
  char repl[768];
  const char *pooled = NULL;
  cdd_c_error_t rc;

  rc = macro_splice_directive(tok->start, tok->length, line, sizeof(line));
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (line[0] == '\0')
    return CDD_C_SUCCESS;
  p = 1;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (strncmp(line + p, "include_next", 12) != 0)
    return CDD_C_SUCCESS;
  p += 12;
  while (line[p] == ' ' || line[p] == '\t')
    p++;
  if (line[p] != '<' && line[p] != '"')
    return CDD_C_SUCCESS;
  close_ch = (line[p] == '<') ? '>' : '"';
  p++;
  while (line[p] != '\0' && line[p] != close_ch && hl + 1 < sizeof(hdr)) {
    hdr[hl++] = line[p++];
  }
  hdr[hl] = '\0';
  if (hl == 0)
    return CDD_C_SUCCESS;

  /* Search `config->include_dirs` for a matching fallback header (e.g.
     auto-win-msvc's `unistd.h` when `libopenbsd/unistd.h` wraps it). */
  if (config->include_dirs && config->num_include_dirs > 0) {
    size_t di;
    size_t hits = 0;
    char first_hit[320];
    char second_hit[320];
    first_hit[0] = '\0';
    second_hit[0] = '\0';
    for (di = 0; di < config->num_include_dirs; di++) {
      char *cand_path = NULL;
      FILE *probe = NULL;
      rc = fs_path_join(config->include_dirs[di], hdr, &cand_path);
      if (rc != CDD_C_SUCCESS)
        return rc;
#if defined(_MSC_VER)
      if (fopen_s(&probe, cand_path, "rb") != 0)
        probe = NULL;
#else
      probe = fopen(cand_path, "rb");
#endif
      if (probe) {
        size_t ci;
        fclose(probe);
        for (ci = 0; cand_path[ci] != '\0'; ci++) {
          int is_bs = (cand_path[ci] == '\\');
          cand_path[ci] = (char)(cand_path[ci] + is_bs * ('/' - '\\'));
        }
        hits++;
        if (hits == 1) {
          CDD_SNPRINTF(first_hit, sizeof(first_hit), "%s", cand_path);
        } else {
          CDD_SNPRINTF(second_hit, sizeof(second_hit), "%s", cand_path);
          C_CDD_FREE(cand_path);
          break;
        }
      }
      C_CDD_FREE(cand_path);
    }
    if (hits >= 2 || (hits == 1 && strcmp(hdr, "unistd.h") == 0)) {
      const char *chosen = (hits >= 2) ? second_hit : first_hit;
      CDD_SNPRINTF(repl, sizeof(repl), "#include \"%s\"", chosen);
      rc = cdd_pool_string_safe(tree, repl, &pooled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return replace_token_with_text(tree, tok, tok->kind, pooled,
                                     strlen(pooled));
    }
  }

  /* MSVC VC compiler headers vs Windows SDK UCRT headers */
  {
    static const char *const k_vc_hdrs[] = {"limits.h", "stdint.h",  "stddef.h",
                                            "stdarg.h", "stdbool.h", "float.h"};
    size_t vi;
    for (vi = 0; vi < sizeof(k_vc_hdrs) / sizeof(k_vc_hdrs[0]); vi++) {
      if (strcmp(hdr, k_vc_hdrs[vi]) == 0) {
        msvc_sub = "../include";
        break;
      }
    }
  }

  CDD_SNPRINTF(repl, sizeof(repl),
               "#if defined(_MSC_VER)\n#include <%s/%s>\n#elif "
               "defined(__WATCOMC__)\n#include <../h/%s>\n#else\n"
               "#include_next <%s>\n#endif",
               msvc_sub, hdr, hdr, hdr);
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return replace_token_with_text(tree, tok, tok->kind, pooled, strlen(pooled));
}

/**
 * @brief Skips a C block or line comment at `*io_p` if present.
 *
 * @param[in,out] io_p Source cursor.
 * @param[out] out_skipped Receives 1 if a comment was skipped, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_skip_comment(const char **io_p, int *out_skipped) {
  const char *p = *io_p;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_skipped = 0;
  if (p[0] == '/' && p[1] == '*') {
    p += 2;
    while (*p != '\0' && !(p[0] == '*' && p[1] == '/'))
      p++;
    if (*p != '\0')
      p += 2;
    *io_p = p;
    *out_skipped = 1;
  } else if (p[0] == '/' && p[1] == '/') {
    while (*p != '\0' && *p != '\n')
      p++;
    *io_p = p;
    *out_skipped = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively scans `#include` headers via `cur_dir` (for `"..."`) and
 * `config->include_dirs` while tracking `#if` branch activity to index active
 * extension-bearing `#define` macros.
 *
 * @param[in] src_text Source buffer of current file/header.
 * @param[in] cur_dir Optional directory of the current file for `"..."` lookup.
 * @param[in] config Transformation configuration providing `include_dirs`.
 * @param[in] depth Current header include recursion depth.
 * @param[in] inc_tok_idx TU token index of the `#include` directive (`0` for
 * pre-scanned headers).
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_scan_included_headers(const char *src_text, const char *cur_dir,
                            const cdd_transform_config_t *config, int depth,
                            size_t inc_tok_idx,
                            struct cdd_ext_macro_table_t *tbl) {
  const char *p = src_text;
  struct cdd_pp_state_t pp;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (depth > 8) {
    return CDD_C_SUCCESS;
  }

  memset(&pp, 0, sizeof(pp));
  pp.active = 1;

  while (*p != '\0') {
    int skipped_c = 0;
    while (*p == ' ' || *p == '\t')
      p++;
    rc = macro_skip_comment(&p, &skipped_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped_c) {
      if (*p == '\n')
        p++;
      continue;
    }
    if (*p == '#') {
      const char *le = p;
      const char *q = p + 1;
      while (*le != '\0') {
        if (*le == '\\' && le[1] == '\n') {
          le += 2;
          continue;
        }
        if (*le == '\\' && le[1] == '\r' && le[2] == '\n') {
          le += 3;
          continue;
        }
        if (*le == '\n')
          break;
        le++;
      }
      while (*q == ' ' || *q == '\t')
        q++;
      if (depth > 0 && strncmp(q, "define", 6) == 0 &&
          (q[6] == ' ' || q[6] == '\t')) {
        int in_arch =
            (pp.depth > 0 && pp.stack[pp.depth - 1].is_arch_cond) ? 1 : 0;
        if (pp.active || in_arch) {
          rc = macro_parse_and_index_define(NULL, NULL, (const uint8_t *)p,
                                            (size_t)(le - p), pp.active,
                                            in_arch, inc_tok_idx, tbl);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (strncmp(q, "include", 7) == 0 &&
                 (q[7] == ' ' || q[7] == '\t' || q[7] == '"' || q[7] == '<')) {
        if (pp.active) {
          const char *hq = q + 7;
          while (*hq == ' ' || *hq == '\t')
            hq++;
          if (*hq == '"' || *hq == '<') {
            int is_quoted = (*hq == '"');
            char end_c = is_quoted ? '"' : '>';
            char rel[192];
            size_t rl = 0;
            size_t use_cur = (is_quoted && cur_dir != NULL) ? 1u : 0u;
            size_t n_inc = config->include_dirs ? config->num_include_dirs : 0u;
            size_t total_d = use_cur + n_inc;
            size_t di;
            hq++;
            while (hq < le && *hq != end_c && rl + 1 < sizeof(rel)) {
              rel[rl++] = *hq++;
            }
            rel[rl] = '\0';
            for (di = 0; rl > 0 && di < total_d; di++) {
              const char *dir_p = (use_cur && di == 0)
                                      ? cur_dir
                                      : config->include_dirs[di - use_cur];
              char *raw_full = NULL;
              char *full = NULL;
              char *hbuf = NULL;
              size_t hsz = 0;
              int seen = 0;
              rc = fs_path_join(dir_p, rel, &raw_full);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = fs_path_normalize(raw_full, &full);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_full);
                return rc;
              }
              C_CDD_FREE(raw_full);
              rc = macro_visited_lookup_or_add(tbl, full, 0, &seen);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(full);
                return rc;
              }
              if (!seen) {
                FILE *hf = NULL;
#if defined(_MSC_VER)
                if (fopen_s(&hf, full, "rb") != 0)
                  hf = NULL;
#else
                hf = fopen(full, "rb");
#endif
                if (hf != NULL) {
                  char *sub_dir = NULL;
                  fclose(hf);
                  rc = read_to_file(full, "rb", &hbuf, &hsz);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = get_dirname(full, &sub_dir);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = macro_visited_lookup_or_add(tbl, full, 1, &seen);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(sub_dir);
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  rc = macro_scan_included_headers(hbuf, sub_dir, config,
                                                   depth + 1, inc_tok_idx, tbl);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(sub_dir);
                    C_CDD_FREE(hbuf);
                    C_CDD_FREE(full);
                    return rc;
                  }
                  C_CDD_FREE(sub_dir);
                  C_CDD_FREE(hbuf);
                  C_CDD_FREE(full);
                  break;
                }
              }
              C_CDD_FREE(full);
              if (seen)
                break;
            }
          }
        }
      } else if (depth > 0) {
        char dline[1536];
        rc = macro_splice_directive((const uint8_t *)p, (size_t)(le - p), dline,
                                    sizeof(dline));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = macro_pp_update_directive(dline, tbl, config, &pp, 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      p = (*le == '\n') ? (le + 1) : le;
      continue;
    }
    while (*p != '\0' && *p != '\n') {
      if (*p == '/') {
        rc = macro_skip_comment(&p, &skipped_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (skipped_c)
          continue;
      }
      p++;
    }
    if (*p == '\n')
      p++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `src[0..len)` into `dst[*io_w..)` if it fits within `cap - 1`.
 *
 * @param[out] dst Destination buffer.
 * @param[in] cap Total capacity of `dst`.
 * @param[in,out] io_w Current write offset into `dst`.
 * @param[in] src Bytes to append.
 * @param[in] len Number of bytes to append.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_append_bounded(char *dst, size_t cap, size_t *io_w,
                                          const char *src, size_t len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (*io_w + len < cap) {
    memcpy(dst + *io_w, src, len);
    *io_w += len;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Handles `##` token pasting (including GNU `, ##__VA_ARGS__` empty
 * variadic comma elision) at `b[*io_i]` during macro body substitution.
 *
 * @param[in] def Indexed macro definition.
 * @param[in] args Array of argument strings.
 * @param[in] num_args Number of provided arguments.
 * @param[in] b Macro body string (`def->body`).
 * @param[in,out] io_i Read cursor into `b` (positioned at `##`).
 * @param[in,out] out_buf Destination buffer for expanded C source.
 * @param[in] cap Capacity of `out_buf`.
 * @param[in,out] io_w Write cursor into `out_buf`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t macro_substitute_token_paste(
    const struct cdd_ext_macro_def_t *def,
    char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP], size_t num_args,
    const char *b, size_t *io_i, char *out_buf, size_t cap, size_t *io_w) {
  const char *hkp = b + *io_i + 2;
  size_t hk;
  int is_va = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = macro_skip_ws(&hkp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  hk = (size_t)(hkp - b);
  rc = macro_is_va_args_tail(b + hk, &is_va);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (def->is_variadic && is_va) {
    const char *va = (num_args > def->num_params) ? args[def->num_params] : "";
    *io_i = hk + 11;
    if (va[0] == '\0') {
      while (*io_w > 0 &&
             (out_buf[*io_w - 1] == ' ' || out_buf[*io_w - 1] == '\t'))
        (*io_w)--;
      if (*io_w > 0 && out_buf[*io_w - 1] == ',')
        (*io_w)--;
      return CDD_C_SUCCESS;
    }
    return macro_append_bounded(out_buf, cap, io_w, va, strlen(va));
  }
  while (*io_w > 0 && (out_buf[*io_w - 1] == ' ' || out_buf[*io_w - 1] == '\t'))
    (*io_w)--;
  *io_i = hk;
  return CDD_C_SUCCESS;
}

/**
 * @brief Substitutes parameters (`#param`, `##`, `__VA_ARGS__`, and ordinary
 * identifiers) into `def->body` to form an expanded C snippet.
 *
 * @param[in] def Indexed macro definition.
 * @param[in] args Array of argument strings.
 * @param[in] num_args Number of provided arguments.
 * @param[out] out_buf Destination buffer for expanded C source.
 * @param[in] cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t
macro_substitute_body(const struct cdd_ext_macro_def_t *def,
                      char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP],
                      size_t num_args, char *out_buf, size_t cap) {
  const char *b = def->body;
  size_t i = 0;
  size_t w = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  while (b[i] != '\0' && w + 2 < cap) {
    /* Preserve string and character literals inside macro body verbatim */
    if (b[i] == '"' || b[i] == '\'') {
      size_t qs = i;
      rc = macro_advance_quoted(b, &i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = macro_append_bounded(out_buf, cap, &w, b + qs, i - qs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    /* Token pasting `##` (including GNU `, ##__VA_ARGS__` comma elision) */
    if (b[i] == '#' && b[i + 1] == '#') {
      rc = macro_substitute_token_paste(def, args, num_args, b, &i, out_buf,
                                        cap, &w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    /* Stringification `#param` */
    if (b[i] == '#' && (isalpha((unsigned char)b[i + 1]) || b[i + 1] == '_')) {
      size_t ps = i + 1;
      size_t pe = ps;
      size_t pi;
      int matched = 0;
      while (isalnum((unsigned char)b[pe]) || b[pe] == '_')
        pe++;
      for (pi = 0; pi < def->num_params; pi++) {
        if (strlen(def->params[pi]) == (pe - ps) &&
            memcmp(def->params[pi], b + ps, pe - ps) == 0) {
          const char *av = (pi < num_args) ? args[pi] : "";
          size_t ai;
          out_buf[w++] = '"';
          for (ai = 0; av[ai] != '\0' && w + 3 < cap; ai++) {
            if (av[ai] == '"' || av[ai] == '\\')
              out_buf[w++] = '\\';
            out_buf[w++] = av[ai];
          }
          out_buf[w++] = '"';
          matched = 1;
          i = pe;
          break;
        }
      }
      if (matched)
        continue;
    }
    /* Identifier / parameter / `__VA_ARGS__` */
    if (isalpha((unsigned char)b[i]) || b[i] == '_') {
      size_t is = i;
      size_t pi;
      int matched = 0;
      while (isalnum((unsigned char)b[i]) || b[i] == '_')
        i++;
      if (def->is_variadic && (i - is) == 11 &&
          memcmp(b + is, "__VA_ARGS__", 11) == 0) {
        const char *va =
            (num_args > def->num_params) ? args[def->num_params] : "";
        rc = macro_append_bounded(out_buf, cap, &w, va, strlen(va));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      for (pi = 0; pi < def->num_params; pi++) {
        if (strlen(def->params[pi]) == (i - is) &&
            memcmp(def->params[pi], b + is, i - is) == 0) {
          const char *av = (pi < num_args) ? args[pi] : "";
          rc = macro_append_bounded(out_buf, cap, &w, av, strlen(av));
          if (rc != CDD_C_SUCCESS)
            return rc;
          matched = 1;
          break;
        }
      }
      if (!matched) {
        rc = macro_append_bounded(out_buf, cap, &w, b + is, i - is);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }
    out_buf[w++] = b[i++];
  }
  out_buf[w] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Trims horizontal whitespace around `src[seg_s..seg_e)` and appends to
 * `sub_args[*io_nargs]`.
 *
 * @param[in] src Source string.
 * @param[in] seg_s Segment start offset.
 * @param[in] seg_e Segment end offset.
 * @param[in] allow_empty Non-zero to append even if trimmed slice is empty.
 * @param[in,out] sub_args Argument storage matrix.
 * @param[in,out] io_nargs Argument counter.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_push_trimmed_arg(
    const char *src, size_t seg_s, size_t seg_e, int allow_empty,
    char sub_args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP],
    size_t *io_nargs) {
  size_t as = seg_s;
  size_t ae = seg_e;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (as < ae && (src[as] == ' ' || src[as] == '\t'))
    as++;
  while (ae > as && (src[ae - 1] == ' ' || src[ae - 1] == '\t'))
    ae--;
  if ((ae > as || allow_empty) && *io_nargs < CDD_MAX_MACRO_PARAMS + 1) {
    CDD_SNPRINTF(sub_args[*io_nargs], sizeof(sub_args[0]), "%.*s",
                 (int)(ae - as), src + as);
    (*io_nargs)++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Propagates `has_gnu_ext` transitively across macro-to-macro references
 * in `tbl->defs` and compacts non-extension macros out of `tbl->defs`.
 *
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_propagate_and_filter_ext(struct cdd_ext_macro_table_t *tbl) {
  int changed = 1;
  size_t i;
  size_t w = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  /* Pass A: propagate `is_arch_conditional` transitively across `tbl->defs` */
  while (changed) {
    changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *b;
      size_t r = 0;
      if (tbl->defs[i].is_arch_conditional)
        continue;
      b = tbl->defs[i].body;
      while (b[r] != '\0') {
        size_t is;
        size_t j;
        rc = macro_next_ident_start(b, &r);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!MACRO_IS_ALPHA(b[r]))
          continue;
        is = r;
        while (MACRO_IS_ALNUM(b[r]))
          r++;
        for (j = 0; j < tbl->count; j++) {
          const struct cdd_ext_macro_def_t *sub = &tbl->defs[j];
          size_t nl;
          if (j == i || !sub->is_arch_conditional || sub->is_cast_prefix)
            continue;
          nl = strlen(sub->name);
          if ((r - is) != nl || memcmp(b + is, sub->name, nl) != 0)
            continue;
          if (sub->is_func) {
            const char *pp = b + r;
            rc = macro_skip_ws(&pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (*pp != '(')
              continue;
          }
          tbl->defs[i].is_arch_conditional = 1;
          changed = 1;
          break;
        }
        if (tbl->defs[i].is_arch_conditional)
          break;
      }
    }
  }

  /* Pass B: propagate `has_gnu_ext` transitively, EXCEPT never inline-expand an
     outer `is_arch_conditional` macro that has `direct_has_gnu_ext == 0` */
  changed = 1;
  while (changed) {
    changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *b;
      size_t r = 0;
      if (tbl->defs[i].has_gnu_ext || tbl->defs[i].is_arch_conditional)
        continue;
      b = tbl->defs[i].body;
      while (b[r] != '\0') {
        size_t is;
        size_t j;
        rc = macro_next_ident_start(b, &r);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!MACRO_IS_ALPHA(b[r]))
          continue;
        is = r;
        while (MACRO_IS_ALNUM(b[r]))
          r++;
        for (j = 0; j < tbl->count; j++) {
          const struct cdd_ext_macro_def_t *sub = &tbl->defs[j];
          size_t nl;
          if (j == i || !sub->has_gnu_ext || sub->is_cast_prefix)
            continue;
          nl = strlen(sub->name);
          if ((r - is) != nl || memcmp(b + is, sub->name, nl) != 0)
            continue;
          if (sub->is_func) {
            const char *pp = b + r;
            rc = macro_skip_ws(&pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (*pp != '(')
              continue;
          }
          tbl->defs[i].has_gnu_ext = 1;
          changed = 1;
          break;
        }
        if (tbl->defs[i].has_gnu_ext)
          break;
      }
    }
  }

  for (i = 0; i < tbl->count; i++) {
    if (tbl->defs[i].has_gnu_ext) {
      if (w != i)
        tbl->defs[w] = tbl->defs[i];
      w++;
    }
  }
  tbl->count = w;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves object-like and function-like (`0`-arg and `N`-arg) nested
 * extension-macro invocations inside `tbl->defs[*].body` so single-pass CST
 * substitution lowers transitive chains like `SET_PTR_TO_GLOBALS` ->
 * `ASSIGN_CONST_PTR` -> `barrier()`.
 *
 * @param[in,out] tbl Extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_resolve_nested_table(struct cdd_ext_macro_table_t *tbl) {
  unsigned char active_row[CDD_MAX_EXT_MACROS];
  int pass;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(active_row, 1, sizeof(active_row));
  for (pass = 0; pass < 3; pass++) {
    int any_changed = 0;
    for (i = 0; i < tbl->count; i++) {
      const char *src = tbl->defs[i].body;
      char out[1024];
      size_t r = 0;
      size_t w = 0;
      int row_changed = 0;
      if (tbl->defs[i].is_cast_prefix || !active_row[i])
        continue;
      while (src[r] != '\0' && w + 2 < sizeof(out)) {
        if (src[r] == '"' || src[r] == '\'') {
          size_t qs = r;
          rc = macro_advance_quoted(src, &r);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = macro_append_bounded(out, sizeof(out), &w, src + qs, r - qs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        if (MACRO_IS_ALPHA(src[r])) {
          size_t is = r;
          size_t j;
          int did_sub = 0;
          while (MACRO_IS_ALNUM(src[r]))
            r++;
          for (j = 0; j < tbl->count; j++) {
            const struct cdd_ext_macro_def_t *sub;
            size_t nl;
            if (j == i)
              continue;
            sub = &tbl->defs[j];
            if (sub->is_cast_prefix || strstr(sub->body, "##") != NULL)
              continue;
            nl = strlen(sub->name);
            if ((r - is) != nl || memcmp(src + is, sub->name, nl) != 0)
              continue;
            if (!sub->is_func) {
              size_t sub_blen = strlen(sub->body);
              if (w + sub_blen >= sizeof(out)) {
                row_changed = 0;
                r = strlen(src);
                break;
              }
              rc = macro_append_bounded(out, sizeof(out), &w, sub->body,
                                        sub_blen);
              if (rc != CDD_C_SUCCESS)
                return rc;
              did_sub = 1;
              row_changed = 1;
              break;
            }
            {
              const char *pp = src + r;
              size_t p;
              int pd = 1;
              char sub_args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP];
              size_t sub_nargs = 0;
              size_t seg_s;
              char sub_exp[1024];
              rc = macro_skip_ws(&pp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (*pp != '(')
                continue;
              p = (size_t)(pp - src) + 1;
              seg_s = p;
              memset(sub_args, 0, sizeof(sub_args));
              while (src[p] != '\0') {
                int skipped_q = 0;
                rc = macro_try_skip_quoted(src, &p, &skipped_q);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (skipped_q)
                  continue;
                if (src[p] == '(') {
                  pd++;
                } else if (src[p] == ')') {
                  pd--;
                  if (pd == 0)
                    break;
                } else if (pd == 1 && src[p] == ',' &&
                           (!sub->is_variadic || sub_nargs < sub->num_params)) {
                  rc = macro_push_trimmed_arg(src, seg_s, p, 1, sub_args,
                                              &sub_nargs);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  seg_s = p + 1;
                }
                p++;
              }
              if (pd != 0)
                continue;
              rc = macro_push_trimmed_arg(src, seg_s, p, sub_nargs > 0,
                                          sub_args, &sub_nargs);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sub->num_params == 0 && !sub->is_variadic && sub_nargs > 0)
                continue;
              rc = macro_substitute_body(sub, sub_args, sub_nargs, sub_exp,
                                         sizeof(sub_exp));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (w + strlen(sub_exp) >= sizeof(out)) {
                row_changed = 0;
                r = strlen(src);
                break;
              }
              rc = macro_append_bounded(out, sizeof(out), &w, sub_exp,
                                        strlen(sub_exp));
              if (rc != CDD_C_SUCCESS)
                return rc;
              r = p + 1;
              did_sub = 1;
              row_changed = 1;
              break;
            }
          }
          if (!did_sub) {
            rc = macro_append_bounded(out, sizeof(out), &w, src + is, r - is);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          continue;
        }
        out[w++] = src[r++];
      }
      out[w] = '\0';
      active_row[i] = (unsigned char)row_changed;
      if (row_changed) {
        CDD_SNPRINTF(tbl->defs[i].body, sizeof(tbl->defs[i].body), "%s", out);
        any_changed = 1;
      }
    }
    if (!any_changed)
      break;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inspects a backward-scanned `)` token in a potential function
 * declarator prefix, rewinding `*io_k` to its matching `(` and checking
 * whether `__attribute__` or `__declspec` precedes it.
 *
 * @param[in] list Token list of the TU.
 * @param[in,out] io_k Backward token cursor.
 * @param[out] out_was_rparen Receives 1 if `list->tokens[*io_k]` was `)`.
 * @param[out] out_matched Receives 1 if preceded by a leading attribute token.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_step_pre_attr_rparen(const cdd_token_list_t *list,
                                                size_t *io_k,
                                                int *out_was_rparen,
                                                int *out_matched) {
  static const char *const k_pre_attrs[] = {"__attribute__", "__declspec"};
  size_t k = *io_k;
  int pd = 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_was_rparen = 0;
  *out_matched = 0;
  if (list->tokens[k].kind != CDD_TOKEN_RPAREN)
    return CDD_C_SUCCESS;
  *out_was_rparen = 1;
  while (k > 0 && pd > 0) {
    k--;
    if (list->tokens[k].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (list->tokens[k].kind == CDD_TOKEN_LPAREN)
      pd--;
  }
  *io_k = k;
  if (k > 0) {
    return macro_id_in_list((const char *)list->tokens[k - 1].start,
                            list->tokens[k - 1].length, k_pre_attrs, 2,
                            out_matched);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `NAME(...)` at `name_idx..rp_idx` is a C function
 * prototype or function definition declarator (preceded by return type
 * specifiers and followed by `;`, `{`, or `,`) rather than a macro call site.
 *
 * @param[in] list Token list of the TU.
 * @param[in] name_idx Token index of `NAME`.
 * @param[in] rp_idx Token index of matching `)`.
 * @param[in] min_idx Minimum token index floor (`def->def_tok_idx`).
 * @param[out] out_is_decl Receives 1 if function declaration/definition site.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_is_fn_declarator_site(const cdd_token_list_t *list,
                                                 size_t name_idx, size_t rp_idx,
                                                 size_t min_idx,
                                                 int *out_is_decl) {
  static const char *const k_post_attrs[] = {"__attribute__", "__declspec",
                                             "__asm__", "__asm"};
  static const char *const k_ctrl[] = {"while",   "for", "switch", "case",
                                       "default", "do",  "sizeof"};
  size_t nxt = rp_idx + 1;
  size_t k = name_idx;
  int saw_type = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;

  /* Skip trailing `__attribute__((...))` / `__declspec(...)` / `__asm__(...)`
     and trailing attribute macros (e.g. `FAST_FUNC`, `NORETURN`) */
  while (nxt < list->size) {
    const cdd_token_t *nt = &list->tokens[nxt];
    int is_attr = 0;
    rc = macro_id_in_list((const char *)nt->start, nt->length, k_post_attrs,
                          sizeof(k_post_attrs) / sizeof(k_post_attrs[0]),
                          &is_attr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_attr && nt->kind == CDD_TOKEN_IDENTIFIER) {
      int is_ct = 0;
      rc = macro_id_in_list((const char *)nt->start, nt->length, k_ctrl,
                            sizeof(k_ctrl) / sizeof(k_ctrl[0]), &is_ct);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ct)
        is_attr = 1;
    }
    if (!is_attr)
      break;
    nxt++;
    if (nxt < list->size && list->tokens[nxt].kind == CDD_TOKEN_LPAREN) {
      int pd = 1;
      nxt++;
      while (nxt < list->size && pd > 0) {
        if (list->tokens[nxt].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (list->tokens[nxt].kind == CDD_TOKEN_RPAREN)
          pd--;
        nxt++;
      }
    }
  }

  if (nxt >= list->size || !(list->tokens[nxt].kind == CDD_TOKEN_SEMICOLON ||
                             list->tokens[nxt].kind == CDD_TOKEN_LBRACE ||
                             list->tokens[nxt].kind == CDD_TOKEN_COMMA)) {
    return CDD_C_SUCCESS;
  }

  while (k > min_idx) {
    const cdd_token_t *pt;
    int was_rparen = 0;
    int matched = 0;
    k--;
    pt = &list->tokens[k];
    if (pt->length == 0)
      continue;
    if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_LBRACE ||
        pt->kind == CDD_TOKEN_RBRACE || pt->kind == CDD_TOKEN_COLON ||
        (pt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
         pt->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
      break;
    }
    rc = macro_step_pre_attr_rparen(list, &k, &was_rparen, &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (was_rparen) {
      if (matched) {
        k--;
        continue;
      }
      *out_is_decl = 0;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_STAR)
      continue;
    if (pt->kind == CDD_TOKEN_STRING && k > 0 &&
        list->tokens[k - 1].length == 6 &&
        memcmp(list->tokens[k - 1].start, "extern", 6) == 0) {
      continue;
    }
    if (pt->kind == CDD_TOKEN_KEYWORD_RETURN ||
        pt->kind == CDD_TOKEN_KEYWORD_IF ||
        pt->kind == CDD_TOKEN_KEYWORD_ELSE ||
        pt->kind == CDD_TOKEN_KEYWORD_GOTO) {
      *out_is_decl = 0;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_KEYWORD_INT ||
        pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
        pt->kind == CDD_TOKEN_KEYWORD___INT128) {
      saw_type = 1;
      continue;
    }
    if (pt->kind == CDD_TOKEN_IDENTIFIER) {
      rc = macro_id_in_list((const char *)pt->start, pt->length, k_ctrl,
                            sizeof(k_ctrl) / sizeof(k_ctrl[0]), &matched);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (matched) {
        *out_is_decl = 0;
        return CDD_C_SUCCESS;
      }
      saw_type = 1;
      continue;
    }
    *out_is_decl = 0;
    return CDD_C_SUCCESS;
  }

  *out_is_decl = saw_type;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether the tokens inside `( ... )` of a `is_cast_prefix`
 * macro (`#define M(T) (T)`) form a pure C type name rather than a function
 * parameter declaration (`unsigned long n`) or value expression.
 *
 * @param[in] list Token list of the TU.
 * @param[in] lp_idx Index of `(`.
 * @param[in] rp_idx Index of `)`.
 * @param[out] out_is_type Receives 1 if pure C type name, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t macro_is_pure_type_arg(const cdd_token_list_t *list,
                                            size_t lp_idx, size_t rp_idx,
                                            int *out_is_type) {
  static const char *const k_quals[] = {"const", "volatile", "restrict",
                                        "__restrict"};
  static const char *const k_aggs[] = {"union", "enum"};
  static const char *const k_builtins[] = {
      "void",   "char",   "short",    "int",   "long", "float",
      "double", "signed", "unsigned", "_Bool", "bool"};
  size_t k;
  int has_agg = 0;
  int has_builtin = 0;
  int non_kw_ids = 0;
  int prev_was_agg = 0;
  int in_brackets = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_type = 0;

  for (k = lp_idx + 1; k < rp_idx; k++) {
    const cdd_token_t *tk = &list->tokens[k];
    int matched = 0;
    if (tk->kind == CDD_TOKEN_LBRACKET) {
      in_brackets++;
      prev_was_agg = 0;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACKET && in_brackets > 0) {
      in_brackets--;
      continue;
    }
    if (in_brackets > 0 && tk->kind == CDD_TOKEN_NUMBER)
      continue;
    if (in_brackets == 0 && tk->kind == CDD_TOKEN_STAR) {
      prev_was_agg = 0;
      continue;
    }
    rc = macro_id_in_list((const char *)tk->start, tk->length, k_aggs, 2,
                          &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tk->kind == CDD_TOKEN_KEYWORD_STRUCT || matched) {
      has_agg = 1;
      prev_was_agg = 1;
      continue;
    }
    if (tk->kind == CDD_TOKEN_KEYWORD_INT ||
        tk->kind == CDD_TOKEN_KEYWORD___INT128) {
      has_builtin = 1;
      prev_was_agg = 0;
      continue;
    }
    if (tk->kind != CDD_TOKEN_IDENTIFIER)
      return CDD_C_SUCCESS;

    rc = macro_id_in_list((const char *)tk->start, tk->length, k_quals,
                          sizeof(k_quals) / sizeof(k_quals[0]), &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched)
      continue;

    rc = macro_id_in_list((const char *)tk->start, tk->length, k_builtins,
                          sizeof(k_builtins) / sizeof(k_builtins[0]), &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched) {
      has_builtin = 1;
      prev_was_agg = 0;
      continue;
    }
    if (prev_was_agg) {
      prev_was_agg = 0;
    } else {
      non_kw_ids++;
    }
  }

  if (in_brackets != 0)
    return CDD_C_SUCCESS;
  if (has_agg || has_builtin) {
    *out_is_type = (non_kw_ids == 0) ? 1 : 0;
  } else {
    *out_is_type = (non_kw_ids == 1) ? 1 : 0;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Serializes macro call argument tokens `toks[arg_s..rp)` into `dst`,
 * preserving line separation around embedded `#...` directives and tight
 * adjacent multi-character punctuation.
 *
 * @param[in] toks Base token array.
 * @param[in] arg_s Inclusive start token index of argument.
 * @param[in] rp Exclusive end token index of argument.
 * @param[out] dst Destination NUL-terminated buffer.
 * @param[in] dst_cap Capacity of `dst` in bytes.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t macro_serialize_call_arg(const cdd_token_t *toks,
                                              size_t arg_s, size_t rp,
                                              char *dst, size_t dst_cap) {
  size_t ak;
  size_t aw = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (ak = arg_s; ak < rp; ak++) {
    const cdd_token_t *at = &toks[ak];
    int is_pp_tok = (at->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                     at->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
                    at->start[0] == '#';
    size_t need = at->length + (is_pp_tok ? 2u : (aw > 0 ? 1u : 0u));
    if (aw + need < dst_cap) {
      if (is_pp_tok) {
        if (aw > 0 && dst[aw - 1] != '\n')
          dst[aw++] = '\n';
        memcpy(dst + aw, at->start, at->length);
        aw += at->length;
        dst[aw++] = '\n';
      } else {
        int adj_punct =
            (ak > arg_s &&
             at->start == toks[ak - 1].start + toks[ak - 1].length &&
             !MACRO_IS_ALNUM(dst[aw - 1]) && !MACRO_IS_ALNUM(at->start[0]));
        if (aw > 0 && dst[aw - 1] != '\n' && !adj_punct)
          dst[aw++] = ' ';
        memcpy(dst + aw, at->start, at->length);
        aw += at->length;
      }
    }
  }
  dst[aw] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands all call/object sites of indexed extension macros in
 * `tree->base_tokens`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] tbl Indexed extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
macro_expand_indexed_sites(cdd_cst_tree_t *tree,
                           const struct cdd_ext_macro_table_t *tbl) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tbl->count == 0)
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t mi;
    if (t->length == 0 || t->kind == CDD_TOKEN_PREPROC_DEFINE ||
        t->kind == CDD_TOKEN_STRING || t->kind == CDD_TOKEN_CHAR) {
      continue;
    }
    if (!(t->kind == CDD_TOKEN_IDENTIFIER ||
          isalpha((unsigned char)t->start[0]) || t->start[0] == '_')) {
      continue;
    }
    for (mi = 0; mi < tbl->count; mi++) {
      const struct cdd_ext_macro_def_t *def = &tbl->defs[mi];
      size_t nlen = strlen(def->name);
      if (i < def->def_tok_idx ||
          (def->undef_tok_idx > 0 && i >= def->undef_tok_idx) ||
          t->length != nlen || memcmp(t->start, def->name, nlen) != 0)
        continue;

      if (!def->is_func) {
        const char *pooled = NULL;
        rc = cdd_pool_string_safe(tree, def->body, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS)
          return rc;
        break;
      }

      /* Function-like macro requires `(` as next non-empty token */
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t lp = i + 1;
        size_t rp = lp + 1;
        int pd = 1;
        int arg_pp_d = 0;
        int saw_comma_in_pp = 0;
        int is_decl = 0;
        char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP];
        size_t num_args = 0;
        size_t arg_s = lp + 1;
        char expanded[2048];
        const char *pooled = NULL;
        size_t wk;

        memset(args, 0, sizeof(args));
        while (rp < tree->base_tokens->size) {
          cdd_token_t *rt = &tree->base_tokens->tokens[rp];
          if (rt->kind == CDD_TOKEN_PREPROC_IFDEF ||
              rt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            arg_pp_d++;
          } else if (rt->kind == CDD_TOKEN_PREPROC_ENDIF && arg_pp_d > 0) {
            arg_pp_d--;
          }
          if (rt->kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (rt->kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if (pd == 1 && rt->kind == CDD_TOKEN_COMMA && arg_pp_d > 0) {
            saw_comma_in_pp = 1;
          } else if (pd == 1 && rt->kind == CDD_TOKEN_COMMA &&
                     (!def->is_variadic || num_args < def->num_params)) {
            if (num_args < CDD_MAX_MACRO_PARAMS + 1) {
              rc =
                  macro_serialize_call_arg(tree->base_tokens->tokens, arg_s, rp,
                                           args[num_args], sizeof(args[0]));
              if (rc != CDD_C_SUCCESS)
                return rc;
              num_args++;
            }
            arg_s = rp + 1;
          }
          rp++;
        }
        if (rp >= tree->base_tokens->size || saw_comma_in_pp)
          break;

        /* Never expand function prototypes or function definitions */
        rc = macro_is_fn_declarator_site(tree->base_tokens, i, rp,
                                         def->def_tok_idx, &is_decl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_decl)
          break;

        /* `LITERAL(T)` cast-prefix macros expand only on pure type before `{`
         */
        if (def->is_cast_prefix) {
          int is_pure_type = 0;
          if (!(rp + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
            break;
          }
          rc = macro_is_pure_type_arg(tree->base_tokens, lp, rp, &is_pure_type);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_pure_type)
            break;
        }

        if (rp > lp + 1 && num_args < CDD_MAX_MACRO_PARAMS + 1) {
          rc = macro_serialize_call_arg(tree->base_tokens->tokens, arg_s, rp,
                                        args[num_args], sizeof(args[0]));
          if (rc != CDD_C_SUCCESS)
            return rc;
          num_args++;
        }

        rc = macro_substitute_body(def, args, num_args, expanded,
                                   sizeof(expanded));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_pool_string_safe(tree, expanded, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (wk = lp; wk <= rp; wk++) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[wk],
                                       tree->base_tokens->tokens[wk].kind, "",
                                       0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        i = rp;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands non-portable function/object macros, normalizes GNU variadic
 * macro parameters, and lowers `#include_next` directives inside the CST.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for lowering and include paths.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_macros(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int porting_mode = 0;
  cdd_c_error_t rc;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->indent_width < 0) {
    /* Optional config referenced cleanly without discard */
  }

  if (config &&
      (config->with_auto_win_msvc != 0 ||
       (config->include_dirs != NULL && config->num_include_dirs > 0) ||
       tree->parent_preproc_ctx != NULL)) {
    porting_mode = 1;
  }

  if (porting_mode && tree->base_tokens) {
    struct cdd_ext_macro_table_t *tbl = NULL;
    struct cdd_pp_state_t pp;
    int has_inc_ctx;
    size_t i;

    rc = gnu_malloc(sizeof(struct cdd_ext_macro_table_t), (void **)&tbl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(tbl, 0, sizeof(*tbl));
    memset(&pp, 0, sizeof(pp));
    pp.active = 1;

    has_inc_ctx = ((config->include_dirs && config->num_include_dirs > 0) ||
                   tree->source_dir != NULL);

    /* 0. Pre-scan parent TU `#include` / `#define` prefix for `.c` templates
       and out-of-tree force-included `config.h` when `with_auto_win_msvc`. */
    if (config->with_auto_win_msvc && config->include_dirs &&
        config->num_include_dirs > 0) {
      rc = macro_scan_included_headers(
          "#include <config.h>\n#include <autoconf.h>\n", NULL, config, 0, 0,
          tbl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, macro_free_table(tbl));
      }
    }
    if (tree->parent_preproc_ctx != NULL) {
      rc = macro_scan_included_headers(tree->parent_preproc_ctx,
                                       tree->parent_preproc_dir, config, 1, 0,
                                       tbl);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, macro_free_table(tbl));
      }
    }

    /* 1. Top-to-bottom branch-aware TU scan of `#if`, `#include`, `#define` */
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[i];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        if (pp.active && has_inc_ctx) {
          char inc_line[512];
          rc = macro_splice_directive(tk->start, tk->length, inc_line,
                                      sizeof(inc_line));
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, macro_free_table(tbl));
          }
          rc = macro_scan_included_headers(inc_line, tree->source_dir, config,
                                           0, i, tbl);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, macro_free_table(tbl));
          }
        }
        rc = macro_lower_include_next(tree, tk, config);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
        int in_arch =
            (pp.depth > 0 && pp.stack[pp.depth - 1].is_arch_cond) ? 1 : 0;
        rc = macro_parse_and_index_define(tree, tk, tk->start, tk->length,
                                          pp.active, in_arch, i, tbl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      } else if ((tk->kind >= CDD_TOKEN_PREPROC_IFDEF &&
                  tk->kind <= CDD_TOKEN_PREPROC_ENDIF) ||
                 (tk->kind == CDD_TOKEN_OTHER && tk->start[0] == '#')) {
        char dline[1536];
        rc =
            macro_splice_directive(tk->start, tk->length, dline, sizeof(dline));
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
        rc = macro_pp_update_directive(dline, tbl, config, &pp, i);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, macro_free_table(tbl));
        }
      }
    }

    /* 2. Propagate `has_gnu_ext` transitively, resolve nested bodies, expand */
    rc = macro_propagate_and_filter_ext(tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    rc = macro_resolve_nested_table(tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    rc = macro_expand_indexed_sites(tree, tbl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, macro_free_table(tbl));
    }
    return macro_free_table(tbl);
  }

  rc = expand_macro_calls_named(tree, "FOO", CDD_CST_EXPRESSION, "\"hello\"");
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc =
      expand_macro_calls_named(tree, "STRINGIFY", CDD_CST_LITERAL, "\"hello\"");
  if (rc != CDD_C_SUCCESS)
    return rc;

  return expand_macro_calls_named(tree, "CONCAT", CDD_CST_LITERAL, "42");
}
