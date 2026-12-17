/**
 * @file cdd_ffi_emit_cobol_copybook.c
 * @brief COBOL identifier scoping, PIC/USAGE clause mapping, and Dual
 * Fixed/Free `.cpy` Copybook emitter.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_emit_cobol_internal.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Dual Fixed/Free COBOL Copybook comment style (`<= 72` columns). */
static const cdd_ffi_comment_style_t k_cobol_cpy_comment_style = {
    "*> | ", NULL, NULL, NULL, NULL, NULL, NULL, 72};

/** @brief Dual Fixed/Free COBOL Copybook top-level trivia comment style. */
static const cdd_ffi_comment_style_t k_cobol_cpy_trivia_style = {
    "      *> | ", NULL, NULL, NULL, NULL, NULL, NULL, 72};

/**
 * @brief Emits a single Copybook declaration item within Fixed/Free 72-column
 * Area A/B bounds preceded by a structured `@record` or `@field` tag, wrapping
 * the tail clause onto an indented continuation line when `head + " " + tail +
 * "."` would exceed column 72.
 *
 * @param[in,out] fp Open output Copybook stream.
 * @param[in] doc_tag Structured tag name (`"record"` or `"field"`).
 * @param[in] item_name Sanitized COBOL identifier (`<= 30` chars).
 * @param[in] head Leading level + name prefix (e.g. `"       01 FOO"`).
 * @param[in] tail Clause body without trailing period (e.g. `"USAGE POINTER"`).
 * @param[in] cont_indent Indentation prefix for wrapped continuation line.
 * @param[in] trailing_blank Non-zero to append an extra blank line after `.`.
 * @return CDD_C_SUCCESS on success, or error code on I/O/formatting failure.
 */
static NO_DISCARD cdd_c_error_t emit_cobol_cpy_decl(
    FILE *fp, const char *doc_tag, const char *item_name, const char *head,
    const char *tail, const char *cont_indent, int trailing_blank) {
  size_t hlen = strlen(head);
  size_t tlen = strlen(tail);
  const char *end_sfx = trailing_blank ? ".\n\n" : ".\n";

  if (hlen + 1 + tlen + 1 <= 72) {
    return cdd_ffi_write_fmt(fp, "      *> @%s %.30s C ABI item.\n%s %s%s",
                             doc_tag, item_name, head, tail, end_sfx);
  }
  return cdd_ffi_write_fmt(fp, "      *> @%s %.30s C ABI item.\n%s\n%s%s%s",
                           doc_tag, item_name, head, cont_indent, tail,
                           end_sfx);
}

/** @brief Comprehensive table of standard COBOL & GnuCOBOL reserved words. */
static const char *const k_cobol_reserved_words[] = {"ACCEPT",
                                                     "ACCESS",
                                                     "ACTIVE-CLASS",
                                                     "ADD",
                                                     "ADDRESS",
                                                     "ADVANCING",
                                                     "AFTER",
                                                     "ALIGNED",
                                                     "ALL",
                                                     "ALLOCATE",
                                                     "ALPHABET",
                                                     "ALPHABETIC",
                                                     "ALPHABETIC-LOWER",
                                                     "ALPHABETIC-UPPER",
                                                     "ALPHANUMERIC",
                                                     "ALPHANUMERIC-EDITED",
                                                     "ALSO",
                                                     "ALTER",
                                                     "ALTERNATE",
                                                     "AND",
                                                     "ANY",
                                                     "ANYCASE",
                                                     "ARE",
                                                     "AREA",
                                                     "AREAS",
                                                     "ASCENDING",
                                                     "ASSIGN",
                                                     "AT",
                                                     "AUTHOR",
                                                     "B-AND",
                                                     "B-NOT",
                                                     "B-OR",
                                                     "B-XOR",
                                                     "BASED",
                                                     "BEFORE",
                                                     "BINARY",
                                                     "BINARY-CHAR",
                                                     "BINARY-DOUBLE",
                                                     "BINARY-LONG",
                                                     "BINARY-SHORT",
                                                     "BIT",
                                                     "BLANK",
                                                     "BLOCK",
                                                     "BOOLEAN",
                                                     "BOTTOM",
                                                     "BY",
                                                     "BYTE-LENGTH",
                                                     "CALL",
                                                     "CANCEL",
                                                     "CF",
                                                     "CH",
                                                     "CHARACTER",
                                                     "CHARACTERS",
                                                     "CLASS",
                                                     "CLASS-ID",
                                                     "CLOSE",
                                                     "COBOL",
                                                     "CODE",
                                                     "CODE-SET",
                                                     "COL",
                                                     "COLLATING",
                                                     "COLS",
                                                     "COLUMN",
                                                     "COLUMNS",
                                                     "COMMA",
                                                     "COMMON",
                                                     "COMMUNICATION",
                                                     "COMP",
                                                     "COMP-1",
                                                     "COMP-2",
                                                     "COMP-3",
                                                     "COMP-4",
                                                     "COMP-5",
                                                     "COMPUTATIONAL",
                                                     "COMPUTE",
                                                     "CONDITION",
                                                     "CONFIGURATION",
                                                     "CONSTANT",
                                                     "CONTAINS",
                                                     "CONTENT",
                                                     "CONTINUE",
                                                     "CONTROL",
                                                     "CONTROLS",
                                                     "CONVERTING",
                                                     "COPY",
                                                     "CORR",
                                                     "CORRESPONDING",
                                                     "COUNT",
                                                     "CRT",
                                                     "CURRENCY",
                                                     "CURSOR",
                                                     "DATA",
                                                     "DATA-POINTER",
                                                     "DATE",
                                                     "DAY",
                                                     "DAY-OF-WEEK",
                                                     "DE",
                                                     "DEBUGGING",
                                                     "DECIMAL-POINT",
                                                     "DECLARATIVES",
                                                     "DEFAULT",
                                                     "DELETE",
                                                     "DELIMITED",
                                                     "DELIMITER",
                                                     "DEPENDING",
                                                     "DESCENDING",
                                                     "DESTINATION",
                                                     "DETAIL",
                                                     "DISABLE",
                                                     "DISPLAY",
                                                     "DIVIDE",
                                                     "DIVISION",
                                                     "DOWN",
                                                     "DUPLICATES",
                                                     "DYNAMIC",
                                                     "EC",
                                                     "EGI",
                                                     "ELSE",
                                                     "EMI",
                                                     "ENABLE",
                                                     "END",
                                                     "END-ACCEPT",
                                                     "END-ADD",
                                                     "END-CALL",
                                                     "END-COMPUTE",
                                                     "END-DELETE",
                                                     "END-DISPLAY",
                                                     "END-DIVIDE",
                                                     "END-EVALUATE",
                                                     "END-IF",
                                                     "END-MULTIPLY",
                                                     "END-OF-PAGE",
                                                     "END-PERFORM",
                                                     "END-READ",
                                                     "END-RECEIVE",
                                                     "END-RETURN",
                                                     "END-REWRITE",
                                                     "END-SEARCH",
                                                     "END-START",
                                                     "END-STRING",
                                                     "END-SUBTRACT",
                                                     "END-UNSTRING",
                                                     "END-WRITE",
                                                     "ENTER",
                                                     "ENTRY",
                                                     "ENVIRONMENT",
                                                     "EO",
                                                     "EOP",
                                                     "EQUAL",
                                                     "ERROR",
                                                     "ESI",
                                                     "EVALUATE",
                                                     "EVENT",
                                                     "EVERY",
                                                     "EXCEPTION",
                                                     "EXCEPTION-OBJECT",
                                                     "EXIT",
                                                     "EXTEND",
                                                     "EXTERNAL",
                                                     "FACTORY",
                                                     "FALSE",
                                                     "FD",
                                                     "FILE",
                                                     "FILE-CONTROL",
                                                     "FILLER",
                                                     "FINAL",
                                                     "FIRST",
                                                     "FLOAT-EXTENDED",
                                                     "FLOAT-LONG",
                                                     "FLOAT-SHORT",
                                                     "FOOTING",
                                                     "FOR",
                                                     "FORMAT",
                                                     "FREE",
                                                     "FROM",
                                                     "FUNCTION",
                                                     "FUNCTION-ID",
                                                     "GENERATE",
                                                     "GET",
                                                     "GIVING",
                                                     "GLOBAL",
                                                     "GO",
                                                     "GOBACK",
                                                     "GREATER",
                                                     "GROUP",
                                                     "GROUP-USAGE",
                                                     "HEADING",
                                                     "HIGH-VALUE",
                                                     "HIGH-VALUES",
                                                     "I-O",
                                                     "I-O-CONTROL",
                                                     "ID",
                                                     "IDENTIFICATION",
                                                     "IF",
                                                     "IN",
                                                     "INDEX",
                                                     "INDEXED",
                                                     "INDICATE",
                                                     "INHERITS",
                                                     "INITIAL",
                                                     "INITIALIZE",
                                                     "INITIATE",
                                                     "INPUT",
                                                     "INPUT-OUTPUT",
                                                     "INSPECT",
                                                     "INSTALLATION",
                                                     "INTERFACE",
                                                     "INTERFACE-ID",
                                                     "INTO",
                                                     "INVALID",
                                                     "INVOKE",
                                                     "IS",
                                                     "JUST",
                                                     "JUSTIFIED",
                                                     "KEY",
                                                     "LABEL",
                                                     "LAST",
                                                     "LEADING",
                                                     "LEFT",
                                                     "LENGTH",
                                                     "LESS",
                                                     "LIMIT",
                                                     "LIMITS",
                                                     "LINAGE",
                                                     "LINAGE-COUNTER",
                                                     "LINE",
                                                     "LINE-COUNTER",
                                                     "LINES",
                                                     "LINKAGE",
                                                     "LOCAL-STORAGE",
                                                     "LOCALE",
                                                     "LOCK",
                                                     "LOW-VALUE",
                                                     "LOW-VALUES",
                                                     "MEMORY",
                                                     "MERGE",
                                                     "MESSAGE",
                                                     "METHOD",
                                                     "METHOD-ID",
                                                     "MINUS",
                                                     "MODE",
                                                     "MODULES",
                                                     "MOVE",
                                                     "MULTIPLE",
                                                     "MULTIPLY",
                                                     "NATIONAL",
                                                     "NATIONAL-EDITED",
                                                     "NATIVE",
                                                     "NEGATIVE",
                                                     "NESTED",
                                                     "NEXT",
                                                     "NO",
                                                     "NOT",
                                                     "NULL",
                                                     "NULLS",
                                                     "NUMBER",
                                                     "NUMERIC",
                                                     "NUMERIC-EDITED",
                                                     "OBJECT",
                                                     "OBJECT-COMPUTER",
                                                     "OBJECT-REFERENCE",
                                                     "OCCURS",
                                                     "OF",
                                                     "OFF",
                                                     "OMITTED",
                                                     "ON",
                                                     "OPEN",
                                                     "OPTIONAL",
                                                     "OPTIONS",
                                                     "OR",
                                                     "ORDER",
                                                     "ORGANIZATION",
                                                     "OTHER",
                                                     "OUTPUT",
                                                     "OVERFLOW",
                                                     "OVERRIDE",
                                                     "PACKED-DECIMAL",
                                                     "PADDING",
                                                     "PAGE",
                                                     "PAGE-COUNTER",
                                                     "PERFORM",
                                                     "PF",
                                                     "PH",
                                                     "PIC",
                                                     "PICTURE",
                                                     "PLUS",
                                                     "POINTER",
                                                     "POSITION",
                                                     "POSITIVE",
                                                     "PRESENT",
                                                     "PRINTING",
                                                     "PROCEDURE",
                                                     "PROCEDURES",
                                                     "PROCEED",
                                                     "PROGRAM",
                                                     "PROGRAM-ID",
                                                     "PROGRAM-POINTER",
                                                     "PROPERTY",
                                                     "PROTOTYPE",
                                                     "PURGE",
                                                     "QUEUE",
                                                     "QUOTE",
                                                     "QUOTES",
                                                     "RAISE",
                                                     "RAISING",
                                                     "RANDOM",
                                                     "RD",
                                                     "READ",
                                                     "RECEIVE",
                                                     "RECORD",
                                                     "RECORDS",
                                                     "REDEFINES",
                                                     "REEL",
                                                     "REFERENCE",
                                                     "REFERENCES",
                                                     "RELATIVE",
                                                     "RELEASE",
                                                     "REMAINDER",
                                                     "REMOVAL",
                                                     "RENAMES",
                                                     "REPLACE",
                                                     "REPLACING",
                                                     "REPORT",
                                                     "REPORTING",
                                                     "REPORTS",
                                                     "REPOSITORY",
                                                     "RERUN",
                                                     "RESERVE",
                                                     "RESET",
                                                     "RESUME",
                                                     "RETRY",
                                                     "RETURN",
                                                     "RETURN-CODE",
                                                     "RETURNING",
                                                     "REVERSED",
                                                     "REWIND",
                                                     "REWRITE",
                                                     "RF",
                                                     "RH",
                                                     "RIGHT",
                                                     "ROUNDED",
                                                     "RUN",
                                                     "SAME",
                                                     "SCREEN",
                                                     "SD",
                                                     "SEARCH",
                                                     "SECTION",
                                                     "SECURITY",
                                                     "SEGMENT",
                                                     "SEGMENT-LIMIT",
                                                     "SELECT",
                                                     "SELF",
                                                     "SEND",
                                                     "SENTENCE",
                                                     "SEPARATE",
                                                     "SEQUENCE",
                                                     "SEQUENTIAL",
                                                     "SET",
                                                     "SHARING",
                                                     "SIGN",
                                                     "SIGNED",
                                                     "SIZE",
                                                     "SORT",
                                                     "SORT-MERGE",
                                                     "SOURCE",
                                                     "SOURCE-COMPUTER",
                                                     "SOURCES",
                                                     "SPACE",
                                                     "SPACES",
                                                     "SPECIAL-NAMES",
                                                     "STANDARD",
                                                     "STANDARD-1",
                                                     "STANDARD-2",
                                                     "START",
                                                     "STATUS",
                                                     "STOP",
                                                     "STRING",
                                                     "SUB-QUEUE-1",
                                                     "SUB-QUEUE-2",
                                                     "SUB-QUEUE-3",
                                                     "SUBTRACT",
                                                     "SUM",
                                                     "SUPER",
                                                     "SUPPRESS",
                                                     "SYMBOLIC",
                                                     "SYNC",
                                                     "SYNCHRONIZED",
                                                     "SYSTEM-DEFAULT",
                                                     "TABLE",
                                                     "TALLYING",
                                                     "TAPE",
                                                     "TERMINAL",
                                                     "TERMINATE",
                                                     "TEST",
                                                     "TEXT",
                                                     "THAN",
                                                     "THEN",
                                                     "THROUGH",
                                                     "THRU",
                                                     "TIME",
                                                     "TIMES",
                                                     "TO",
                                                     "TOP",
                                                     "TRAILING",
                                                     "TRUE",
                                                     "TYPE",
                                                     "TYPEDEF",
                                                     "UNIT",
                                                     "UNIVERSAL",
                                                     "UNLOCK",
                                                     "UNSIGNED",
                                                     "UNSTRING",
                                                     "UNTIL",
                                                     "UP",
                                                     "UPON",
                                                     "USAGE",
                                                     "USE",
                                                     "USER-DEFAULT",
                                                     "USING",
                                                     "VAL-STATUS",
                                                     "VALID",
                                                     "VALIDATE",
                                                     "VALIDATE-STATUS",
                                                     "VALUE",
                                                     "VALUES",
                                                     "VARYING",
                                                     "WHEN",
                                                     "WITH",
                                                     "WORDS",
                                                     "WORKING-STORAGE",
                                                     "WRITE",
                                                     "ZERO",
                                                     "ZEROES",
                                                     "ZEROS"};

/*
 * @brief Frees all entries in a `cobol_scope_t`.
 *
 * @param[in,out] scope Scope table to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_scope_free(cobol_scope_t *scope) {
  size_t i;
  for (i = 0; i < scope->count; i++) {
    C_CDD_FREE(scope->words[i]);
  }
  C_CDD_FREE(scope->words);
  scope->words = NULL;
  scope->count = 0;
  scope->cap = 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Registers a sanitized COBOL word in `scope`, disambiguating collisions
 * within the 30-character limit.
 *
 * @param[in,out] scope Active COBOL word scope.
 * @param[in] c_ident Source C identifier.
 * @param[in] prefix Optional explicit prefix.
 * @param[out] out_buf Destination buffer (`out_cap >= 8`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_scope_make_unique(cobol_scope_t *scope,
                                                     const char *c_ident,
                                                     const char *prefix,
                                                     char *out_buf,
                                                     size_t out_cap) {
  size_t attempt = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  for (;;) {
    size_t i;
    int exists = 0;

    rc = cdd_cobol_sanitize_word(c_ident, prefix, attempt, out_buf, out_cap);
    if (rc != CDD_C_SUCCESS)
      return rc;

    for (i = 0; i < scope->count; i++) {
      if (strcmp(scope->words[i], out_buf) == 0) {
        exists = 1;
        break;
      }
    }
    if (!exists)
      break;
    attempt++;
  }

  if (scope->count == scope->cap) {
    size_t new_cap = scope->cap == 0 ? 32 : scope->cap * 2;
    char **new_arr =
        (char **)C_CDD_REALLOC(scope->words, new_cap * sizeof(char *));
    if (!new_arr)
      return CDD_C_ERROR_MEMORY;
    scope->words = new_arr;
    scope->cap = new_cap;
  }
  scope->words[scope->count] = C_CDD_STRDUP(out_buf);
  if (!scope->words[scope->count])
    return CDD_C_ERROR_MEMORY;
  scope->count++;
  return rc;
}

/**
 * @brief Checks if `word` (uppercase) matches a COBOL reserved word.
 *
 * @param[in] word Candidate uppercase COBOL word.
 * @param[out] out_reserved Receives 1 if reserved, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cobol_is_reserved(const char *word,
                                                  int *out_reserved) {
  size_t i;
  size_t count;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_reserved = 0;
  count = sizeof(k_cobol_reserved_words) / sizeof(k_cobol_reserved_words[0]);
  for (i = 0; i < count; i++) {
    if (strcmp(word, k_cobol_reserved_words[i]) == 0) {
      *out_reserved = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a 12-bit uppercase hex hash for deterministic truncation
 * suffixes.
 *
 * @param[in] s Input string.
 * @param[out] out_hash Receives 12-bit hash (`0..0xFFF`).
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cobol_hash12(const char *s,
                                             unsigned int *out_hash) {
  unsigned int h = 2166136261u;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  while (*s != '\0') {
    h ^= (unsigned int)(unsigned char)(*s++);
    h *= 16777619u;
  }
  *out_hash = (h ^ (h >> 12)) & 0xFFFu;
  return CDD_C_SUCCESS;
}

/*
 * @brief Normalizes a C identifier (`snake_case` or `camelCase`) into a valid
 * uppercase hyphenated COBOL user-defined word (`<= 30` characters).
 *
 * @param[in] c_ident Source C identifier (may be NULL or empty).
 * @param[in] prefix Optional explicit prefix (e.g. `"LS-"` or `"WS-"`), or
 * NULL.
 * @param[in] disambig_idx Disambiguation index (`0` for primary name, `>= 1` on
 * collision).
 * @param[out] out_buf Destination buffer receiving the sanitized COBOL word.
 * @param[in] out_cap Capacity of `out_buf` in bytes (must be >= 8).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_sanitize_word(const char *c_ident,
                                                 const char *prefix,
                                                 size_t disambig_idx,
                                                 char *out_buf,
                                                 size_t out_cap) {
  char raw[256];
  char combined[300];
  size_t rpos = 0;
  size_t i;
  size_t eff_max;
  int is_res = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!out_buf || out_cap < 8)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  eff_max = out_cap - 1;
  if (eff_max > COBOL_MAX_WORD_LEN)
    eff_max = COBOL_MAX_WORD_LEN;

  if (c_ident && c_ident[0] != '\0') {
    for (i = 0; c_ident[i] != '\0'; i++) {
      unsigned char ch = (unsigned char)c_ident[i];
      if (rpos + 2 >= sizeof(raw)) {
        break;
      }
      if (isupper(ch)) {
        if (rpos > 0 && raw[rpos - 1] != '-' &&
            (islower((unsigned char)c_ident[i - 1]) ||
             isdigit((unsigned char)c_ident[i - 1]) ||
             islower((unsigned char)c_ident[i + 1]))) {
          raw[rpos++] = '-';
        }
        raw[rpos++] = (char)ch;
      } else if (isalnum(ch)) {
        raw[rpos++] = (char)toupper(ch);
      } else if (rpos > 0 && raw[rpos - 1] != '-') {
        raw[rpos++] = '-';
      }
    }
  }
  while (rpos > 0 && raw[rpos - 1] == '-')
    rpos--;
  raw[rpos] = '\0';

  if (rpos == 0) {
    rc = cdd_ffi_snprintf_checked(raw, sizeof(raw), "%s", "UNNAMED");
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (prefix && prefix[0] != '\0') {
    rc = cdd_ffi_snprintf_checked(combined, sizeof(combined), "%s%s", prefix,
                                  raw);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = cobol_is_reserved(raw, &is_res);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(
        combined, sizeof(combined),
        (isdigit((unsigned char)raw[0]) || is_res) ? "CDD-%s" : "%s", raw);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  {
    size_t clen = strlen(combined);
    if (clen > eff_max || disambig_idx > 0) {
      char sfx[24];
      size_t sfx_len;
      size_t keep;
      unsigned int h12 = 0;

      rc = cobol_hash12((c_ident && c_ident[0] != '\0') ? c_ident : combined,
                        &h12);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (disambig_idx > 0) {
        rc = cdd_ffi_snprintf_checked(sfx, sizeof(sfx), "-%03X%lu", h12,
                                      (unsigned long)disambig_idx);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = cdd_ffi_snprintf_checked(sfx, sizeof(sfx), "-%03X", h12);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      sfx_len = strlen(sfx);
      keep = (eff_max > sfx_len) ? (eff_max - sfx_len) : 1;
      if (keep > clen)
        keep = clen;
      while (keep > 1 && combined[keep - 1] == '-')
        keep--;
      combined[keep] = '\0';
      return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%s", combined, sfx);
    }
  }

  return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", combined);
}

/*
 * @brief Sanitizes a C library/module name into a safe lowercase filename stem
 * (`[a-z0-9_]`, `<= COBOL_MAX_FILE_STEM`).
 *
 * @param[in] raw Raw library or module name.
 * @param[in] fallback Default stem if `raw` is NULL/empty.
 * @param[out] out_buf Destination buffer (`out_cap > COBOL_MAX_FILE_STEM`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_sanitize_file_stem(const char *raw,
                                                      const char *fallback,
                                                      char *out_buf,
                                                      size_t out_cap) {
  size_t pos = 0;
  size_t i;
  const char *src = (raw[0] != '\0') ? raw : fallback;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  for (i = 0; src[i] != '\0' && pos < COBOL_MAX_FILE_STEM; i++) {
    unsigned char ch = (unsigned char)src[i];
    if (isupper(ch)) {
      out_buf[pos++] = (char)tolower(ch);
    } else if (isalnum(ch) || ch == '_') {
      out_buf[pos++] = (char)ch;
    } else if (pos > 0 && out_buf[pos - 1] != '_') {
      out_buf[pos++] = '_';
    }
  }
  while (pos > 1 && out_buf[pos - 1] == '_')
    pos--;
  if (pos == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", fallback);
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes a C integer/enum literal into a COBOL 2002 / GnuCOBOL
 * constant literal (`H"..."` for positive hex, decimal digits otherwise, C23
 * `'` stripped).
 *
 * @param[in] raw Raw C literal string.
 * @param[in] allow_hex_lit Non-zero to emit `H"..."` for non-negative hex
 * literals (valid in `CONSTANT AS`, whereas `88 VALUE` prefers decimal).
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
static NO_DISCARD cdd_c_error_t cobol_normalize_int_literal(const char *raw,
                                                            int allow_hex_lit,
                                                            char *out_buf,
                                                            size_t out_cap) {
  const char *p;
  size_t len;
  size_t i;
  int neg = 0;
  unsigned long val = 0;

  if (raw[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
  }

  p = raw;
  while (memchr(" \t(", (unsigned char)*p, 3) != NULL)
    p++;
  if (*p == '-') {
    neg = 1;
    p++;
  } else if (*p == '+') {
    p++;
  }
  while (memchr(" \t", (unsigned char)*p, 2) != NULL)
    p++;

  len = strlen(p);
  while (len > 0 && memchr(" \t)uUlL", (unsigned char)p[len - 1], 7) != NULL) {
    len--;
  }
  if (len == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
  }

  if (len > 2 && p[0] == '0' && memchr("xX", (unsigned char)p[1], 2) != NULL) {
    char hex_buf[64];
    size_t hpos = 0;
    for (i = 2; i < len && hpos + 1 < sizeof(hex_buf); i++) {
      if (p[i] == '\'')
        continue;
      if (!isxdigit((unsigned char)p[i])) {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
      }
      hex_buf[hpos++] = (char)toupper((unsigned char)p[i]);
      val = (val << 4) |
            (unsigned long)(isdigit((unsigned char)p[i])
                                ? (p[i] - '0')
                                : (toupper((unsigned char)p[i]) - 'A' + 10));
    }
    hex_buf[hpos] = '\0';
    if (allow_hex_lit && !neg) {
      return cdd_ffi_snprintf_checked(out_buf, out_cap, "H\"%s\"", hex_buf);
    }
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%lu", neg ? "-" : "",
                                    val);
  }

  if (len > 2 && p[0] == '0' && memchr("bB", (unsigned char)p[1], 2) != NULL) {
    for (i = 2; i < len; i++) {
      if (p[i] == '\'')
        continue;
      if (p[i] != '0' && p[i] != '1') {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
      }
      val = (val << 1) | (unsigned long)(p[i] - '0');
    }
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%lu", neg ? "-" : "",
                                    val);
  }

  if (len > 1 && p[0] == '0' && p[1] >= '0' && p[1] <= '7') {
    for (i = 1; i < len; i++) {
      if (p[i] == '\'')
        continue;
      if (p[i] < '0' || p[i] > '7') {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
      }
      val = (val << 3) | (unsigned long)(p[i] - '0');
    }
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%lu", neg ? "-" : "",
                                    val);
  }

  {
    char dec_buf[64];
    size_t dpos = 0;
    for (i = 0; i < len && dpos + 1 < sizeof(dec_buf); i++) {
      if (p[i] == '\'')
        continue;
      if (!isdigit((unsigned char)p[i])) {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
      }
      dec_buf[dpos++] = p[i];
    }
    dec_buf[dpos] = '\0';
    if (dpos == 0) {
      return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
    }
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%s", neg ? "-" : "",
                                    dec_buf);
  }
}

/*
 * @brief Looks up a non-function/non-macro IR node by exact C name.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] name C symbol name.
 * @param[out] out_node Receives pointer to matching node, or NULL.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_cobol_find_type_node(const cdd_ffi_ir_t *ir, const char *name,
                         const cdd_ffi_ir_node_t **out_node) {
  size_t i;

  *out_node = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (!name)
    return CDD_C_SUCCESS;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].name && strcmp(ir->nodes[i].name, name) == 0 &&
        ir->nodes[i].kind != CDD_FFI_NODE_FUNCTION &&
        ir->nodes[i].kind != CDD_FFI_NODE_MACRO) {
      *out_node = &ir->nodes[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Classifies standard C word-width integer typedefs (`size_t`, `long`,
 * etc.) into 1 (`size_t`/`uintptr_t`), 2 (`unsigned long`), 3
 * (`ssize_t`/`ptrdiff_t`/`intptr_t`), 4 (`long`), or 0 (none).
 *
 * @param[in] name Candidate typedef name (may be NULL).
 * @param[out] out_cat Receives category code `0..4`.
 * @return CDD_C_SUCCESS on success, or error code on injected failure.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_classify_word_typedef(const char *name,
                                                         int *out_cat) {
  static const struct {
    const char *name;
    int cat;
  } k_words[] = {{"size_t", 1},        {"uintptr_t", 1},
                 {"unsigned long", 2}, {"unsigned long int", 2},
                 {"ssize_t", 3},       {"ptrdiff_t", 3},
                 {"intptr_t", 3},      {"long", 4},
                 {"signed long", 4},   {"long int", 4}};
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_cat = 0;
  if (!name)
    return CDD_C_SUCCESS;
  for (i = 0; i < sizeof(k_words) / sizeof(k_words[0]); i++) {
    if (strcmp(name, k_words[i].name) == 0) {
      *out_cat = k_words[i].cat;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Maps an FFI type (ignoring `array_size`) to its native-endian COBOL
 * 2002+ / GnuCOBOL `USAGE` or `PIC X(n)` clause.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type FFI type descriptor.
 * @param[in] elem_bytes Known single-element byte size (0 if unknown).
 * @param[out] out_clause Destination buffer for COBOL usage/picture clause.
 * @param[in] clause_cap Capacity of `out_clause`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_map_usage_clause(const cdd_ffi_ir_t *ir,
                                                    const cdd_ffi_type_t *type,
                                                    size_t elem_bytes,
                                                    char *out_clause,
                                                    size_t clause_cap) {
  cdd_c_error_t rc;

  if (type->pointer_depth > 0 || type->kind == CDD_FFI_KIND_OPAQUE_PTR ||
      type->kind == CDD_FFI_KIND_STD_SHARED_PTR ||
      type->kind == CDD_FFI_KIND_STD_UNIQUE_PTR) {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE POINTER");
  }
  if (type->kind == CDD_FFI_KIND_FUNCTION_PTR) {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE PROGRAM-POINTER");
  }

  switch (type->kind) {
  case CDD_FFI_KIND_BOOL:
  case CDD_FFI_KIND_INT8: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-CHAR SIGNED");
  }
  case CDD_FFI_KIND_UINT8: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-CHAR UNSIGNED");
  }
  case CDD_FFI_KIND_INT16: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-SHORT SIGNED");
  }
  case CDD_FFI_KIND_UINT16: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-SHORT UNSIGNED");
  }
  case CDD_FFI_KIND_INT32:
  case CDD_FFI_KIND_ENUM_REF: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-LONG SIGNED");
  }
  case CDD_FFI_KIND_UINT32: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-LONG UNSIGNED");
  }
  case CDD_FFI_KIND_INT64: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-DOUBLE SIGNED");
  }
  case CDD_FFI_KIND_UINT64: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE BINARY-DOUBLE UNSIGNED");
  }
  case CDD_FFI_KIND_FLOAT32: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE COMP-1");
  }
  case CDD_FFI_KIND_FLOAT64: {
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE COMP-2");
  }
  case CDD_FFI_KIND_TYPEDEF_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    int wcat = 0;
    rc = cdd_cobol_classify_word_typedef(type->ref_name, &wcat);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (wcat == 1) {
#if defined(_WIN64) || (ULONG_MAX > 0xffffffffUL)
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-DOUBLE UNSIGNED");
#else
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG UNSIGNED");
#endif
    }
    if (wcat == 2) {
#if ULONG_MAX > 0xffffffffUL
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-DOUBLE UNSIGNED");
#else
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG UNSIGNED");
#endif
    }
    if (wcat == 3) {
#if defined(_WIN64) || (ULONG_MAX > 0xffffffffUL)
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-DOUBLE SIGNED");
#else
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG SIGNED");
#endif
    }
    if (wcat == 4) {
#if ULONG_MAX > 0xffffffffUL
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-DOUBLE SIGNED");
#else
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG SIGNED");
#endif
    }
    rc = cdd_cobol_find_type_node(ir, type->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF) {
      return cdd_cobol_map_usage_clause(ir, &rn->return_or_base_type,
                                        elem_bytes, out_clause, clause_cap);
    }
    if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG SIGNED");
    }
    if (rn && rn->size_bytes > 0) {
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "PIC X(%lu)",
                                      (unsigned long)rn->size_bytes);
    }
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE POINTER");
  }
  case CDD_FFI_KIND_STRUCT_REF:
  case CDD_FFI_KIND_TEMPLATE_STRUCT_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    size_t sz = elem_bytes;
    rc = cdd_cobol_find_type_node(ir, type->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF) {
      return cdd_cobol_map_usage_clause(ir, &rn->return_or_base_type,
                                        elem_bytes, out_clause, clause_cap);
    }
    if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE BINARY-LONG SIGNED");
    }
    if (rn && rn->size_bytes > 0)
      sz = rn->size_bytes;
    if (sz == 0) {
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                      "USAGE POINTER");
    }
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "PIC X(%lu)",
                                    (unsigned long)sz);
  }
  default:
    if (elem_bytes > 0) {
      return cdd_ffi_snprintf_checked(out_clause, clause_cap, "PIC X(%lu)",
                                      (unsigned long)elem_bytes);
    }
    return cdd_ffi_snprintf_checked(out_clause, clause_cap, "%s",
                                    "USAGE POINTER");
  }
}

/*
 * @brief Emits `<lib_stem>.cpy` COBOL Data Copybook with exact C ABI struct
 * padding (`FILLER PIC X(n)`), `REDEFINES` unions, `OCCURS N TIMES` arrays, and
 * `CONSTANT AS` / `88`-level enums & macros.
 *
 * @param[in] ir Layout-annotated FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] cpy_file Copybook filename (`<lib_stem>.cpy`).
 * @param[in] mod_word Sanitized COBOL module word.
 * @param[in] node_words Parallel array of unique COBOL words for `ir->nodes`.
 * @return CDD_C_SUCCESS on success, or error code on I/O/OOM failure.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_emit_copybook(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *cpy_file, const char *mod_word, char **node_words) {
  FILE *fp = NULL;
  cobol_scope_t cpy_scope;
  size_t i;
  size_t j;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(&cpy_scope, 0, sizeof(cpy_scope));

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].kind != CDD_FFI_NODE_FUNCTION &&
        ir->nodes[i].kind != CDD_FFI_NODE_ENUM &&
        !(ir->nodes[i].kind == CDD_FFI_NODE_STRUCT &&
          ir->nodes[i].fields_count == 0)) {
      char tmp_w[COBOL_MAX_WORD_LEN + 1];
      rc = cdd_cobol_scope_make_unique(&cpy_scope, node_words[i], NULL, tmp_w,
                                       sizeof(tmp_w));
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cobol_scope_free(&cpy_scope));
      }
    }
  }

  rc = cdd_ffi_open_output_file(config->output_dir, cpy_file, &fp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cobol_scope_free(&cpy_scope));
  }

  rc = cdd_ffi_write_fmt(
      fp,
      "      *> @file %.48s\n"
      "      *> @brief Auto-generated Dual Fixed/Free COBOL ABI Copybook.\n"
      "      *> @module %.30s\n"
      "      *> @details Byte-exact C ABI constants, enums, and records.\n"
      "      *> @record CDD-FFI-ABI-READY Sentinel ABI readiness constant.\n"
      "       01 CDD-FFI-ABI-READY CONSTANT AS 1.\n\n",
      cpy_file, mod_word);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];

    if (node->kind == CDD_FFI_NODE_FUNCTION)
      continue;

    rc = cdd_ffi_emit_translated_trivia(fp, node->leading_trivia,
                                        &k_cobol_cpy_trivia_style);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (node->doc) {
      rc = cdd_ffi_emit_translated_doc(fp, node->doc, "      ",
                                       &k_cobol_cpy_comment_style);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    if (node->kind == CDD_FFI_NODE_MACRO) {
      const char *raw_val =
          node->evaluated_value
              ? node->evaluated_value
              : (node->variants_count > 0 ? node->variants[0].value : NULL);
      if (!raw_val)
        continue;

      if (node->inferred_type == CDD_FFI_MACRO_TYPE_INT) {
        char lit[96];
        char head_b[64];
        char tail_b[128];
        rc = cobol_normalize_int_literal(raw_val, 1, lit, sizeof(lit));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                      node_words[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b), "CONSTANT AS %s",
                                      lit);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "record", node_words[i], head_b, tail_b,
                                 "          ", 1);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_FLOAT) {
        char flit[96];
        char head_b[64];
        char tail_b[128];
        size_t fi;
        size_t fpos = 0;
        for (fi = 0; raw_val[fi] != '\0' && fpos + 1 < sizeof(flit); fi++) {
          char c = raw_val[fi];
          if (c == '\'')
            continue;
          if (isdigit((unsigned char)c) ||
              memchr(".-+", (unsigned char)c, 3) != NULL) {
            flit[fpos++] = c;
          }
        }
        flit[fpos] = '\0';
        if (fpos == 0) {
          rc = cdd_ffi_snprintf_checked(flit, sizeof(flit), "%s", "0");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                      node_words[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b), "CONSTANT AS %s",
                                      flit);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "record", node_words[i], head_b, tail_b,
                                 "          ", 1);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_STRING) {
        char head_b[64];
        char tail_b[256];
        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                      node_words[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(
            tail_b, sizeof(tail_b),
            raw_val[0] == '"' ? "CONSTANT AS %.40s" : "CONSTANT AS \"%.38s\"",
            raw_val);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "record", node_words[i], head_b, tail_b,
                                 "          ", 1);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    } else if (node->kind == CDD_FFI_NODE_ENUM) {
      char item_word[COBOL_MAX_WORD_LEN + 1];
      char raw_item[96];
      char item_head[64];

      for (j = 0; j < node->variants_count; j++) {
        const cdd_ffi_enum_variant_t *var = &node->variants[j];
        char v_word[COBOL_MAX_WORD_LEN + 1];
        char v_const[96];
        char head_b[64];
        char tail_b[128];
        const char *v_src;

        if (var->doc) {
          rc = cdd_ffi_emit_translated_doc(fp, var->doc, "      ",
                                           &k_cobol_cpy_comment_style);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_cobol_scope_make_unique(&cpy_scope, var->name, NULL, v_word,
                                         sizeof(v_word));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        v_src = (var->number_details && var->number_details->raw_spelling)
                    ? var->number_details->raw_spelling
                    : var->value;
        if (v_src) {
          rc = cobol_normalize_int_literal(v_src, 1, v_const, sizeof(v_const));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_snprintf_checked(v_const, sizeof(v_const), "%lu",
                                        (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }

        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                      v_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b), "CONSTANT AS %s",
                                      v_const);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "record", v_word, head_b, tail_b,
                                 "          ", 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      rc = cdd_ffi_snprintf_checked(raw_item, sizeof(raw_item), "%s-ITEM",
                                    node_words[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_cobol_scope_make_unique(&cpy_scope, raw_item, NULL, item_word,
                                       sizeof(item_word));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_snprintf_checked(item_head, sizeof(item_head),
                                    "       01 %s", item_word);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = emit_cobol_cpy_decl(fp, "record", item_word, item_head,
                               "USAGE BINARY-LONG SIGNED", "          ", 0);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < node->variants_count; j++) {
        const cdd_ffi_enum_variant_t *var = &node->variants[j];
        char cond_word[COBOL_MAX_WORD_LEN + 1];
        char v_dec[96];
        char head_b[64];
        char tail_b[128];
        const char *v_src;

        rc = cdd_cobol_scope_make_unique(&cpy_scope, var->name, "IS-",
                                         cond_word, sizeof(cond_word));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        v_src = (var->number_details && var->number_details->raw_spelling)
                    ? var->number_details->raw_spelling
                    : var->value;
        if (v_src) {
          rc = cobol_normalize_int_literal(v_src, 0, v_dec, sizeof(v_dec));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_snprintf_checked(v_dec, sizeof(v_dec), "%lu",
                                        (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }

        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "          88 %s",
                                      cond_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc =
            cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b), "VALUE %s", v_dec);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "field", cond_word, head_b, tail_b,
                                 "             ", 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fp, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_STRUCT) {
      if (node->fields_count == 0) {
        char h_word[COBOL_MAX_WORD_LEN + 1];
        char raw_h[96];
        char head_b[64];
        rc = cdd_ffi_snprintf_checked(raw_h, sizeof(raw_h), "%s-HANDLE",
                                      node_words[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_cobol_scope_make_unique(&cpy_scope, raw_h, NULL, h_word,
                                         sizeof(h_word));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                      h_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = emit_cobol_cpy_decl(fp, "record", h_word, head_b, "USAGE POINTER",
                                 "          ", 1);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        cobol_scope_t fld_scope;
        memset(&fld_scope, 0, sizeof(fld_scope));

        rc = cdd_ffi_write_fmt(fp,
                               "      *> @record %.30s C ABI struct.\n"
                               "       01 %s.\n",
                               node_words[i], node_words[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_fld_scope;
        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          char f_word[COBOL_MAX_WORD_LEN + 1];
          char usage_str[128];
          char head_b[64];
          char tail_b[192];
          size_t elem_sz;

          if (fld->doc) {
            rc = cdd_ffi_emit_translated_doc(fp, fld->doc, "      ",
                                             &k_cobol_cpy_comment_style);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_fld_scope;
          }
          if (fld->pad_before_bytes > 0) {
            rc = cdd_ffi_write_fmt(
                fp,
                "      *> @field FILLER Explicit C ABI alignment padding.\n"
                "          05 FILLER PIC X(%lu).\n",
                (unsigned long)fld->pad_before_bytes);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_fld_scope;
          }
          if (fld->bitfield_width > 0 && fld->size_bytes == 0) {
            rc = cdd_ffi_write_fmt(
                fp, "      *> | Bitfield %.24s (%d bits) shares storage\n",
                fld->name ? fld->name : "bf", fld->bitfield_width);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_fld_scope;
            continue;
          }

          rc = cdd_cobol_scope_make_unique(&fld_scope, fld->name, NULL, f_word,
                                           sizeof(f_word));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_fld_scope;

          elem_sz = fld->type.array_size > 0
                        ? (fld->size_bytes / (size_t)fld->type.array_size)
                        : fld->size_bytes;
          rc = cdd_cobol_map_usage_clause(ir, &fld->type, elem_sz, usage_str,
                                          sizeof(usage_str));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_fld_scope;

          rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b),
                                        "          05 %s", f_word);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_fld_scope;
          if (fld->type.array_size > 0) {
            rc = cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b),
                                          "OCCURS %ld TIMES %s",
                                          fld->type.array_size, usage_str);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_fld_scope;
          } else {
            rc = cdd_ffi_snprintf_checked(tail_b, sizeof(tail_b), "%s",
                                          usage_str);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_fld_scope;
          }

          rc = emit_cobol_cpy_decl(fp, "field", f_word, head_b, tail_b,
                                   "             ", 0);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_fld_scope;
        }
        if (node->trailing_pad_bytes > 0) {
          rc = cdd_ffi_write_fmt(
              fp,
              "      *> @field FILLER Explicit C ABI trailing padding.\n"
              "          05 FILLER PIC X(%lu).\n",
              (unsigned long)node->trailing_pad_bytes);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_fld_scope;
        }
        rc = cdd_ffi_write_str(fp, "\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_fld_scope;

      cleanup_fld_scope: {
        rc = cdd_c_keep_err(rc, cdd_cobol_scope_free(&fld_scope));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      }
    } else if (node->kind == CDD_FFI_NODE_UNION) {
      size_t u_size = node->size_bytes > 0 ? node->size_bytes : 8;
      char raw_word[COBOL_MAX_WORD_LEN + 1];
      char raw_base[96];
      cobol_scope_t var_scope;

      memset(&var_scope, 0, sizeof(var_scope));
      rc = cdd_ffi_snprintf_checked(raw_base, sizeof(raw_base), "%s-RAW",
                                    node_words[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_var_scope;
      rc = cdd_cobol_scope_make_unique(&var_scope, raw_base, NULL, raw_word,
                                       sizeof(raw_word));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_var_scope;
      rc = cdd_ffi_write_fmt(fp,
                             "      *> @record %.30s C ABI union.\n"
                             "       01 %s.\n"
                             "      *> @field %.30s Raw union byte storage.\n"
                             "          05 %s PIC X(%lu).\n",
                             node_words[i], node_words[i], raw_word, raw_word,
                             (unsigned long)u_size);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_var_scope;
      for (j = 0; j < node->fields_count; j++) {
        const cdd_ffi_field_t *fld = &node->fields[j];
        char v_word[COBOL_MAX_WORD_LEN + 1];
        char val_word[COBOL_MAX_WORD_LEN + 1];
        char val_raw[96];
        char usage_str[128];
        char rdef_head[64];
        char rdef_tail[64];
        char val_head[64];
        char val_tail[192];
        size_t elem_sz;
        size_t rem_pad;

        rc = cdd_cobol_scope_make_unique(&var_scope, fld->name, NULL, v_word,
                                         sizeof(v_word));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;
        rc = cdd_ffi_snprintf_checked(val_raw, sizeof(val_raw), "%s-V", v_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;
        rc = cdd_cobol_scope_make_unique(&var_scope, val_raw, NULL, val_word,
                                         sizeof(val_word));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;

        elem_sz = fld->type.array_size > 0
                      ? (fld->size_bytes / (size_t)fld->type.array_size)
                      : fld->size_bytes;
        rc = cdd_cobol_map_usage_clause(ir, &fld->type, elem_sz, usage_str,
                                        sizeof(usage_str));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;

        rc = cdd_ffi_snprintf_checked(rdef_head, sizeof(rdef_head),
                                      "          05 %s", v_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;
        rc = cdd_ffi_snprintf_checked(rdef_tail, sizeof(rdef_tail),
                                      "REDEFINES %s", raw_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;
        rc = emit_cobol_cpy_decl(fp, "field", v_word, rdef_head, rdef_tail,
                                 "             ", 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;

        rc = cdd_ffi_snprintf_checked(val_head, sizeof(val_head),
                                      "             10 %s", val_word);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;
        if (fld->type.array_size > 0) {
          rc = cdd_ffi_snprintf_checked(val_tail, sizeof(val_tail),
                                        "OCCURS %ld TIMES %s",
                                        fld->type.array_size, usage_str);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_var_scope;
        } else {
          rc = cdd_ffi_snprintf_checked(val_tail, sizeof(val_tail), "%s",
                                        usage_str);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_var_scope;
        }
        rc = emit_cobol_cpy_decl(fp, "field", val_word, val_head, val_tail,
                                 "                ", 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_var_scope;

        rem_pad = (fld->size_bytes > 0 && u_size > fld->size_bytes)
                      ? (u_size - fld->size_bytes)
                      : fld->union_tail_pad_bytes;
        if (rem_pad > 0) {
          rc = cdd_ffi_write_fmt(
              fp,
              "      *> @field FILLER Explicit C ABI union padding.\n"
              "             10 FILLER PIC X(%lu).\n",
              (unsigned long)rem_pad);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_var_scope;
        }
      }
      rc = cdd_ffi_write_str(fp, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_var_scope;

    cleanup_var_scope: {
      rc = cdd_c_keep_err(rc, cdd_cobol_scope_free(&var_scope));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    } else {
      /* CDD_FFI_NODE_TYPEDEF */
      char usage_str[128];
      char head_b[64];
      rc = cdd_cobol_map_usage_clause(ir, &node->return_or_base_type,
                                      node->size_bytes, usage_str,
                                      sizeof(usage_str));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_snprintf_checked(head_b, sizeof(head_b), "       01 %s",
                                    node_words[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = emit_cobol_cpy_decl(fp, "record", node_words[i], head_b, usage_str,
                               "          ", 1);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup: {
  return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp)),
                        cdd_cobol_scope_free(&cpy_scope));
}
}
