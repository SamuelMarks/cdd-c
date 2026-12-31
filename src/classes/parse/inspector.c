/**
 * @file inspector.c
 * @brief Implementation of C code inspection logic.
 *
 * Implements scanning of types (using text heuristics) and functions (using
 * Token/CST analysis).
 *
 * Updated to support C23 Enum fixed types and single-line definitions.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "win_compat_sym.h"

#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "classes/parse/cdd_lexer.h"
#include "classes/parse/cdd_serde.h"
#include "classes/parse/code2schema.h" /* For parse_struct_member_line */
#include "classes/parse/inspector.h"
#include "functions/parse/cst.h" /* For CST analysis */
#include "functions/parse/str.h" /* For string duplication and utilities */
#include "functions/parse/tokenizer.h"
/* clang-format on */

/* --- Type Definitions Logic --- */

/*
 * @brief Initializes a list of discovered C type definitions.
 *
 * @param[out] list Pointer to the TypeDefList structure to initialize.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t type_def_list_init(struct TypeDefList *list) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_cdd_fail_type_def_list_init;
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
  if (g_cdd_fail_type_def_list_init && --g_cdd_fail_type_def_list_init == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  if (!list)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  list->size = 0;
  list->capacity = 0;
  list->items = NULL;
  return CDD_C_SUCCESS;
}

/*
 * @brief Releases memory held by a C type definition list.
 *
 * @param[in,out] list Pointer to the TypeDefList structure to free.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t type_def_list_free(struct TypeDefList *list) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!list)
    return CDD_C_SUCCESS;
  if (list->items) {
    for (i = 0; i < list->size; ++i) {
      if (list->items[i].name)
        C_CDD_FREE(list->items[i].name);
      if (list->items[i].kind == KIND_ENUM) {
        if (list->items[i].details.enum_members) {
          rc = CDD_C_FIRST_ERR(
              rc, enum_members_free(list->items[i].details.enum_members));
          C_CDD_FREE(list->items[i].details.enum_members);
        }
      } else {
        if (list->items[i].details.struct_fields) {
          rc = CDD_C_FIRST_ERR(
              rc, struct_fields_free(list->items[i].details.struct_fields));
          C_CDD_FREE(list->items[i].details.struct_fields);
        }
      }
    }
    C_CDD_FREE(list->items);
    list->items = NULL;
  }
  list->size = 0;
  list->capacity = 0;
  return rc;
}

/**
 * @brief Adds or sets type def.
 *
 * @param[in,out] list Target `TypeDefList` to append to.
 * @param[in] kind Type definition kind (`KIND_ENUM` or `KIND_STRUCT`).
 * @param[in] name Type identifier name.
 * @param[in] details Pointer to `EnumMembers` or `StructFields` details.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static cdd_c_error_t add_type_def(struct TypeDefList *list,
                                  const enum TypeDefinitionKind kind,
                                  const char *name, void *details) {
  struct TypeDefinition *item;
  cdd_c_error_t rc;

  if (list->size >= list->capacity) {
    size_t new_cap = (list->capacity == 0) ? 8 : list->capacity * 2;
    struct TypeDefinition *new_items = (struct TypeDefinition *)C_CDD_REALLOC(
        list->items, new_cap * sizeof(struct TypeDefinition));
    if (!new_items) {
      C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
      return CDD_C_ERROR_MEMORY;
    }
    list->items = new_items;
    list->capacity = new_cap;
  }

  item = &list->items[list->size];
  item->kind = kind;
  rc = c_cdd_strdup(name, &item->name);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (kind == KIND_ENUM)
    item->details.enum_members = (struct EnumMembers *)details;
  else
    item->details.struct_fields = (struct StructFields *)details;

  list->size++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the first occurrence of `target` outside closed inline comments
 * and string literals.
 *
 * @param[in] s Input string to scan.
 * @param[in] target Character to locate (e.g. '{' or '}').
 * @param[out] out Pointer to matching character in `s`, or NULL if not found.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t find_code_char(char *s, char target, char **out) {
  int in_str = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (*s) {
    if (!in_str && s[0] == '/' && s[1] == '/') {
      *out = NULL;
      return CDD_C_SUCCESS;
    }
    if (!in_str && s[0] == '/' && s[1] == '*') {
      char *end = strstr(s + 2, "*/");
      if (end) {
        s = end + 2;
        continue;
      }
    }
    if (*s == '"') {
      in_str = !in_str;
    } else if (!in_str && *s == target) {
      *out = s;
      return CDD_C_SUCCESS;
    }
    s++;
  }
  *out = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Splits a mutable string on `delim` while ignoring delimiters inside
 * closed inline comments or string literals.
 *
 * @param[in,out] cursor Pointer to current scan position (updated to next
 * segment or NULL).
 * @param[in] delim Delimiter character (e.g. ';' or ',').
 * @param[out] out_tok Output pointer to token start, or NULL if exhausted.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t next_delim_tok(char **cursor, char delim, char **out_tok) {
  char *s = *cursor;
  char *start;
  int in_str = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!s) {
    *out_tok = NULL;
    return CDD_C_SUCCESS;
  }
  while (*s == delim)
    s++;
  if (!*s) {
    *cursor = NULL;
    *out_tok = NULL;
    return CDD_C_SUCCESS;
  }
  start = s;
  while (*s) {
    if (!in_str && s[0] == '/' && s[1] == '*') {
      char *end = strstr(s + 2, "*/");
      if (end) {
        s = end + 2;
        continue;
      }
    }
    if (*s == '"') {
      in_str = !in_str;
    } else if (!in_str && *s == delim) {
      *s = '\0';
      *cursor = s + 1;
      *out_tok = start;
      return CDD_C_SUCCESS;
    }
    s++;
  }
  *cursor = NULL;
  *out_tok = start;
  return CDD_C_SUCCESS;
}

/*
 * @brief Scans a C source or header file for struct, enum, and typedef
 * declarations.
 *
 * @param[in] filename Path to the C source or header file to scan.
 * @param[in,out] out Target TypeDefList to populate with discovered types.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t c_inspector_scan_file_types(const char *filename,
                                          struct TypeDefList *out) {
  FILE *fp = NULL;
  char line[2048];
  char pending_comment[2048];
  size_t pending_len = 0;
  /* Simple State Machine */
  enum { ST_NONE, ST_ENUM, ST_STRUCT } state = ST_NONE;
  char current_name[64] = {0};
  int in_union_sub = 0;
  int in_block_comment = 0;
  int is_typedef = 0;
  int awaiting_brace = 0;
  int pending_is_enum = 0;

  struct EnumMembers *curr_em = NULL;
  struct StructFields *curr_sf = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  if (!filename || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  pending_comment[0] = '\0';

#if defined(_MSC_VER)
  if (fopen_s(&fp, filename, "r") != 0)
    fp = NULL;
#else
  fp = fopen(filename, "r");
#endif
  if (!fp) {
    if (errno == ENOENT)
      return CDD_C_ERROR_NOT_FOUND;
    return CDD_C_ERROR_IO;
  }

  while (fgets(line, sizeof(line), fp)) {
    char *p = line;
    char *close_brace = NULL;

    /* Inner loop to handle multiple tokens/state changes on one line */
    while (*p) {
      /* Trim Leading WS */
      while (*p && isspace((unsigned char)*p))
        p++;
      if (!*p)
        break;

      if (state == ST_NONE) {
        int starts1 = false, starts2 = false;
        int is_cmt = (p[0] == '/' && (p[1] == '*' || p[1] == '/')) ? 1 : 0;
        /* Collect standalone or leading comment lines before struct/enum */
        if (in_block_comment || is_cmt) {
          int is_blk = in_block_comment || (p[1] == '*');
          char *c_end =
              is_blk ? strstr(in_block_comment ? p : (p + 2), "*/") : NULL;
          size_t clen = c_end ? (size_t)((c_end + 2) - p) : strlen(p);
          size_t k;
          for (k = 0; k < clen && pending_len + 1 < sizeof(pending_comment);
               ++k) {
            pending_comment[pending_len++] = p[k];
          }
          if (pending_len + 1 < sizeof(pending_comment))
            pending_comment[pending_len++] = '\n';
          pending_comment[pending_len] = '\0';
          if (c_end) {
            in_block_comment = 0;
            p = c_end + 2;
            continue;
          } else {
            if (is_blk)
              in_block_comment = 1;
            break;
          }
        }
        if (awaiting_brace && *p == '{') {
          awaiting_brace = 0;
          starts1 = pending_is_enum;
          starts2 = !pending_is_enum;
        } else {
          awaiting_brace = 0;
          if (strncmp(p, "typedef ", 8) == 0) {
            is_typedef = 1;
            p += 8;
            while (*p && isspace((unsigned char)*p))
              p++;
            if (strncmp(p, "_Check_return_", 14) == 0 &&
                !isalnum((unsigned char)p[14]) && p[14] != '_') {
              p += 14;
              while (*p && isspace((unsigned char)*p))
                p++;
            }
          }
          rc = c_cdd_str_starts_with(p, "enum ", &starts1);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_scan;
          rc = c_cdd_str_starts_with(p, "struct ", &starts2);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_scan;
          if (!starts1 && strncmp(p, "enum{", 5) == 0)
            starts1 = 1;
          if (!starts2 && strncmp(p, "struct{", 7) == 0)
            starts2 = 1;
        }
        if (starts1 || starts2) {
          char *brace = NULL;
          int is_enum = starts1;
          rc = find_code_char(p, '{', &brace);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_scan;

          if (*p != '{') {
            const char *name_start =
                p + (is_enum ? (p[4] == '{' ? 4 : 5) : (p[6] == '{' ? 6 : 7));
            const char *name_end_ptr =
                brace ? (const char *)brace : (p + strlen(p));

            /* Handle C23 enum fixed type or C++ inheritance: [enum|struct] Name
             * : ... { */
            {
              const char *colon = NULL;
              const char *scan = name_start;
              while (scan < name_end_ptr) {
                if (*scan == ':') {
                  colon = scan;
                  break;
                }
                scan++;
              }
              if (colon) {
                name_end_ptr = colon;
              }
            }

            if (name_end_ptr > name_start) {
              size_t n_len = (size_t)(name_end_ptr - name_start);

              /* Trim leading whitespace from name */
              while (n_len > 0 && isspace((unsigned char)*name_start)) {
                name_start++;
                n_len--;
              }

              /* Trim trailing spaces from name buffer range */
              while (n_len > 0 && isspace((unsigned char)name_start[n_len - 1]))
                n_len--;

              if (!brace && (memchr(name_start, '(', n_len) != NULL ||
                             memchr(name_start, ')', n_len) != NULL ||
                             memchr(name_start, '*', n_len) != NULL ||
                             memchr(name_start, ',', n_len) != NULL ||
                             memchr(name_start, ';', n_len) != NULL)) {
                current_name[0] = 0;
                p++;
                continue;
              }

              /* Extract trailing identifier if preceded by attribute macros */
              {
                size_t tail_e = n_len;
                size_t tail_s = n_len;
                while (tail_s > 0 &&
                       (isalnum((unsigned char)name_start[tail_s - 1]) ||
                        name_start[tail_s - 1] == '_')) {
                  tail_s--;
                }
                if (tail_s < tail_e && tail_s > 0) {
                  name_start += tail_s;
                  n_len = tail_e - tail_s;
                }
              }

              if (n_len >= sizeof(current_name))
                n_len = sizeof(current_name) - 1;

              memcpy(current_name, name_start, n_len);
              current_name[n_len] = '\0';
            } else {
              current_name[0] = 0;
            }
          }

          if (brace) {
            if (is_enum) {
              curr_em = (struct EnumMembers *)C_CDD_CALLOC(1, sizeof(*curr_em));
              if (!curr_em) {
                rc = CDD_C_ERROR_MEMORY;
                goto cleanup_scan;
              }
              rc = enum_members_init(curr_em);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_scan;
              if (pending_comment[0] != '\0') {
                rc = cdd_serde_parse_enum_comment(pending_comment, curr_em);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_scan;
                pending_comment[0] = '\0';
                pending_len = 0;
              }
              state = ST_ENUM;
            } else {
              curr_sf =
                  (struct StructFields *)C_CDD_CALLOC(1, sizeof(*curr_sf));
              if (!curr_sf) {
                rc = CDD_C_ERROR_MEMORY;
                goto cleanup_scan;
              }
              rc = struct_fields_init(curr_sf);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_scan;
              if (pending_comment[0] != '\0') {
                rc =
                    cdd_serde_parse_container_comment(pending_comment, curr_sf);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_scan;
                pending_comment[0] = '\0';
                pending_len = 0;
              }
              state = ST_STRUCT;
            }

            /* Advance p to inside the brace */
            p = brace + 1;
            continue;
          } else {
            /* If no semicolon on line, opening brace may be on the next line */
            if (strchr(p, ';') == NULL) {
              awaiting_brace = 1;
              pending_is_enum = is_enum;
            } else {
              pending_comment[0] = '\0';
              pending_len = 0;
              is_typedef = 0;
            }
            break;
          }
        }
        /* Skip unknown content in ST_NONE */
        if (*p == ';') {
          pending_comment[0] = '\0';
          pending_len = 0;
          is_typedef = 0;
        }
        p++;
      } else {
        /* Inside a definition block */
        rc = find_code_char(p, '}', &close_brace);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_scan;

        if (close_brace && state == ST_STRUCT && in_union_sub) {
          /* Closing `}` of nested `union { ... } data;` inside a tagged union
           * struct */
          in_union_sub = 0;
          pending_comment[0] = '\0';
          pending_len = 0;
          p = close_brace + 1;
          while (*p && (*p != ';' && *p != '}'))
            p++;
          if (*p == ';')
            p++;
          continue;
        }

        if (close_brace) {
          *close_brace =
              '\0'; /* Temporarily terminate to parse members up to } */
        }

        /* Parse Member string in p (up to terminator) */
        /* For enums on one line: "A, B" */
        if (state == ST_ENUM && *p) {
          if (in_block_comment) {
            char *bc_end = strstr(p, "*/");
            if (bc_end) {
              in_block_comment = 0;
              p = bc_end + 2;
              continue;
            }
            break;
          }
          {
            int is_cmt = (p[0] == '/' && (p[1] == '*' || p[1] == '/')) ? 1 : 0;
            if (is_cmt) {
              char *bc_end = (p[1] == '*') ? strstr(p + 2, "*/") : NULL;
              size_t clen = bc_end ? (size_t)((bc_end + 2) - p) : strlen(p);
              size_t k;
              for (k = 0; k < clen && pending_len + 1 < sizeof(pending_comment);
                   ++k) {
                pending_comment[pending_len++] = p[k];
              }
              if (pending_len + 1 < sizeof(pending_comment))
                pending_comment[pending_len++] = '\n';
              pending_comment[pending_len] = '\0';
              if (p[1] == '*') {
                if (bc_end) {
                  p = bc_end + 2;
                  continue;
                }
                in_block_comment = 1;
              }
              break;
            }
          }
          {
            char *unclosed_c = strstr(p, "/*");
            if (unclosed_c && strstr(unclosed_c + 2, "*/") == NULL) {
              *unclosed_c = '\0';
              in_block_comment = 1;
            }
          }
          {
            char *copy = NULL;
            rc = c_cdd_strdup(p, &copy);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_scan;
            {
              char *ctx = copy;
              char *tok = NULL;
              rc = next_delim_tok(&ctx, ',', &tok);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(copy);
                goto cleanup_scan;
              }
              while (tok) {
                char var_cmt[512];
                size_t vc_pos = 0;
                char var_rename[64] = {0};
                int var_skip = 0;
                int var_other = 0;
                enum CddSerdeCaseRule var_case = CDD_SERDE_CASE_NONE;
                char var_rep_from[32] = {0};
                char var_rep_to[32] = {0};
                char *c_start;
                char *eq;

                var_cmt[0] = '\0';
                if (pending_comment[0] != '\0') {
                  size_t k;
                  for (k = 0; pending_comment[k] != '\0' &&
                              vc_pos + 1 < sizeof(var_cmt);
                       ++k) {
                    var_cmt[vc_pos++] = pending_comment[k];
                  }
                  var_cmt[vc_pos] = '\0';
                  pending_comment[0] = '\0';
                  pending_len = 0;
                }
                while ((c_start = strstr(tok, "/*")) != NULL) {
                  char *c_end = strstr(c_start + 2, "*/");
                  size_t clen =
                      c_end ? (size_t)((c_end + 2) - c_start) : strlen(c_start);
                  size_t k;
                  for (k = 0; k < clen && vc_pos + 1 < sizeof(var_cmt); ++k)
                    var_cmt[vc_pos++] = c_start[k];
                  var_cmt[vc_pos] = '\0';
                  if (c_end)
                    memmove(c_start, c_end + 2, strlen(c_end + 2) + 1);
                  else {
                    *c_start = '\0';
                    in_block_comment = 1;
                  }
                }
                eq = strchr(tok, '=');
                if (eq)
                  *eq = 0;
                if (strchr(tok, '{') != NULL) {
                  tok = strrchr(tok, '{') + 1;
                }
                if (tok[0] == '#') {
                  tok += strlen(tok);
                }
                rc = c_cdd_str_trim_trailing_whitespace(tok);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(copy);
                  goto cleanup_scan;
                }
                while (*tok && isspace((unsigned char)*tok))
                  tok++;
                if (*tok) {
                  char effective_rename[128] = {0};
                  const char *member_tok = tok;
                  size_t ename_len = strlen(current_name);
                  if (strncmp(tok, current_name, ename_len) == 0 &&
                      tok[ename_len] == '_' && tok[ename_len + 1] != '\0') {
                    member_tok = tok + ename_len + 1;
                  }
                  if (var_cmt[0] != '\0') {
                    rc = cdd_serde_parse_enum_variant_comment_ex(
                        var_cmt, var_rename, sizeof(var_rename), &var_skip,
                        &var_case, var_rep_from, sizeof(var_rep_from),
                        var_rep_to, sizeof(var_rep_to), &var_other, NULL, 0);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(copy);
                      goto cleanup_scan;
                    }
                  }
                  if (var_rename[0] != '\0') {
                    CDD_STRCPY(effective_rename, sizeof(effective_rename),
                               var_rename);
                  } else if (var_case != CDD_SERDE_CASE_NONE ||
                             var_rep_from[0] != '\0') {
                    char tmp_v[128];
                    CDD_STRCPY(tmp_v, sizeof(tmp_v), member_tok);
                    if (var_case != CDD_SERDE_CASE_NONE) {
                      rc = cdd_serde_transform_case(tmp_v, var_case,
                                                    effective_rename,
                                                    sizeof(effective_rename));
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(copy);
                        goto cleanup_scan;
                      }
                      CDD_STRCPY(tmp_v, sizeof(tmp_v), effective_rename);
                    }
                    if (var_rep_from[0] != '\0') {
                      rc = cdd_serde_replace_str(tmp_v, var_rep_from,
                                                 var_rep_to, effective_rename,
                                                 sizeof(effective_rename));
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(copy);
                        goto cleanup_scan;
                      }
                    }
                  }
                  rc = enum_members_add_ex(
                      curr_em, member_tok,
                      effective_rename[0] ? effective_rename : NULL, var_skip);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(copy);
                    goto cleanup_scan;
                  }
                  if (var_other) {
                    curr_em->serde_other_idx = (int)(curr_em->size - 1);
                  }
                  if (var_cmt[0] != '\0') {
                    rc = cdd_serde_parse_enum_variant_comment_ex(
                        var_cmt, var_rename, sizeof(var_rename), &var_skip,
                        &var_case, var_rep_from, sizeof(var_rep_from),
                        var_rep_to, sizeof(var_rep_to), NULL, curr_em,
                        curr_em->size - 1);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(copy);
                      goto cleanup_scan;
                    }
                  }
                }
                rc = next_delim_tok(&ctx, ',', &tok);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(copy);
                  goto cleanup_scan;
                }
              }
              C_CDD_FREE(copy);
            }
          }
        } else if (state == ST_STRUCT) {
          if (*p) {
            if (in_block_comment) {
              char *bc_end = strstr(p, "*/");
              size_t clen = bc_end ? (size_t)((bc_end + 2) - p) : strlen(p);
              size_t k;
              for (k = 0; k < clen && pending_len + 1 < sizeof(pending_comment);
                   ++k) {
                pending_comment[pending_len++] = p[k];
              }
              if (pending_len + 1 < sizeof(pending_comment))
                pending_comment[pending_len++] = '\n';
              pending_comment[pending_len] = '\0';
              if (bc_end) {
                in_block_comment = 0;
                p = bc_end + 2;
                if (close_brace) {
                  *close_brace = '}';
                  close_brace = NULL;
                }
                continue;
              }
              break;
            }
            {
              int is_cmt =
                  (p[0] == '/' && (p[1] == '*' || p[1] == '/')) ? 1 : 0;
              /* Check for nested `union {` inside tagged union struct */
              if (strncmp(p, "union", 5) == 0 &&
                  (isspace((unsigned char)p[5]) || p[5] == '{') &&
                  strchr(p, '{') != NULL) {
                char *ubrace = strchr(p, '{');
                in_union_sub = 1;
                curr_sf->is_union = 1;
                /* Remove preceding `enum <Name>_tag tag;` field if present */
                if (curr_sf->size > 0 &&
                    strcmp(curr_sf->fields[curr_sf->size - 1].name, "tag") ==
                        0) {
                  rc = CDD_C_FIRST_ERR(
                      rc, struct_field_free_contents(
                              &curr_sf->fields[curr_sf->size - 1]));
                  curr_sf->size--;
                }
                p = ubrace + 1;
                if (close_brace) {
                  *close_brace = '}';
                  close_brace = NULL;
                }
                continue;
              }
              /* If the line begins with a comment, accumulate into
               * pending_comment for the next field */
              if (is_cmt) {
                char *bc_end = (p[1] == '*') ? strstr(p + 2, "*/") : NULL;
                size_t clen = bc_end ? (size_t)((bc_end + 2) - p) : strlen(p);
                size_t k;
                for (k = 0;
                     k < clen && pending_len + 1 < sizeof(pending_comment);
                     ++k) {
                  pending_comment[pending_len++] = p[k];
                }
                if (pending_len + 1 < sizeof(pending_comment))
                  pending_comment[pending_len++] = '\n';
                pending_comment[pending_len] = '\0';
                if (p[1] == '*') {
                  if (bc_end) {
                    p = bc_end + 2;
                    if (close_brace) {
                      *close_brace = '}';
                      close_brace = NULL;
                    }
                    continue;
                  }
                  in_block_comment = 1;
                  break;
                }
              } else {
                /* Support multiple fields on same line separated by semicolon,
                 * while attaching trailing comments on the same line to the
                 * preceding field */
                char *copy = NULL;
                rc = c_cdd_strdup(p, &copy);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_scan;
                {
                  char *ctx = copy;
                  char *tok = NULL;
                  rc = next_delim_tok(&ctx, ';', &tok);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(copy);
                    goto cleanup_scan;
                  }
                  while (tok) {
                    /* Ensure not just whitespace */
                    char *chk = tok;
                    while (*chk && isspace((unsigned char)*chk))
                      chk++;
                    if (*chk) {
                      if (chk[0] == '/' && (chk[1] == '*' || chk[1] == '/')) {
                        /* Trailing comment after ';' on same line -> apply to
                         * most recently added field if any */
                        if (curr_sf->size > 0) {
                          rc = cdd_serde_parse_field_comment(
                              chk, &curr_sf->fields[curr_sf->size - 1]);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(copy);
                            goto cleanup_scan;
                          }
                        }
                      } else {
                        size_t prev_sz = curr_sf->size;
                        rc = parse_struct_member_line(tok, curr_sf);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(copy);
                          goto cleanup_scan;
                        }
                        if (curr_sf->size > prev_sz &&
                            pending_comment[0] != '\0') {
                          rc = cdd_serde_parse_field_comment(
                              pending_comment,
                              &curr_sf->fields[curr_sf->size - 1]);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(copy);
                            goto cleanup_scan;
                          }
                          pending_comment[0] = '\0';
                          pending_len = 0;
                        }
                      }
                    }
                    rc = next_delim_tok(&ctx, ';', &tok);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(copy);
                      goto cleanup_scan;
                    }
                  }
                  C_CDD_FREE(copy);
                }
              }
            }
          }
        }

        if (close_brace) {
          pending_comment[0] = '\0';
          pending_len = 0;
          in_union_sub = 0;
          if (is_typedef) {
            const char *ap = close_brace + 1;
            size_t alen = 0;
            while (isspace((unsigned char)*ap))
              ap++;
            while (isalnum((unsigned char)ap[alen]) || ap[alen] == '_')
              alen++;
            if (alen >= sizeof(current_name))
              alen = sizeof(current_name) - 1;
            if (alen > 0) {
              memcpy(current_name, ap, alen);
              current_name[alen] = '\0';
            }
            is_typedef = 0;
          }
          /* Definition Ended */
          if (current_name[0] != '\0') {
            if (state == ST_ENUM) {
              rc = add_type_def(out, KIND_ENUM, current_name, curr_em);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_scan;
              curr_em = NULL;
            } else {
              rc = c2s_collapse_arrays(curr_sf);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_scan;
              {
                size_t fi;
                for (fi = 0; fi < curr_sf->size; ++fi) {
                  struct StructField *fld = &curr_sf->fields[fi];
                  if (strchr(fld->c_type, '*') != NULL &&
                      strcmp(fld->type, "array") != 0 &&
                      strcmp(fld->type, "object") != 0 &&
                      !(strstr(fld->c_type, "char") != NULL &&
                        strstr(fld->c_type, "int") == NULL)) {
                    fld->is_nullable_ptr = 1;
                  }
                }
              }
              rc = add_type_def(out, KIND_STRUCT, current_name, curr_sf);
              if (rc != CDD_C_SUCCESS)
                goto cleanup_scan;
              curr_sf = NULL;
            }
          } else {
            if (curr_em) {
              rc = CDD_C_FIRST_ERR(rc, enum_members_free(curr_em));
              C_CDD_FREE(curr_em);
              curr_em = NULL;
            }
            if (curr_sf) {
              rc = CDD_C_FIRST_ERR(rc, struct_fields_free(curr_sf));
              C_CDD_FREE(curr_sf);
              curr_sf = NULL;
            }
          }
          state = ST_NONE;
          p = close_brace + 1; /* Continue processing after } */
        } else {
          /* No closing brace, consumed rest of line as member */
          break;
        }
      }
    }
  }

cleanup_scan: {
  cdd_c_error_t f1 = CDD_C_SUCCESS;
  cdd_c_error_t f2 = CDD_C_SUCCESS;
  cdd_c_error_t f3 = CDD_C_SUCCESS;
  if (curr_em) {
    f1 = enum_members_free(curr_em);
    C_CDD_FREE(curr_em);
  }
  if (curr_sf) {
    f2 = struct_fields_free(curr_sf);
    C_CDD_FREE(curr_sf);
  }
  if (rc != CDD_C_SUCCESS) {
    f3 = type_def_list_free(out);
  }
  fclose(fp);
  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, cdd_c_keep_err(f2, f3)));
}
}

/* --- Function Signature Logic --- */

/*
 * @brief Initializes a list of extracted C function signatures.
 *
 * @param[out] list Pointer to the FuncSigList structure to initialize.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
cdd_c_error_t func_sig_list_init(struct FuncSigList *list) {
  if (!list)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  list->size = 0;
  list->capacity = 0;
  list->items = NULL;
  return CDD_C_SUCCESS;
}

/*
 * @brief Releases memory held by a C function signature list.
 *
 * @param[in,out] list Pointer to the FuncSigList structure to free.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t func_sig_list_free(struct FuncSigList *list) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!list)
    return CDD_C_SUCCESS;
  if (list->items) {
    for (i = 0; i < list->size; ++i) {
      C_CDD_FREE(list->items[i].name);
      C_CDD_FREE(list->items[i].sig);
      if (list->items[i].doc)
        C_CDD_FREE(list->items[i].doc);
      if (list->items[i].params)
        C_CDD_FREE(list->items[i].params);
      if (list->items[i].sql_query) {
        rc = CDD_C_FIRST_ERR(rc,
                             cdd_sql_query_attr_free(list->items[i].sql_query));
        C_CDD_FREE(list->items[i].sql_query);
      }
    }
    C_CDD_FREE(list->items);
    list->items = NULL;
  }
  list->size = 0;
  list->capacity = 0;
  return rc;
}

/**
 * @brief Extracts span text.
 *
 * @param[in] tokens Token list containing the span.
 * @param[in] start Inclusive start token index.
 * @param[in] end Exclusive end token index.
 * @param[out] _out_val Pointer to receive the allocated concatenated text.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static cdd_c_error_t extract_span_text(const struct TokenList *tokens,
                                       size_t start, size_t end,
                                       char **_out_val) {
  size_t total_len = 0;
  size_t i;
  char *buf, *p;

  for (i = start; i < end; i++)
    total_len += tokens->tokens[i].length;

  buf = (char *)C_CDD_MALLOC(total_len + 1);
  if (!buf) {
    *_out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }

  p = buf;
  for (i = start; i < end; i++) {
    memcpy(p, tokens->tokens[i].start, tokens->tokens[i].length);
    p += tokens->tokens[i].length;
  }
  *p = '\0';
  *_out_val = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Copies a token span into a fixed-size buffer with leading/trailing
 * whitespace trimmed.
 *
 * @param[in] tokens Token list containing the span.
 * @param[in] start Inclusive start token index.
 * @param[in] end Exclusive end token index.
 * @param[out] dst Destination fixed-size buffer.
 * @param[in] dst_sz Capacity of `dst`.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t copy_token_span_trimmed(const struct TokenList *tokens,
                                             size_t start, size_t end,
                                             char *dst, size_t dst_sz) {
  size_t pos = 0;
  size_t i;
  dst[0] = '\0';
  while (tokens->tokens[start].kind == TOKEN_WHITESPACE) {
    start++;
  }
  while (tokens->tokens[end - 1].kind == TOKEN_WHITESPACE) {
    end--;
  }
  for (i = start; i < end; ++i) {
    size_t k;
    for (k = 0; k < tokens->tokens[i].length && pos + 1 < dst_sz; ++k) {
      dst[pos++] = (char)tokens->tokens[i].start[k];
    }
  }
  dst[pos] = '\0';
  return c_cdd_str_trim_trailing_whitespace(dst);
}

/*
 * @brief Extracts C function signatures and docstrings from a source file.
 *
 * @param[in] source_code Null-terminated C source code string.
 * @param[in,out] out Target FuncSigList to populate with extracted function
 * signatures.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t c_inspector_extract_signatures(const char *source_code,
                                             struct FuncSigList *out) {
  struct TokenList *tl = NULL;
  struct CstNodeList cst = {0};
  cdd_c_error_t rc;
  size_t i;

  if (!source_code || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = tokenize(az_span_create_from_str(source_code), &tl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_tokens(tl, &cst);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, token_list_free(tl));
  }

  for (i = 0; i < cst.size; ++i) {
    if (cst.nodes[i].kind == CST_NODE_FUNCTION) {
      size_t start_idx = cst.nodes[i].start_token;
      size_t sig_end_idx = start_idx;
      size_t name_idx = 0;
      size_t lparen_idx = 0;
      int found_name = 0;
      int is_variadic = 0;

      {
        size_t k = start_idx;
        for (;;) {
          if (tl->tokens[k].kind == TOKEN_LBRACE) {
            sig_end_idx = k;
            break;
          }
          if (tl->tokens[k].kind == TOKEN_ELLIPSIS) {
            is_variadic = 1;
          }
          if (tl->tokens[k].kind == TOKEN_LPAREN && !found_name) {
            size_t n = k;
            lparen_idx = k;
            do {
              n--;
            } while (n > start_idx && tl->tokens[n].kind == TOKEN_WHITESPACE);

            if (tl->tokens[n].kind == TOKEN_IDENTIFIER) {
              name_idx = n;
              found_name = 1;
            }
          }
          k++;
        }
      }

      if (found_name) {
        size_t comment_idx = start_idx;
        int found_comment = 0;
        while (comment_idx > 0) {
          comment_idx--;
          if (tl->tokens[comment_idx].kind == TOKEN_COMMENT) {
            found_comment = 1;
            break;
          } else if (tl->tokens[comment_idx].kind != TOKEN_WHITESPACE) {
            break;
          }
        }

        if (out->size >= out->capacity) {
          size_t c = (out->capacity == 0) ? 8 : out->capacity * 2;
          struct FuncSignature *new_items =
              (struct FuncSignature *)C_CDD_REALLOC(
                  out->items, c * sizeof(struct FuncSignature));
          if (!new_items) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup;
          }
          out->items = new_items;
          out->capacity = c;
        }

        memset(&out->items[out->size], 0, sizeof(struct FuncSignature));
        rc = extract_span_text(tl, name_idx, name_idx + 1,
                               &out->items[out->size].name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = extract_span_text(tl, start_idx, sig_end_idx,
                               &out->items[out->size].sig);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out->items[out->size].name);
          goto cleanup;
        }
        if (found_comment) {
          rc = extract_span_text(tl, comment_idx, comment_idx + 1,
                                 &out->items[out->size].doc);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(out->items[out->size].name);
            C_CDD_FREE(out->items[out->size].sig);
            goto cleanup;
          }
          rc = cdd_serde_parse_sql_func_attr(out->items[out->size].doc,
                                             &out->items[out->size]);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(out->items[out->size].name);
            C_CDD_FREE(out->items[out->size].sig);
            C_CDD_FREE(out->items[out->size].doc);
            if (out->items[out->size].sql_query) {
              rc = CDD_C_FIRST_ERR(
                  rc, cdd_sql_query_attr_free(out->items[out->size].sql_query));
              C_CDD_FREE(out->items[out->size].sql_query);
              out->items[out->size].sql_query = NULL;
            }
            goto cleanup;
          }
        }
        out->items[out->size].is_variadic = is_variadic;
        rc = copy_token_span_trimmed(tl, start_idx, name_idx,
                                     out->items[out->size].return_type,
                                     sizeof(out->items[out->size].return_type));
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out->items[out->size].name);
          C_CDD_FREE(out->items[out->size].sig);
          C_CDD_FREE(out->items[out->size].doc);
          if (out->items[out->size].sql_query) {
            rc = CDD_C_FIRST_ERR(
                rc, cdd_sql_query_attr_free(out->items[out->size].sql_query));
            C_CDD_FREE(out->items[out->size].sql_query);
            out->items[out->size].sql_query = NULL;
          }
          goto cleanup;
        }
        {
          size_t p_start = lparen_idx + 1;
          int depth = 1;
          size_t cur = lparen_idx + 1;
          while (depth > 0) {
            enum TokenKind tk = tl->tokens[cur].kind;
            if (tk == TOKEN_LPAREN) {
              depth++;
            } else if (tk == TOKEN_RPAREN) {
              depth--;
            }
            if ((depth == 1 && tk == TOKEN_COMMA) || depth == 0) {
              size_t p_end = cur;
              size_t last_id = p_end;
              size_t scan_p;
              for (scan_p = p_start; scan_p < p_end; ++scan_p) {
                if (tl->tokens[scan_p].kind == TOKEN_IDENTIFIER)
                  last_id = scan_p;
              }
              if (last_id < p_end) {
                size_t pidx = out->items[out->size].n_params;
                if (pidx >= out->items[out->size].params_capacity) {
                  size_t pcap = (out->items[out->size].params_capacity == 0)
                                    ? 8
                                    : out->items[out->size].params_capacity * 2;
                  struct FuncParamReflection *new_params =
                      (struct FuncParamReflection *)C_CDD_REALLOC(
                          out->items[out->size].params,
                          pcap * sizeof(struct FuncParamReflection));
                  if (!new_params) {
                    C_CDD_FREE(out->items[out->size].name);
                    C_CDD_FREE(out->items[out->size].sig);
                    if (out->items[out->size].doc)
                      C_CDD_FREE(out->items[out->size].doc);
                    if (out->items[out->size].params)
                      C_CDD_FREE(out->items[out->size].params);
                    rc = CDD_C_ERROR_MEMORY;
                    goto cleanup;
                  }
                  out->items[out->size].params = new_params;
                  out->items[out->size].params_capacity = pcap;
                }
                memset(&out->items[out->size].params[pidx], 0,
                       sizeof(struct FuncParamReflection));
                rc = copy_token_span_trimmed(
                    tl, p_start, last_id,
                    out->items[out->size].params[pidx].type,
                    sizeof(out->items[out->size].params[pidx].type));
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(out->items[out->size].name);
                  C_CDD_FREE(out->items[out->size].sig);
                  C_CDD_FREE(out->items[out->size].doc);
                  C_CDD_FREE(out->items[out->size].params);
                  goto cleanup;
                }
                rc = copy_token_span_trimmed(
                    tl, last_id, last_id + 1,
                    out->items[out->size].params[pidx].name,
                    sizeof(out->items[out->size].params[pidx].name));
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(out->items[out->size].name);
                  C_CDD_FREE(out->items[out->size].sig);
                  C_CDD_FREE(out->items[out->size].doc);
                  C_CDD_FREE(out->items[out->size].params);
                  goto cleanup;
                }
                out->items[out->size].n_params++;
              }
              p_start = cur + 1;
            }
            cur++;
          }
        }
        out->size++;
      }
    }
  }

cleanup: {
  if (rc != CDD_C_SUCCESS) {
    rc = CDD_C_FIRST_ERR(rc, func_sig_list_free(out));
  }
  return cdd_c_keep_err(
      rc, cdd_c_keep_err(cst_node_list_free(&cst), token_list_free(tl)));
}
}

/**
 * @brief Releases partially populated fields of an uncommitted `FuncSignature`
 * slot during error recovery.
 *
 * @param[in,out] sig Signature slot to release.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t cleanup_partial_func_sig(struct FuncSignature *sig) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  C_CDD_FREE(sig->name);
  if (sig->sig)
    C_CDD_FREE(sig->sig);
  if (sig->doc)
    C_CDD_FREE(sig->doc);
  if (sig->params)
    C_CDD_FREE(sig->params);
  if (sig->sql_query) {
    rc = cdd_sql_query_attr_free(sig->sql_query);
    C_CDD_FREE(sig->sql_query);
  }
  memset(sig, 0, sizeof(*sig));
  return rc;
}

/**
 * @brief Checks whether a whitespace token contains an unescaped newline that
 * terminates a preprocessor directive.
 *
 * @param[in] tl Token list.
 * @param[in] idx Index of a `TOKEN_WHITESPACE` token in `tl`.
 * @param[out] out_has_nl Set to 1 if an unescaped `\n` is present, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t token_has_unescaped_newline(const struct TokenList *tl,
                                                 size_t idx, int *out_has_nl) {
  const struct Token *tok = &tl->tokens[idx];
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_nl = 0;
  for (k = 0; k < tok->length; ++k) {
    if (tok->start[k] == '\n') {
      if ((k > 0 && tok->start[k - 1] == '\\') ||
          (k > 1 && tok->start[k - 1] == '\r' && tok->start[k - 2] == '\\')) {
        continue;
      }
      *out_has_nl = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extract all function prototypes and function definitions from a header
 * or source string, including preceding docstrings and `@cdd sql_query(...)`.
 */
cdd_c_error_t c_inspector_extract_prototypes(const char *source_code,
                                             struct FuncSigList *out) {
  struct TokenList *tl = NULL;
  cdd_c_error_t rc;
  size_t idx = 0;

  if (!source_code || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = tokenize(az_span_create_from_str(source_code), &tl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (idx < tl->size) {
    enum TokenKind tk = tl->tokens[idx].kind;
    if (tk == TOKEN_WHITESPACE || tk == TOKEN_COMMENT ||
        tk == TOKEN_SEMICOLON || tk == TOKEN_RBRACE) {
      idx++;
      continue;
    }
    if (tk == TOKEN_HASH) {
      idx++;
      while (idx < tl->size) {
        if (tl->tokens[idx].kind == TOKEN_WHITESPACE) {
          int has_nl = 0;
          rc = token_has_unescaped_newline(tl, idx, &has_nl);
          if (rc != CDD_C_SUCCESS)
            goto proto_cleanup;
          if (has_nl) {
            idx++;
            break;
          }
        }
        idx++;
      }
      continue;
    }
    /* Step into `extern "C" {` linkage specification blocks instead of skipping
     * their body */
    if (tl->tokens[idx].length == 6 &&
        memcmp(tl->tokens[idx].start, "extern", 6) == 0) {
      size_t ep = idx + 1;
      while (ep < tl->size && tl->tokens[ep].kind == TOKEN_WHITESPACE) {
        ep++;
      }
      if (ep < tl->size && tl->tokens[ep].length >= 3 &&
          tl->tokens[ep].start[0] == '"') {
        ep++;
        while (ep < tl->size && tl->tokens[ep].kind == TOKEN_WHITESPACE) {
          ep++;
        }
        if (ep < tl->size && tl->tokens[ep].kind == TOKEN_LBRACE) {
          idx = ep + 1;
          continue;
        }
      }
    }
    if (tk == TOKEN_KEYWORD_TYPEDEF || tk == TOKEN_KEYWORD_STRUCT ||
        tk == TOKEN_KEYWORD_ENUM || tk == TOKEN_KEYWORD_UNION) {
      /* Check if this is a struct/enum/union/typedef block vs struct return */
      int is_type_decl = (tk == TOKEN_KEYWORD_TYPEDEF) ? 1 : 0;
      if (!is_type_decl) {
        size_t probe = idx + 1;
        while (probe < tl->size && tl->tokens[probe].kind == TOKEN_WHITESPACE)
          probe++;
        if (probe < tl->size && tl->tokens[probe].kind == TOKEN_IDENTIFIER)
          probe++;
        while (probe < tl->size && tl->tokens[probe].kind == TOKEN_WHITESPACE)
          probe++;
        if (probe < tl->size && (tl->tokens[probe].kind == TOKEN_LBRACE ||
                                 tl->tokens[probe].kind == TOKEN_SEMICOLON)) {
          is_type_decl = 1;
        }
      }
      if (is_type_decl) {
        int bdepth = 0;
        while (idx < tl->size) {
          if (tl->tokens[idx].kind == TOKEN_LBRACE) {
            bdepth++;
          } else if (tl->tokens[idx].kind == TOKEN_RBRACE) {
            if (bdepth > 0)
              bdepth--;
          } else if (bdepth == 0 && tl->tokens[idx].kind == TOKEN_SEMICOLON) {
            idx++;
            break;
          }
          idx++;
        }
        continue;
      }
    }

    /* Scan top-level statement up to `;` or `{` */
    {
      size_t stmt_start = idx;
      size_t stmt_end = idx;
      size_t lparen_idx = 0;
      size_t rparen_idx = 0;
      int saw_lparen = 0;
      int pdepth = 0;
      int is_variadic = 0;

      while (stmt_end < tl->size) {
        enum TokenKind sk = tl->tokens[stmt_end].kind;
        if (sk == TOKEN_LPAREN) {
          if (!saw_lparen) {
            lparen_idx = stmt_end;
            saw_lparen = 1;
          }
          pdepth++;
        } else if (sk == TOKEN_RPAREN) {
          if (pdepth > 0) {
            pdepth--;
            if (pdepth == 0 && rparen_idx == 0) {
              rparen_idx = stmt_end;
            }
          }
        } else if (sk == TOKEN_ELLIPSIS) {
          is_variadic = 1;
        } else if (pdepth == 0 &&
                   (sk == TOKEN_SEMICOLON || sk == TOKEN_LBRACE)) {
          break;
        }
        stmt_end++;
      }

      if (saw_lparen && rparen_idx > lparen_idx && lparen_idx > stmt_start) {
        size_t name_idx = lparen_idx;
        int found_name = 0;
        do {
          name_idx--;
        } while (name_idx > stmt_start &&
                 (tl->tokens[name_idx].kind == TOKEN_WHITESPACE ||
                  tl->tokens[name_idx].kind == TOKEN_COMMENT));
        if (name_idx > stmt_start &&
            tl->tokens[name_idx].kind == TOKEN_IDENTIFIER) {
          found_name = 1;
        }
        if (found_name) {
          size_t comment_start = stmt_start;
          size_t comment_end = stmt_start;
          int found_comment = 0;
          struct FuncSignature *slot;

          while (comment_start > 0) {
            enum TokenKind prev_k = tl->tokens[comment_start - 1].kind;
            if (prev_k == TOKEN_COMMENT) {
              if (!found_comment) {
                comment_end = comment_start;
                found_comment = 1;
              }
              comment_start--;
            } else if (prev_k == TOKEN_WHITESPACE) {
              comment_start--;
            } else {
              break;
            }
          }
          if (found_comment) {
            while (tl->tokens[comment_start].kind == TOKEN_WHITESPACE) {
              comment_start++;
            }
          }

          if (out->size >= out->capacity) {
            size_t c = (out->capacity == 0) ? 8U : (out->capacity * 2U);
            struct FuncSignature *new_items =
                (struct FuncSignature *)C_CDD_REALLOC(
                    out->items, c * sizeof(struct FuncSignature));
            if (!new_items) {
              rc = CDD_C_ERROR_MEMORY;
              goto proto_cleanup;
            }
            out->items = new_items;
            out->capacity = c;
          }

          slot = &out->items[out->size];
          memset(slot, 0, sizeof(*slot));
          rc = extract_span_text(tl, name_idx, name_idx + 1, &slot->name);
          if (rc != CDD_C_SUCCESS)
            goto proto_cleanup;
          rc = extract_span_text(tl, stmt_start, stmt_end, &slot->sig);
          if (rc != CDD_C_SUCCESS) {
            rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
            goto proto_cleanup;
          }
          if (found_comment) {
            rc = extract_span_text(tl, comment_start, comment_end, &slot->doc);
            if (rc != CDD_C_SUCCESS) {
              rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
              goto proto_cleanup;
            }
            rc = cdd_serde_parse_sql_func_attr(slot->doc, slot);
            if (rc != CDD_C_SUCCESS) {
              rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
              goto proto_cleanup;
            }
          }
          slot->is_variadic = is_variadic;
          rc = copy_token_span_trimmed(tl, stmt_start, name_idx,
                                       slot->return_type,
                                       sizeof(slot->return_type));
          if (rc != CDD_C_SUCCESS) {
            rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
            goto proto_cleanup;
          }
          {
            size_t p_start = lparen_idx + 1;
            int depth = 1;
            size_t cur = lparen_idx + 1;
            while (depth > 0 && cur <= rparen_idx) {
              enum TokenKind ptk = tl->tokens[cur].kind;
              if (ptk == TOKEN_LPAREN) {
                depth++;
              } else if (ptk == TOKEN_RPAREN) {
                depth--;
              }
              if ((depth == 1 && ptk == TOKEN_COMMA) || depth == 0) {
                size_t p_end = cur;
                size_t last_id = p_end;
                size_t scan_p;
                for (scan_p = p_start; scan_p < p_end; ++scan_p) {
                  if (tl->tokens[scan_p].kind == TOKEN_IDENTIFIER)
                    last_id = scan_p;
                }
                if (last_id < p_end) {
                  size_t pidx = slot->n_params;
                  if (pidx >= slot->params_capacity) {
                    size_t pcap = (slot->params_capacity == 0)
                                      ? 8U
                                      : (slot->params_capacity * 2U);
                    struct FuncParamReflection *new_params =
                        (struct FuncParamReflection *)C_CDD_REALLOC(
                            slot->params,
                            pcap * sizeof(struct FuncParamReflection));
                    if (!new_params) {
                      rc = CDD_C_FIRST_ERR(CDD_C_ERROR_MEMORY,
                                           cleanup_partial_func_sig(slot));
                      goto proto_cleanup;
                    }
                    slot->params = new_params;
                    slot->params_capacity = pcap;
                  }
                  memset(&slot->params[pidx], 0,
                         sizeof(struct FuncParamReflection));
                  rc = copy_token_span_trimmed(tl, p_start, last_id,
                                               slot->params[pidx].type,
                                               sizeof(slot->params[pidx].type));
                  if (rc != CDD_C_SUCCESS) {
                    rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
                    goto proto_cleanup;
                  }
                  rc = copy_token_span_trimmed(tl, last_id, last_id + 1,
                                               slot->params[pidx].name,
                                               sizeof(slot->params[pidx].name));
                  if (rc != CDD_C_SUCCESS) {
                    rc = CDD_C_FIRST_ERR(rc, cleanup_partial_func_sig(slot));
                    goto proto_cleanup;
                  }
                  slot->n_params++;
                }
                p_start = cur + 1;
              }
              cur++;
            }
          }
          out->size++;
        }
      }

      /* Advance past `;` or `{ ... }` */
      idx = stmt_end;
      if (idx < tl->size && tl->tokens[idx].kind == TOKEN_SEMICOLON) {
        idx++;
      } else if (idx < tl->size) {
        int bdepth = 0;
        while (idx < tl->size) {
          if (tl->tokens[idx].kind == TOKEN_LBRACE) {
            bdepth++;
          } else if (tl->tokens[idx].kind == TOKEN_RBRACE) {
            bdepth--;
            if (bdepth == 0) {
              idx++;
              break;
            }
          }
          idx++;
        }
      } else {
        idx++;
      }
    }
  }

proto_cleanup:
  if (rc != CDD_C_SUCCESS) {
    rc = CDD_C_FIRST_ERR(rc, func_sig_list_free(out));
  }
  return cdd_c_keep_err(rc, token_list_free(tl));
}
