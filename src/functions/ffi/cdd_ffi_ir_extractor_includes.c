/**
 * @file cdd_ffi_ir_extractor_includes.c
 * @brief Recursive `#include` header graph resolution, directory header
 * scanning, and raw C header export discovery helpers for the FFI IR.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_ir_extractor_internal.h"
#include "../../functions/parse/fs.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/*
 * @brief Scans raw header text to extract `typedef Ret (*Name)(Args);`
 * function-pointer typedefs, struct callback field signatures, and packed
 * struct attributes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] content Raw C/C++ header content.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_func_ptr_typedefs_and_packed(
    cdd_ffi_ir_t *ir, const char *content) {
  int global_pack_1;
  const char *p;
  size_t k;

  global_pack_1 = (strstr(content, "#pragma pack(1)") != NULL ||
                   strstr(content, "#pragma pack(push,") != NULL)
                      ? 1
                      : 0;

  if (global_pack_1) {
    for (k = 0; k < ir->nodes_count; k++) {
      if (ir->nodes[k].kind == CDD_FFI_NODE_STRUCT ||
          ir->nodes[k].kind == CDD_FFI_NODE_UNION) {
        ir->nodes[k].is_packed = 1;
      }
    }
  }

  for (k = 0; k < ir->nodes_count; k++) {
    if ((ir->nodes[k].kind == CDD_FFI_NODE_STRUCT ||
         ir->nodes[k].kind == CDD_FFI_NODE_UNION) &&
        ir->nodes[k].name) {
      char pattern[256];
      const char *search_p;
      const char *cand;
      const char *found;
      size_t pat_len;
#if defined(_MSC_VER)
      sprintf_s(pattern, sizeof(pattern), "struct %s", ir->nodes[k].name);
#else
      CDD_SNPRINTF(pattern, sizeof(pattern), "struct %s", ir->nodes[k].name);
#endif
      pat_len = strlen(pattern);
      search_p = content;
      found = NULL;
      while ((cand = strstr(search_p, pattern)) != NULL) {
        const char *after = cand + pat_len;
        const char *lb = strchr(after, '{');
        search_p = after;
        if (isalnum((unsigned char)*after) || *after == '_')
          continue;
        if (!lb)
          break;
        {
          size_t span_to_lb = (size_t)(lb - after);
          if (memchr(after, ';', span_to_lb) != NULL ||
              memchr(after, '*', span_to_lb) != NULL ||
              memchr(after, ',', span_to_lb) != NULL) {
            continue;
          }
          if (memchr(after, ')', span_to_lb) != NULL &&
              strstr(after, "__attribute__") == NULL) {
            continue;
          }
        }
        found = cand;
        break;
      }
      if (found) {
        const char *lbrace = strchr(found, '{');
        const char *rbrace = strchr(lbrace, '}');
        if (rbrace) {
          const char *semi = strchr(rbrace, ';');
          if (semi) {
            size_t span = (size_t)(semi - found);
            if (span < 4096) {
              const char *attr = strstr(found, "packed");
              if (attr && attr < semi) {
                ir->nodes[k].is_packed = 1;
              }
            }
          }
          {
            const char *stmt = lbrace + 1;
            while (stmt < rbrace) {
              const char *stmt_end = strchr(stmt, ';');
              if (!stmt_end || stmt_end > rbrace)
                break;
              if (memchr(stmt, '(', (size_t)(stmt_end - stmt))) {
                char decl_buf[512];
                size_t dlen = (size_t)(stmt_end - stmt);
                if (dlen < sizeof(decl_buf)) {
                  char *cb_name = NULL;
                  cdd_ffi_type_t cb_type;
                  cdd_c_error_t fp_rc;
                  memcpy(decl_buf, stmt, dlen);
                  decl_buf[dlen] = '\0';
                  fp_rc = cdd_ffi_ir_parse_c_func_ptr_decl(decl_buf, &cb_name,
                                                           &cb_type);
                  if (fp_rc == CDD_C_ERROR_MEMORY) {
                    C_CDD_FREE(cb_name);
                    return fp_rc;
                  }
                  if (fp_rc == CDD_C_SUCCESS && cb_name) {
                    size_t f_idx;
                    int matched = 0;
                    for (f_idx = 0; f_idx < ir->nodes[k].fields_count;
                         f_idx++) {
                      if (ir->nodes[k].fields[f_idx].name &&
                          strcmp(ir->nodes[k].fields[f_idx].name, cb_name) ==
                              0) {
                        if (ir->nodes[k].fields[f_idx].type.ref_name) {
                          C_CDD_FREE(ir->nodes[k].fields[f_idx].type.ref_name);
                        }
                        ir->nodes[k].fields[f_idx].type = cb_type;
                        C_CDD_FREE(cb_name);
                        matched = 1;
                        break;
                      }
                    }
                    if (!matched) {
                      cdd_ffi_field_t *nf = (cdd_ffi_field_t *)CDD_REALLOC(
                          ir->nodes[k].fields, (ir->nodes[k].fields_count + 1) *
                                                   sizeof(cdd_ffi_field_t));
                      if (!nf) {
                        C_CDD_FREE(cb_name);
                        return cdd_c_keep_err(
                            CDD_C_ERROR_MEMORY,
                            cdd_ffi_ir_parsed_func_ptr_type_free(&cb_type));
                      }
                      ir->nodes[k].fields = nf;
                      memset(&ir->nodes[k].fields[ir->nodes[k].fields_count], 0,
                             sizeof(cdd_ffi_field_t));
                      ir->nodes[k].fields[ir->nodes[k].fields_count].name =
                          cb_name;
                      ir->nodes[k].fields[ir->nodes[k].fields_count].type =
                          cb_type;
                      ir->nodes[k].fields_count++;
                    }
                  } else {
                    C_CDD_FREE(cb_name);
                    if (fp_rc == CDD_C_SUCCESS) {
                      fp_rc = cdd_ffi_ir_parsed_func_ptr_type_free(&cb_type);
                    }
                  }
                }
              }
              stmt = stmt_end + 1;
            }
          }
        }
      }
    }
  }

  p = content;
  while ((p = strstr(p, "typedef ")) != NULL) {
    if (p == content || memchr("\n\r \t;", (unsigned char)p[-1], 5) != NULL) {
      const char *semi = strchr(p + 8, ';');
      const char *brace = strchr(p + 8, '{');
      if (semi && (!brace || brace > semi)) {
        size_t dlen = (size_t)(semi - (p + 8));
        if (dlen < 512) {
          char decl_buf[512];
          char *td_name = NULL;
          cdd_ffi_type_t td_type;
          cdd_c_error_t fp_rc;
          memcpy(decl_buf, p + 8, dlen);
          decl_buf[dlen] = '\0';
          fp_rc =
              cdd_ffi_ir_parse_c_func_ptr_decl(decl_buf, &td_name, &td_type);
          if (fp_rc == CDD_C_ERROR_MEMORY) {
            C_CDD_FREE(td_name);
            return fp_rc;
          }
          if (fp_rc == CDD_C_SUCCESS && td_name) {
            int exists = 0;
            for (k = 0; k < ir->nodes_count; k++) {
              if (ir->nodes[k].name &&
                  strcmp(ir->nodes[k].name, td_name) == 0) {
                exists = 1;
                break;
              }
            }
            if (!exists) {
              cdd_ffi_ir_node_t *td_node = NULL;
              cdd_c_error_t add_rc =
                  ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, td_name, &td_node);
              if (add_rc != CDD_C_SUCCESS) {
                C_CDD_FREE(td_name);
                return cdd_c_keep_err(
                    add_rc, cdd_ffi_ir_parsed_func_ptr_type_free(&td_type));
              }
              C_CDD_FREE(td_name);
              td_node->return_or_base_type = td_type;
            } else {
              C_CDD_FREE(td_name);
              fp_rc = cdd_ffi_ir_parsed_func_ptr_type_free(&td_type);
            }
          } else {
            C_CDD_FREE(td_name);
            if (fp_rc == CDD_C_SUCCESS) {
              fp_rc = cdd_ffi_ir_parsed_func_ptr_type_free(&td_type);
            }
          }
        }
      }
    }
    p += 8;
  }

  /* Scan top-level C function prototypes/definitions containing callback
   * parameters (`(*name)(...)`) skipped by `c_inspector_extract_signatures` */
  {
    const char *line = content;
    int brace_depth = 0;
    while (*line != '\0') {
      const char *eol = strchr(line, '\n');
      size_t llen = eol ? (size_t)(eol - line) : strlen(line);
      if (brace_depth == 0 && llen > 0 && llen < 512) {
        const char *ls = line;
        size_t rem = llen;
        while (rem > 0 && memchr(" \t", (unsigned char)*ls, 2) != NULL) {
          ls++;
          rem--;
        }
        if (rem > 0 && memchr("#/*}", (unsigned char)*ls, 4) == NULL &&
            strncmp(ls, "typedef ", 8) != 0 && strncmp(ls, "struct ", 7) != 0 &&
            strncmp(ls, "union ", 6) != 0 && strncmp(ls, "enum ", 5) != 0 &&
            strncmp(ls, "class ", 6) != 0 && strncmp(ls, "template", 8) != 0 &&
            strstr(ls, "(*") != NULL) {
          const char *open_p = (const char *)memchr(ls, '(', rem);
          const char *close_p = NULL;
          if (open_p && open_p > ls) {
            size_t si;
            for (si = rem; si > 0; si--) {
              if (ls[si - 1] == ')') {
                close_p = ls + (si - 1);
                break;
              }
            }
          }
          if (open_p && close_p && close_p > open_p) {
            const char *id_e = open_p;
            const char *id_s;
            while (memchr(" \t", (unsigned char)id_e[-1], 2) != NULL)
              id_e--;
            id_s = id_e;
            while (id_s > ls &&
                   (isalnum((unsigned char)id_s[-1]) || id_s[-1] == '_'))
              id_s--;
            if (id_e > id_s && id_s > ls) {
              char fn_nm[128];
              size_t fn_len = (size_t)(id_e - id_s);
              if (fn_len < sizeof(fn_nm) &&
                  !(fn_len == 13 && strncmp(id_s, "__attribute__", 13) == 0)) {
                int already = 0;
                memcpy(fn_nm, id_s, fn_len);
                fn_nm[fn_len] = '\0';
                for (k = 0; k < ir->nodes_count; k++) {
                  if (ir->nodes[k].name &&
                      strcmp(ir->nodes[k].name, fn_nm) == 0) {
                    already = 1;
                    break;
                  }
                }
                if (!already) {
                  cdd_ffi_ir_node_t *fn_node = NULL;
                  cdd_c_error_t add_rc =
                      ir_add_node(ir, CDD_FFI_NODE_FUNCTION, fn_nm, &fn_node);
                  if (add_rc != CDD_C_SUCCESS)
                    return add_rc;
                  add_rc = cdd_ffi_ir_parse_c_simple_type_str(
                      ls, (size_t)(id_s - ls), &fn_node->return_or_base_type);
                  if (add_rc != CDD_C_SUCCESS)
                    return add_rc;
                  {
                    char p_buf[512];
                    size_t p_len = (size_t)(close_p - (open_p + 1));
                    char *cb_nm = NULL;
                    cdd_ffi_type_t cb_t;
                    cdd_c_error_t fp_rc;
                    memcpy(p_buf, open_p + 1, p_len);
                    p_buf[p_len] = '\0';
                    fp_rc =
                        cdd_ffi_ir_parse_c_func_ptr_decl(p_buf, &cb_nm, &cb_t);
                    if (fp_rc == CDD_C_ERROR_MEMORY) {
                      C_CDD_FREE(cb_nm);
                      return fp_rc;
                    }
                    if (fp_rc == CDD_C_SUCCESS) {
                      fn_node->fields = (cdd_ffi_field_t *)CDD_CALLOC(
                          1, sizeof(cdd_ffi_field_t));
                      if (!fn_node->fields) {
                        C_CDD_FREE(cb_nm);
                        return cdd_c_keep_err(
                            CDD_C_ERROR_MEMORY,
                            cdd_ffi_ir_parsed_func_ptr_type_free(&cb_t));
                      }
                      fn_node->fields[0].name =
                          cb_nm ? cb_nm : CDD_STRDUP("cb");
                      if (!fn_node->fields[0].name) {
                        C_CDD_FREE(fn_node->fields);
                        fn_node->fields = NULL;
                        return cdd_c_keep_err(
                            CDD_C_ERROR_MEMORY,
                            cdd_ffi_ir_parsed_func_ptr_type_free(&cb_t));
                      }
                      fn_node->fields[0].type = cb_t;
                      fn_node->fields_count = 1;
                    } else {
                      C_CDD_FREE(cb_nm);
                    }
                  }
                }
              }
            }
          }
        }
      }
      {
        size_t bi;
        for (bi = 0; bi < llen; bi++) {
          if (line[bi] == '{')
            brace_depth++;
          else if (line[bi] == '}' && brace_depth > 0)
            brace_depth--;
        }
      }
      if (!eol)
        break;
      line = eol + 1;
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Produces a byte-offset-preserving copy of `src` with C/C++ comments
 * and `#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION` sections blanked to spaces.
 *
 * @param[in] src Raw C/C++ header source text.
 * @param[out] out_clean Newly allocated cleaned buffer (`strlen ==
 * strlen(src)`).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_make_clean_code_view(const char *src,
                                                         char **out_clean) {
  size_t len = strlen(src);
  char *buf;
  size_t i = 0;
  int in_str = 0;
  int in_chr = 0;

  buf = (char *)CDD_MALLOC(len + 1);
  if (!buf) {
    *out_clean = NULL;
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(buf, src, len + 1);

  while (i < len) {
    if (!in_str && !in_chr && buf[i] == '/' && buf[i + 1] == '*') {
      buf[i++] = ' ';
      buf[i++] = ' ';
      while (i < len && !(buf[i] == '*' && buf[i + 1] == '/')) {
        if (buf[i] != '\n')
          buf[i] = ' ';
        i++;
      }
      if (i < len) {
        buf[i++] = ' ';
        buf[i++] = ' ';
      }
      continue;
    }
    if (!in_str && !in_chr && buf[i] == '/' && buf[i + 1] == '/') {
      while (i < len && buf[i] != '\n') {
        buf[i++] = ' ';
      }
      continue;
    }
    if (!in_chr && buf[i] == '"' && (i == 0 || buf[i - 1] != '\\')) {
      in_str = !in_str;
    } else if (!in_str && buf[i] == '\'' && (i == 0 || buf[i - 1] != '\\')) {
      in_chr = !in_chr;
    }
    i++;
  }

  /* Blank single-header amalgamation #ifdef C_ABSTRACT_HTTP_IMPLEMENTATION */
  {
    char *impl = strstr(buf, "#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION");
    if (impl) {
      char *end_impl = strstr(impl, "#endif");
      size_t k;
      size_t span = end_impl ? (size_t)(end_impl - impl) : strlen(impl);
      for (k = 0; k < span; k++) {
        if (impl[k] != '\n')
          impl[k] = ' ';
      }
    }
  }

  *out_clean = buf;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `name` is a standard C / `<stdint.h>` / `<stddef.h>` builtin
 * typedef that should not be re-emitted as a user typedef node.
 *
 * @param[in] name Candidate typedef alias name.
 * @param[out] out_is_builtin Receives 1 if builtin, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_is_builtin_c_typedef_name(const char *name, int *out_is_builtin) {
  static const char *const k_builtins[] = {
      "int8_t",    "uint8_t",  "int16_t", "uint16_t", "int32_t",   "uint32_t",
      "int64_t",   "uint64_t", "size_t",  "ssize_t",  "ptrdiff_t", "intptr_t",
      "uintptr_t", "bool",     "_Bool",   "wchar_t",  "va_list",   "FILE"};
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_builtin = 0;
  for (i = 0; i < sizeof(k_builtins) / sizeof(k_builtins[0]); i++) {
    if (strcmp(name, k_builtins[i]) == 0) {
      *out_is_builtin = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Seeds standard POSIX/ISO `<errno.h>` integer constants into `pp_ctx`
 * when not already defined in the header, enabling deterministic enum constant
 * evaluation (e.g. `EACCES`, `EINVAL`, `ENOMEM`).
 *
 * @param[in,out] pp_ctx Preprocessor context to seed.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_seed_errno_fallbacks(struct PreprocessorContext *pp_ctx) {
  static const char *const k_err_names[] = {
      "EPERM",   "ENOENT",       "EIO",          "ENOMEM",    "EACCES",
      "EEXIST",  "EINVAL",       "ENOSYS",       "ELOOP",     "EMSGSIZE",
      "ENOTSUP", "ECONNREFUSED", "EHOSTUNREACH", "ECANCELED", "ETIMEDOUT"};
  static const char *const k_err_vals[] = {"1",  "2",   "5",   "12",  "13",
                                           "17", "22",  "38",  "40",  "90",
                                           "95", "111", "113", "125", "110"};
  size_t i;
  size_t m;

  for (i = 0; i < sizeof(k_err_names) / sizeof(k_err_names[0]); i++) {
    int exists = 0;
    for (m = 0; m < pp_ctx->macro_count; m++) {
      if (strcmp(pp_ctx->macros[m].name, k_err_names[i]) == 0) {
        exists = 1;
        break;
      }
    }
    if (!exists) {
      cdd_c_error_t rc = pp_add_macro(pp_ctx, k_err_names[i], k_err_vals[i]);
      if (rc == CDD_C_ERROR_MEMORY)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts a preceding Doxygen or C block comment immediately before
 * `decl_offset` in `raw_content`.
 *
 * @param[in] raw_content Original unstripped C header text.
 * @param[in] decl_offset Byte offset of declaration start in `raw_content`.
 * @param[out] out_doc Receives newly allocated docstring or NULL if none.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_preceding_doc(
    const char *raw_content, size_t decl_offset, char **out_doc) {
  size_t pos = decl_offset;
  *out_doc = NULL;

  while (pos > 0 &&
         memchr(" \t\r\n", (unsigned char)raw_content[pos - 1], 4) != NULL) {
    pos--;
  }
  if (pos >= 4 && raw_content[pos - 2] == '*' && raw_content[pos - 1] == '/') {
    size_t c_end = pos;
    size_t c_start = pos - 2;
    while (c_start > 0 &&
           (raw_content[c_start - 1] != '/' || raw_content[c_start] != '*')) {
      c_start--;
    }
    if (c_start > 0) {
      size_t clen;
      char *doc;
      c_start--;
      clen = c_end - c_start;
      doc = (char *)CDD_CALLOC(clen + 1, 1);
      if (!doc)
        return CDD_C_ERROR_MEMORY;
      memcpy(doc, raw_content + c_start, clen);
      *out_doc = doc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Infers parameter `[in]` / `[out]` / `[in,out]` intent from `doc` and
 * SAL annotations in `param_slice`.
 *
 * @param[in] doc Optional function Doxygen comment string.
 * @param[in] param_slice Raw parameter declaration text.
 * @param[in,out] fld Parameter field to annotate.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_apply_param_intent(const char *doc,
                                                       const char *param_slice,
                                                       cdd_ffi_field_t *fld) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (doc && fld->name) {
    char s_out[128];
    char s_in[128];
    char s_inout[128];
#if defined(_MSC_VER)
    sprintf_s(s_out, sizeof(s_out), "@param[out] %.100s", fld->name);
    sprintf_s(s_in, sizeof(s_in), "@param[in] %.100s", fld->name);
    sprintf_s(s_inout, sizeof(s_inout), "@param[in,out] %.100s", fld->name);
#else
    CDD_SNPRINTF(s_out, sizeof(s_out), "@param[out] %.100s", fld->name);
    CDD_SNPRINTF(s_in, sizeof(s_in), "@param[in] %.100s", fld->name);
    CDD_SNPRINTF(s_inout, sizeof(s_inout), "@param[in,out] %.100s", fld->name);
#endif
    if (strstr(doc, s_inout)) {
      fld->intent = CDD_FFI_INTENT_INOUT;
    } else if (strstr(doc, s_out)) {
      fld->intent = CDD_FFI_INTENT_OUT;
    } else if (strstr(doc, s_in)) {
      fld->intent = CDD_FFI_INTENT_IN;
    }
  }
  if (strstr(param_slice, "_Out_"))
    fld->intent = CDD_FFI_INTENT_OUT;
  if (strstr(param_slice, "_Inout_"))
    fld->intent = CDD_FFI_INTENT_INOUT;
  if (strstr(param_slice, "_In_"))
    fld->intent = CDD_FFI_INTENT_IN;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a path has been visited.
 *
 * @param[in,out] ctx Pointer to merge context.
 * @param[in] path File path.
 * @param[out] out_visited Pointer to receive 1 if visited, 0 otherwise.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t is_visited(struct IncludeMergeCtx *ctx, const char *path,
                                int *out_visited) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_ffi_fail_is_visited)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!ctx || !path || !out_visited)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_visited = 0;
  for (k = 0; k < ctx->visited_count; k++) {
    if (strcmp(ctx->visited[k], path) == 0) {
      *out_visited = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Marks a path as visited.
 *
 * @param[in,out] ctx Pointer to merge context.
 * @param[in] path File path.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t add_visited(struct IncludeMergeCtx *ctx,
                                 const char *path) {
  if (!ctx || !path)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (ctx->visited_count >= ctx->visited_capacity) {
    size_t new_cap =
        ctx->visited_capacity == 0 ? 16 : ctx->visited_capacity * 2;
    char **new_visited =
        (char **)CDD_REALLOC(ctx->visited, new_cap * sizeof(char *));
    if (!new_visited)
      return CDD_C_ERROR_MEMORY;
    ctx->visited = new_visited;
    ctx->visited_capacity = new_cap;
  }
  ctx->visited[ctx->visited_count] = CDD_STRDUP(path);
  if (!ctx->visited[ctx->visited_count])
    return CDD_C_ERROR_MEMORY;
  ctx->visited_count++;
  return CDD_C_SUCCESS;
}

static cdd_c_error_t include_visitor(const struct IncludeInfo *info,
                                     void *user_data);

/*
 * @brief Recursively extracts exports from an included header file.
 *
 * @param[in] filename File name.
 * @param[in] content File contents string.
 * @param[in,out] ctx Pointer to merge context.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_exports_recursive(
    const char *filename, const char *content, struct IncludeMergeCtx *ctx) {
  cdd_c_error_t rc;
  int visited = 0;
  rc = is_visited(ctx, filename, &visited);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (visited)
    return CDD_C_SUCCESS;
  rc = add_visited(ctx, filename);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_ir_extract_single_file_exports(ctx->ir, filename, content,
                                              ctx->config);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (ctx->config && ctx->config->recursive_includes) {
    rc = pp_scan_includes(filename, ctx->pp_ctx, include_visitor, ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Include visitor callback for recursive header parsing.
 *
 * @param[in] info Include directive information.
 * @param[in,out] user_data Pointer to merge context.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
static cdd_c_error_t include_visitor(const struct IncludeInfo *info,
                                     void *user_data) {
  struct IncludeMergeCtx *ctx;
  if (!info || !user_data)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  ctx = (struct IncludeMergeCtx *)user_data;
  if (ctx->err != CDD_C_SUCCESS)
    return ctx->err;
  if (info->kind == PP_DIR_INCLUDE && info->resolved_path) {
    int visited = 0;
    cdd_c_error_t rc_v = is_visited(ctx, info->resolved_path, &visited);
    if (rc_v != CDD_C_SUCCESS) {
      ctx->err = rc_v;
      return rc_v;
    }
    if (!visited) {
      char *content = NULL;
      size_t sz = 0;
      cdd_c_error_t rc = read_to_file(info->resolved_path, "r", &content, &sz);
      if (rc == CDD_C_ERROR_MEMORY) {
        ctx->err = rc;
        return rc;
      }
      if (rc == CDD_C_SUCCESS) {
        cdd_c_error_t ext_rc = cdd_ffi_ir_extract_exports_recursive(
            info->resolved_path, content, ctx);
        if (ext_rc != CDD_C_SUCCESS) {
          C_CDD_FREE(content);
          ctx->err = ext_rc;
          return ext_rc;
        }
        C_CDD_FREE(content);
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lexical `qsort` comparator for `const char *` header paths.
 *
 * @param[in] a Pointer to first `char *` element.
 * @param[in] b Pointer to second `char *` element.
 * @return Negative, zero, or positive lexical ordering.
 */
int cdd_ffi_ir_compare_header_paths_cmp(const void *a, const void *b) {
  const char *pa = *(const char *const *)a;
  const char *pb = *(const char *const *)b;
  return strcmp(pa, pb);
}

/*
 * @brief `walk_directory` callback collecting `.h` and `.hpp` header paths.
 *
 * @param[in] path Candidate regular file path.
 * @param[in,out] user_data Pointer to `struct DirHeaderCollectCtx`.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_collect_dir_header_cb(const char *path,
                                                          void *user_data) {
  struct DirHeaderCollectCtx *ctx = (struct DirHeaderCollectCtx *)user_data;
  const char *dot = strrchr(path, '.');
  char *dup_p;

  if (!dot || (strcmp(dot, ".h") != 0 && strcmp(dot, ".hpp") != 0))
    return CDD_C_SUCCESS;

  if (ctx->count >= ctx->capacity) {
    size_t ncap = ctx->capacity == 0 ? 16 : ctx->capacity * 2;
    char **narr = (char **)CDD_REALLOC(ctx->paths, ncap * sizeof(char *));
    if (!narr)
      return CDD_C_ERROR_MEMORY;
    ctx->paths = narr;
    ctx->capacity = ncap;
  }
  dup_p = CDD_STRDUP(path);
  if (!dup_p)
    return CDD_C_ERROR_MEMORY;
  ctx->paths[ctx->count++] = dup_p;
  return CDD_C_SUCCESS;
}

#ifdef CDD_BUILD_TESTS
/*
 * @brief Test wrapper for `is_visited`.
 *
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @param[in] path File path to check.
 * @param[out] out_visited Receives 1 if visited, 0 otherwise.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_is_visited_test(void *ctx, const char *path,
                                                   int *out_visited) {
  return is_visited((struct IncludeMergeCtx *)ctx, path, out_visited);
}

/*
 * @brief Test wrapper for `add_visited`.
 *
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @param[in] path File path to mark as visited.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_add_visited_test(void *ctx,
                                                    const char *path) {
  return add_visited((struct IncludeMergeCtx *)ctx, path);
}

/*
 * @brief Test wrapper for `include_visitor`.
 *
 * @param[in] info Pointer to `struct IncludeInfo`.
 * @param[in,out] user_data Pointer to `struct IncludeMergeCtx`.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_include_visitor_test(const void *info,
                                                        void *user_data) {
  return include_visitor((const struct IncludeInfo *)info, user_data);
}

/*
 * @brief Test wrapper for `cdd_ffi_ir_extract_exports_recursive`.
 *
 * @param[in] filename Header filename.
 * @param[in] content Raw source text.
 * @param[in,out] ctx Pointer to `struct IncludeMergeCtx`.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_extract_exports_recursive_test(
    const char *filename, const char *content, void *ctx) {
  return cdd_ffi_ir_extract_exports_recursive(filename, content,
                                              (struct IncludeMergeCtx *)ctx);
}

/*
 * @brief Test wrapper for `ir_add_node`.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] kind Kind of node to add.
 * @param[in] name Node identifier.
 * @param[out] out_node Optional pointer to receive the added node.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t
cdd_ffi_ir_add_node_test(cdd_ffi_ir_t *ir, cdd_ffi_node_kind_t kind,
                         const char *name, cdd_ffi_ir_node_t **out_node) {
  return ir_add_node(ir, kind, name, out_node);
}

/*
 * @brief Test wrapper for `cdd_ffi_malloc_impl`.
 *
 * @param[in] sz Allocation size in bytes.
 * @param[out] out_p Output pointer receiving the allocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_malloc_test(size_t sz, void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_MALLOC(sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/*
 * @brief Test wrapper for `cdd_ffi_calloc_impl`.
 *
 * @param[in] n Number of elements.
 * @param[in] sz Size of each element in bytes.
 * @param[out] out_p Output pointer receiving the allocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_calloc_test(size_t n, size_t sz,
                                               void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_CALLOC(n, sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/*
 * @brief Test wrapper for `cdd_ffi_realloc_impl`.
 *
 * @param[in,out] p Existing allocation pointer.
 * @param[in] sz New allocation size in bytes.
 * @param[out] out_p Output pointer receiving the reallocated memory.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_realloc_test(void *p, size_t sz,
                                                void **out_p) {
  if (!out_p)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_p = CDD_REALLOC(p, sz);
  return *out_p ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/*
 * @brief Test wrapper for `cdd_ffi_strdup_impl`.
 *
 * @param[in] s Source null-terminated string.
 * @param[out] out_s Output pointer receiving the duplicated string.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_ffi_strdup_test(const char *s, char **out_s) {
  if (!out_s)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_s = CDD_STRDUP(s);
  return *out_s ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}
#endif
