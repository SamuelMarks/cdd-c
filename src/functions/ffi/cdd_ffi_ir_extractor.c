/**
 * @file cdd_ffi_ir_extractor.c
 * @brief FFI IR node cleanup, C header ABI enrichment, and top-level export
 * extraction entrypoints.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_ir_extractor_internal.h"
#include "../../functions/parse/fs.h"
#include "../../functions/parse/macro_evaluator.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Counter to simulate allocation failure in FFI IR extractor tests. */
C_CDD_EXPORT int g_ffi_extractor_alloc_fail = 0;

#ifdef CDD_BUILD_TESTS
/** @brief Flag to simulate class name lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_class_name = 0;
/** @brief Flag to simulate `is_visited` failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_is_visited = 0;
/** @brief Selector to simulate internal extractor step failures in tests. */
C_CDD_EXPORT int g_cdd_ffi_extractor_fail = 0;
/** @brief Flag to simulate CST node lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_cst_node = 0;
/** @brief Flag to simulate CST token lookup failure in tests. */
C_CDD_EXPORT int g_cdd_ffi_fail_token = 0;
#endif

/*
 * @brief Adds a new node to the FFI IR.
 *
 * @param[in,out] ir Pointer to FFI IR structure.
 * @param[in] kind Kind of node to add.
 * @param[in] name Name of the node.
 * @param[out] out_node Optional pointer to receive the created node.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
C_CDD_EXPORT cdd_c_error_t ir_add_node(cdd_ffi_ir_t *ir,
                                       cdd_ffi_node_kind_t kind,
                                       const char *name,
                                       cdd_ffi_ir_node_t **out_node) {
  cdd_ffi_ir_node_t *node;

  if (!ir || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (ir->nodes_count >= ir->nodes_capacity) {
    size_t new_cap = ir->nodes_capacity == 0 ? 16 : ir->nodes_capacity * 2;
    cdd_ffi_ir_node_t *new_nodes = (cdd_ffi_ir_node_t *)CDD_REALLOC(
        ir->nodes, new_cap * sizeof(cdd_ffi_ir_node_t));
    if (!new_nodes)
      return CDD_C_ERROR_MEMORY;
    ir->nodes = new_nodes;
    ir->nodes_capacity = new_cap;
  }

  node = &ir->nodes[ir->nodes_count];
  memset(node, 0, sizeof(cdd_ffi_ir_node_t));
  node->kind = kind;
  node->name = CDD_STRDUP(name);
  if (!node->name)
    return CDD_C_ERROR_MEMORY;
  ir->nodes_count++;

  if (out_node) {
    *out_node = node;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees the `fields` array on an `ir` struct/function node.
 *
 * @param[in,out] node Target IR node whose fields will be freed and cleared.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ffi_node_fields_free(cdd_ffi_ir_node_t *node) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (node->fields) {
    for (i = 0; i < node->fields_count; i++) {
      C_CDD_FREE(node->fields[i].name);
      C_CDD_FREE(node->fields[i].doc);
      C_CDD_FREE(node->fields[i].array_length_ref);
      C_CDD_FREE(node->fields[i].type.ref_name);
      C_CDD_FREE(node->fields[i].type.raw_spelling);
      if (node->fields[i].type.fn_return_type) {
        rc = CDD_C_FIRST_ERR(
            rc, cdd_ffi_ir_parsed_func_ptr_type_free(&node->fields[i].type));
      }
    }
    C_CDD_FREE(node->fields);
    node->fields = NULL;
  }
  node->fields_count = 0;
  return rc;
}

/**
 * @brief Reconciles `CDD_FFI_KIND_STRUCT_REF` references across `ir` whose
 * target node in `ir` is actually a `CDD_FFI_NODE_TYPEDEF` or
 * `CDD_FFI_NODE_ENUM`.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ffi_reconcile_type_refs(cdd_ffi_ir_t *ir) {
  size_t i;
  size_t j;
  size_t m;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *n = &ir->nodes[i];
    if (n->return_or_base_type.kind == CDD_FFI_KIND_STRUCT_REF &&
        n->return_or_base_type.ref_name) {
      for (m = 0; m < ir->nodes_count; m++) {
        if (ir->nodes[m].name &&
            strcmp(ir->nodes[m].name, n->return_or_base_type.ref_name) == 0) {
          if (ir->nodes[m].kind == CDD_FFI_NODE_TYPEDEF) {
            n->return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
            break;
          }
          if (ir->nodes[m].kind == CDD_FFI_NODE_ENUM) {
            n->return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
            break;
          }
        }
      }
    }
    for (j = 0; j < n->fields_count; j++) {
      cdd_ffi_type_t *ft = &n->fields[j].type;
      if (ft->kind == CDD_FFI_KIND_STRUCT_REF && ft->ref_name) {
        for (m = 0; m < ir->nodes_count; m++) {
          if (ir->nodes[m].name &&
              strcmp(ir->nodes[m].name, ft->ref_name) == 0) {
            if (ir->nodes[m].kind == CDD_FFI_NODE_TYPEDEF) {
              ft->kind = CDD_FFI_KIND_TYPEDEF_REF;
              break;
            }
            if (ir->nodes[m].kind == CDD_FFI_NODE_ENUM) {
              ft->kind = CDD_FFI_KIND_ENUM_REF;
              break;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Enriches `ir` with exact C enum constant values, exact C ABI struct
 * fields (preserving pointer depth, `long`, `size_t`, arrays, bitfields, and
 * uncollapsed length fields), opaque forward declarations, scalar typedefs, and
 * `;`-terminated header function prototypes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] raw_content Original C/C++ header source text.
 * @param[in,out] pp_ctx Preprocessor context seeded with file macros.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_enrich_c_header_exports(cdd_ffi_ir_t *ir, const char *raw_content,
                                   struct PreprocessorContext *pp_ctx) {
  char *clean = NULL;
  size_t len;
  size_t pos;
  int has_cah_api;
  cdd_c_error_t rc;

  rc = cdd_ffi_ir_seed_errno_fallbacks(pp_ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_ir_make_clean_code_view(raw_content, &clean);
  if (rc != CDD_C_SUCCESS)
    return rc;

  len = strlen(clean);
  has_cah_api = (strstr(clean, "C_ABSTRACT_HTTP_API") != NULL) ? 1 : 0;

  /* 1. Rebuild pure-C struct fields directly from `{ ... }` bodies in `clean`
   * so pointer depths, `long`/`size_t`, and count/len fields are exact. */
  {
    size_t k;
    for (k = 0; k < ir->nodes_count; k++) {
      cdd_ffi_ir_node_t *sn = &ir->nodes[k];
      char pat[160];
      const char *hit;

      if (sn->kind != CDD_FFI_NODE_STRUCT || !sn->name ||
          sn->fields_count == 0 || sn->base_classes_count > 0) {
        continue;
      }
#if defined(_MSC_VER)
      sprintf_s(pat, sizeof(pat), "struct %s", sn->name);
#else
      CDD_SNPRINTF(pat, sizeof(pat), "struct %s", sn->name);
#endif
      hit = strstr(clean, pat);
      while (hit) {
        const char *after = hit + strlen(pat);
        if (!isalnum((unsigned char)*after) && *after != '_') {
          const char *ws = after;
          while (memchr(" \t\r\n", (unsigned char)*ws, 4) != NULL)
            ws++;
          if (*ws == '{') {
            const char *rb = strchr(ws + 1, '}');
            if (rb && memchr(ws + 1, '{', (size_t)(rb - (ws + 1))) == NULL &&
                memchr(ws + 1, '<', (size_t)(rb - (ws + 1))) == NULL &&
                strstr(ws + 1, "std::") == NULL) {
              cdd_ffi_field_t *new_flds = NULL;
              size_t new_cnt = 0;
              const char *cur = ws + 1;

              while (cur < rb) {
                const char *semi =
                    (const char *)memchr(cur, ';', (size_t)(rb - cur));
                const char *s_beg;
                const char *s_end;
                if (!semi)
                  break;
                s_beg = cur;
                s_end = semi;
                while (s_beg < s_end &&
                       memchr(" \t\r\n#", (unsigned char)*s_beg, 5) != NULL) {
                  if (*s_beg == '#') {
                    while (s_beg < s_end && *s_beg != '\n')
                      s_beg++;
                  } else {
                    s_beg++;
                  }
                }
                while (s_end > s_beg &&
                       memchr(" \t\r\n", (unsigned char)s_end[-1], 4) != NULL)
                  s_end--;

                if (s_end > s_beg && (size_t)(s_end - s_beg) < 512) {
                  char m_buf[512];
                  size_t m_len = (size_t)(s_end - s_beg);
                  cdd_ffi_field_t tmp_f;
                  char *fp_nm = NULL;
                  cdd_ffi_type_t fp_t;
                  int parsed_ok = 0;

                  memcpy(m_buf, s_beg, m_len);
                  m_buf[m_len] = '\0';
                  memset(&tmp_f, 0, sizeof(tmp_f));

                  if (strstr(m_buf, "(*") != NULL) {
                    rc = cdd_ffi_ir_parse_c_func_ptr_decl(m_buf, &fp_nm, &fp_t);
                    if (rc == CDD_C_ERROR_MEMORY) {
                      C_CDD_FREE(fp_nm);
                      goto cleanup_new_flds;
                    }
                    if (rc == CDD_C_SUCCESS && fp_nm) {
                      tmp_f.name = fp_nm;
                      tmp_f.type = fp_t;
                      parsed_ok = 1;
                    } else {
                      C_CDD_FREE(fp_nm);
                      if (rc == CDD_C_SUCCESS) {
                        rc = cdd_ffi_ir_parsed_func_ptr_type_free(&fp_t);
                      } else {
                        rc = CDD_C_SUCCESS;
                      }
                    }
                  } else {
                    char *colon = strrchr(m_buf, ':');
                    int bf_w = 0;
                    if (colon) {
                      bf_w = atoi(colon + 1);
                      *colon = '\0';
                      m_len = strlen(m_buf);
                      while (m_len > 0 &&
                             memchr(" \t\r\n", (unsigned char)m_buf[m_len - 1],
                                    4) != NULL) {
                        m_buf[--m_len] = '\0';
                      }
                    }
                    rc = cdd_ffi_ir_parse_c_decl_item(m_buf, m_len, 1, &tmp_f);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                      goto cleanup_new_flds;
                    }
                    tmp_f.bitfield_width = bf_w;
                    if (tmp_f.name) {
                      parsed_ok = 1;
                    } else {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                    }
                  }

                  if (parsed_ok) {
                    cdd_ffi_field_t *grown = (cdd_ffi_field_t *)CDD_REALLOC(
                        new_flds, (new_cnt + 1) * sizeof(cdd_ffi_field_t));
                    if (!grown) {
                      C_CDD_FREE(tmp_f.name);
                      C_CDD_FREE(tmp_f.type.ref_name);
                      if (tmp_f.type.fn_return_type) {
                        rc = cdd_ffi_ir_parsed_func_ptr_type_free(&tmp_f.type);
                      }
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_new_flds;
                    }
                    new_flds = grown;
                    rc = cdd_ffi_ir_extract_preceding_doc(
                        raw_content, (size_t)(s_beg - clean), &tmp_f.doc);
                    if (rc != CDD_C_SUCCESS) {
                      new_flds[new_cnt++] = tmp_f;
                      goto cleanup_new_flds;
                    }
                    new_flds[new_cnt++] = tmp_f;
                  }
                }
                cur = semi + 1;
              }

              if (new_cnt > 0) {
                rc = ffi_node_fields_free(sn);
                sn->fields = new_flds;
                sn->fields_count = new_cnt;
              } else {
                C_CDD_FREE(new_flds);
              }
              break;

            cleanup_new_flds: {
              cdd_ffi_ir_node_t wrap_n;
              memset(&wrap_n, 0, sizeof(wrap_n));
              wrap_n.fields = new_flds;
              wrap_n.fields_count = new_cnt;
              C_CDD_FREE(clean);
              return cdd_c_keep_err(rc, ffi_node_fields_free(&wrap_n));
            }
            }
            break;
          }
        }
        hit = strstr(after, pat);
      }
    }
  }

  /* 2. Scan top-level declarations in `clean` for enums (with full constant
   * expression evaluation), opaque struct forward decls, scalar typedefs, and
   * `;`-terminated C function prototypes. */
  pos = 0;
  while (pos < len) {
    size_t stmt_start;
    /* Skip whitespace and preprocessor lines */
    while (pos < len) {
      while (pos < len &&
             memchr(" \t\r\n", (unsigned char)clean[pos], 4) != NULL)
        pos++;
      if (pos < len && clean[pos] == '#') {
        while (pos < len && clean[pos] != '\n') {
          if (clean[pos] == '\\' && pos + 1 < len && clean[pos + 1] == '\n') {
            pos += 2;
            continue;
          }
          pos++;
        }
        continue;
      }
      break;
    }
    if (pos >= len)
      break;

    if (strncmp(clean + pos, "extern \"C\"", 10) == 0) {
      pos += 10;
      while (pos < len &&
             memchr(" \t\r\n", (unsigned char)clean[pos], 4) != NULL)
        pos++;
      if (pos < len && clean[pos] == '{')
        pos++;
      continue;
    }
    if (clean[pos] == '}') {
      pos++;
      while (pos < len &&
             memchr(" \t\r\n;", (unsigned char)clean[pos], 5) != NULL)
        pos++;
      continue;
    }

    stmt_start = pos;
    {
      int b_depth = 0;
      int p_depth = 0;
      int pp_inner_if = 0;
      size_t body_lbrace = 0;
      size_t body_rbrace = 0;

      while (pos < len) {
        if (b_depth <= 1 && p_depth == 0 && clean[pos] == '#' &&
            clean[pos - 1] == '\n') {
          if (strncmp(clean + pos, "#if", 3) == 0) {
            pp_inner_if++;
          } else if (strncmp(clean + pos, "#endif", 6) == 0) {
            if (pp_inner_if > 0)
              pp_inner_if--;
          } else if (b_depth == 1 && pp_inner_if == 0 &&
                     (strncmp(clean + pos, "#else", 5) == 0 ||
                      strncmp(clean + pos, "#elif", 5) == 0)) {
            b_depth = 0;
            body_lbrace = 0;
          }
          while (pos < len && clean[pos] != '\n') {
            if (clean[pos] == '\\' && pos + 1 < len && clean[pos + 1] == '\n') {
              pos += 2;
              continue;
            }
            pos++;
          }
          continue;
        }
        if (clean[pos] == '(') {
          p_depth++;
        } else if (clean[pos] == ')' && p_depth > 0) {
          p_depth--;
        } else if (clean[pos] == '{') {
          if (b_depth == 0 && body_lbrace == 0)
            body_lbrace = pos;
          b_depth++;
        } else if (clean[pos] == '}') {
          if (b_depth > 0) {
            b_depth--;
            if (b_depth == 0) {
              body_rbrace = pos;
              /* If function body `{ ... }` without trailing `;`, stop here */
              if (p_depth == 0) {
                size_t peek = pos + 1;
                while (peek < len &&
                       memchr(" \t\r\n", (unsigned char)clean[peek], 4) != NULL)
                  peek++;
                if (peek >= len || clean[peek] != ';') {
                  /* Check if typedef tail identifier follows `}` */
                  if (strstr(clean + stmt_start, "typedef") == NULL) {
                    pos++;
                    break;
                  }
                }
              }
            }
          } else {
            break;
          }
        } else if (clean[pos] == ';' && b_depth == 0 && p_depth == 0) {
          pos++;
          break;
        }
        pos++;
      }

      /* Inspect statement [stmt_start .. pos) */
      if (body_lbrace > stmt_start && body_rbrace > body_lbrace) {
        /* Check if this is an `enum` or `typedef enum` block */
        size_t hdr_len = body_lbrace - stmt_start;
        char hdr_buf[2048];
        if (hdr_len < sizeof(hdr_buf)) {
          const char *enum_kw = NULL;
          const char *scan_kw = hdr_buf;
          memcpy(hdr_buf, clean + stmt_start, hdr_len);
          hdr_buf[hdr_len] = '\0';
          while ((scan_kw = strstr(scan_kw, "enum")) != NULL) {
            if ((scan_kw == hdr_buf ||
                 memchr(" \t\r\n", (unsigned char)scan_kw[-1], 4) != NULL) &&
                (scan_kw[4] == '\0' ||
                 memchr(" \t\r\n", (unsigned char)scan_kw[4], 4) != NULL)) {
              enum_kw = scan_kw;
            }
            scan_kw += 4;
          }
          if (enum_kw) {
            int is_td = (strstr(hdr_buf, "typedef ") != NULL ||
                         strncmp(hdr_buf, "typedef\t", 8) == 0)
                            ? 1
                            : 0;
            char enum_tag[128];
            char enum_alias[128];
            const char *ts = enum_kw + 4;
            size_t te;

            enum_tag[0] = '\0';
            enum_alias[0] = '\0';
            while (memchr(" \t\r\n", (unsigned char)*ts, 4) != NULL)
              ts++;
            te = strlen(ts);
            while (te > 0 &&
                   memchr(" \t\r\n:", (unsigned char)ts[te - 1], 5) != NULL)
              te--;
            {
              size_t id_s = te;
              while (id_s > 0 && (isalnum((unsigned char)ts[id_s - 1]) ||
                                  ts[id_s - 1] == '_'))
                id_s--;
              if (id_s < te && (te - id_s) < sizeof(enum_tag)) {
                memcpy(enum_tag, ts + id_s, te - id_s);
                enum_tag[te - id_s] = '\0';
              }
            }

            if (is_td && pos > body_rbrace + 1) {
              const char *as = clean + body_rbrace + 1;
              const char *ae = clean + pos;
              while (as < ae &&
                     memchr(" \t\r\n", (unsigned char)*as, 4) != NULL)
                as++;
              {
                const char *id_e = as;
                while (id_e < ae &&
                       (isalnum((unsigned char)*id_e) || *id_e == '_'))
                  id_e++;
                if (id_e > as && (size_t)(id_e - as) < sizeof(enum_alias)) {
                  memcpy(enum_alias, as, (size_t)(id_e - as));
                  enum_alias[id_e - as] = '\0';
                }
              }
            }

            /* Parse enum body variants and evaluate exact integer values */
            {
              const char *b_cur = clean + body_lbrace + 1;
              const char *b_end = clean + body_rbrace;
              cdd_ffi_enum_variant_t *ev_arr = NULL;
              size_t ev_cnt = 0;
              int64_t next_val = 0;

              while (b_cur < b_end) {
                const char *comma;
                int p_d = 0;
                const char *scan = b_cur;
                const char *v_beg;
                const char *v_end;

                while (scan < b_end) {
                  if (*scan == '(')
                    p_d++;
                  else if (*scan == ')' && p_d > 0)
                    p_d--;
                  else if (*scan == ',' && p_d == 0)
                    break;
                  scan++;
                }
                comma = scan;
                v_beg = b_cur;
                v_end = comma;

                /* Skip preprocessor lines and duplicate `#elif`/`#else` `{` */
                for (;;) {
                  while (v_beg < v_end &&
                         memchr(" \t\r\n", (unsigned char)*v_beg, 4) != NULL)
                    v_beg++;
                  if (v_beg < v_end && *v_beg == '#') {
                    while (v_beg < v_end && *v_beg != '\n')
                      v_beg++;
                    continue;
                  }
                  break;
                }
                {
                  const char *inner_b =
                      (const char *)memchr(v_beg, '{', (size_t)(v_end - v_beg));
                  while (inner_b) {
                    v_beg = inner_b + 1;
                    inner_b = (const char *)memchr(v_beg, '{',
                                                   (size_t)(v_end - v_beg));
                  }
                }
                for (;;) {
                  while (v_beg < v_end &&
                         memchr(" \t\r\n", (unsigned char)*v_beg, 4) != NULL)
                    v_beg++;
                  if (v_beg < v_end && *v_beg == '#') {
                    while (v_beg < v_end && *v_beg != '\n')
                      v_beg++;
                    continue;
                  }
                  break;
                }
                /* Strip trailing `#if ...` lines before `}` */
                {
                  const char *hash_p =
                      (const char *)memchr(v_beg, '#', (size_t)(v_end - v_beg));
                  if (hash_p)
                    v_end = hash_p;
                }
                while (v_end > v_beg &&
                       memchr(" \t\r\n", (unsigned char)v_end[-1], 4) != NULL)
                  v_end--;

                if (v_end > v_beg &&
                    (isalpha((unsigned char)*v_beg) || *v_beg == '_')) {
                  const char *eq_p =
                      (const char *)memchr(v_beg, '=', (size_t)(v_end - v_beg));
                  const char *nm_end = eq_p ? eq_p : v_end;
                  char v_name[128];
                  char v_val_str[64];
                  char raw_ex_buf[256];
                  int64_t cur_val = next_val;

                  raw_ex_buf[0] = '\0';
                  while (memchr(" \t\r\n", (unsigned char)nm_end[-1], 4) !=
                         NULL)
                    nm_end--;

                  if ((size_t)(nm_end - v_beg) < sizeof(v_name)) {
                    memcpy(v_name, v_beg, (size_t)(nm_end - v_beg));
                    v_name[nm_end - v_beg] = '\0';

                    if (eq_p) {
                      const char *ex_s = eq_p + 1;
                      const char *ex_e = v_end;
                      while (ex_s < ex_e &&
                             memchr(" \t\r\n", (unsigned char)*ex_s, 4) != NULL)
                        ex_s++;
                      if (ex_e > ex_s &&
                          (size_t)(ex_e - ex_s) < sizeof(raw_ex_buf)) {
                        cdd_macro_eval_result_t ev_res;
                        memcpy(raw_ex_buf, ex_s, (size_t)(ex_e - ex_s));
                        raw_ex_buf[ex_e - ex_s] = '\0';
                        memset(&ev_res, 0, sizeof(ev_res));
                        rc = cdd_macro_evaluate(pp_ctx, raw_ex_buf, &ev_res);
                        if (rc == CDD_C_ERROR_MEMORY)
                          goto cleanup_ev_arr;
                        if (rc == CDD_C_SUCCESS &&
                            ev_res.type == MACRO_EVAL_TYPE_INT) {
                          cur_val = ev_res.int_val;
                        }
                        rc = cdd_macro_eval_result_free(&ev_res);
                      }
                    }

                    rc = cdd_ffi_ir_int64_to_str(cur_val, v_val_str,
                                                 sizeof(v_val_str));
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup_ev_arr;
                    rc = pp_add_macro(pp_ctx, v_name, v_val_str);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup_ev_arr;
                    next_val = cur_val + 1;

                    {
                      cdd_ffi_enum_variant_t *grown_ev =
                          (cdd_ffi_enum_variant_t *)CDD_REALLOC(
                              ev_arr,
                              (ev_cnt + 1) * sizeof(cdd_ffi_enum_variant_t));
                      if (!grown_ev) {
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_ev_arr;
                      }
                      ev_arr = grown_ev;
                      memset(&ev_arr[ev_cnt], 0, sizeof(ev_arr[ev_cnt]));
                      ev_arr[ev_cnt].name = CDD_STRDUP(v_name);
                      ev_arr[ev_cnt].value = CDD_STRDUP(v_val_str);
                      if (raw_ex_buf[0] != '\0') {
                        ev_arr[ev_cnt].raw_spelling = CDD_STRDUP(raw_ex_buf);
                        if (!ev_arr[ev_cnt].raw_spelling) {
                          ev_cnt++;
                          rc = CDD_C_ERROR_MEMORY;
                          goto cleanup_ev_arr;
                        }
                      }
                      if (!ev_arr[ev_cnt].name || !ev_arr[ev_cnt].value) {
                        ev_cnt++;
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_ev_arr;
                      }
                      ev_cnt++;
                    }
                  }
                }
                b_cur = (comma < b_end) ? (comma + 1) : b_end;
                continue;

              cleanup_ev_arr: {
                size_t ei;
                for (ei = 0; ei < ev_cnt; ei++) {
                  C_CDD_FREE(ev_arr[ei].name);
                  C_CDD_FREE(ev_arr[ei].value);
                  C_CDD_FREE(ev_arr[ei].raw_spelling);
                }
                C_CDD_FREE(ev_arr);
                goto cleanup_enrich;
              }
              }

              {
                const char *primary_enum_name =
                    enum_tag[0] != '\0' ? enum_tag : enum_alias;
                if (primary_enum_name[0] != '\0' && ev_cnt > 0) {
                  cdd_ffi_ir_node_t *en_node = NULL;
                  size_t ni;
                  for (ni = 0; ni < ir->nodes_count; ni++) {
                    if (ir->nodes[ni].kind == CDD_FFI_NODE_ENUM &&
                        ir->nodes[ni].name &&
                        (strcmp(ir->nodes[ni].name, primary_enum_name) == 0 ||
                         (enum_alias[0] != '\0' &&
                          strcmp(ir->nodes[ni].name, enum_alias) == 0))) {
                      en_node = &ir->nodes[ni];
                      break;
                    }
                  }
                  if (!en_node) {
                    rc = ir_add_node(ir, CDD_FFI_NODE_ENUM, primary_enum_name,
                                     &en_node);
                    if (rc != CDD_C_SUCCESS) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      goto cleanup_enrich;
                    }
                  } else if (strcmp(en_node->name, primary_enum_name) != 0) {
                    char *new_nm = CDD_STRDUP(primary_enum_name);
                    if (!new_nm) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_enrich;
                    }
                    C_CDD_FREE(en_node->name);
                    en_node->name = new_nm;
                  }

                  if (enum_tag[0] == '\0' && !en_node->raw_body) {
                    en_node->raw_body = CDD_STRDUP("typedef_anon");
                    if (!en_node->raw_body) {
                      size_t ei;
                      for (ei = 0; ei < ev_cnt; ei++) {
                        C_CDD_FREE(ev_arr[ei].name);
                        C_CDD_FREE(ev_arr[ei].value);
                        C_CDD_FREE(ev_arr[ei].raw_spelling);
                      }
                      C_CDD_FREE(ev_arr);
                      rc = CDD_C_ERROR_MEMORY;
                      goto cleanup_enrich;
                    }
                  }

                  if (en_node->variants) {
                    size_t ei;
                    for (ei = 0; ei < en_node->variants_count; ei++) {
                      C_CDD_FREE(en_node->variants[ei].name);
                      C_CDD_FREE(en_node->variants[ei].value);
                      C_CDD_FREE(en_node->variants[ei].doc);
                      C_CDD_FREE(en_node->variants[ei].raw_spelling);
                    }
                    C_CDD_FREE(en_node->variants);
                  }
                  en_node->variants = ev_arr;
                  en_node->variants_count = ev_cnt;

                  if (enum_tag[0] != '\0' && enum_alias[0] != '\0' &&
                      strcmp(enum_tag, enum_alias) != 0) {
                    int td_exists = 0;
                    for (ni = 0; ni < ir->nodes_count; ni++) {
                      if (ir->nodes[ni].name &&
                          strcmp(ir->nodes[ni].name, enum_alias) == 0) {
                        td_exists = 1;
                        break;
                      }
                    }
                    if (!td_exists) {
                      cdd_ffi_ir_node_t *td_n = NULL;
                      rc = ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, enum_alias,
                                       &td_n);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      td_n->return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
                      td_n->return_or_base_type.ref_name = CDD_STRDUP(enum_tag);
                      if (!td_n->return_or_base_type.ref_name) {
                        rc = CDD_C_ERROR_MEMORY;
                        goto cleanup_enrich;
                      }
                    }
                  }
                } else {
                  size_t ei;
                  for (ei = 0; ei < ev_cnt; ei++) {
                    C_CDD_FREE(ev_arr[ei].name);
                    C_CDD_FREE(ev_arr[ei].value);
                    C_CDD_FREE(ev_arr[ei].raw_spelling);
                  }
                  C_CDD_FREE(ev_arr);
                }
              }
            }
          }
        }
      } else if (clean[pos - 1] == ';') {
        /* Braceless top-level `;`-terminated declaration */
        const char *s_beg = clean + stmt_start;
        const char *s_end = clean + pos - 1;
        while (s_end > s_beg &&
               memchr(" \t\r\n", (unsigned char)s_end[-1], 4) != NULL)
          s_end--;

        if (s_end > s_beg && (size_t)(s_end - s_beg) < 1024) {
          char decl[1024];
          size_t dlen = (size_t)(s_end - s_beg);
          memcpy(decl, s_beg, dlen);
          decl[dlen] = '\0';

          if (strncmp(decl, "struct ", 7) == 0 && strchr(decl, '(') == NULL &&
              strchr(decl, '*') == NULL) {
            /* Opaque forward declaration `struct Foo;` */
            const char *nm = decl + 7;
            size_t nlen = 0;
            while (memchr(" \t", (unsigned char)*nm, 2) != NULL)
              nm++;
            while (isalnum((unsigned char)nm[nlen]) || nm[nlen] == '_')
              nlen++;
            if (nlen > 0 && nm[nlen] == '\0') {
              size_t ni;
              int exists = 0;
              for (ni = 0; ni < ir->nodes_count; ni++) {
                if (ir->nodes[ni].name && strcmp(ir->nodes[ni].name, nm) == 0) {
                  exists = 1;
                  break;
                }
              }
              if (!exists) {
                cdd_ffi_ir_node_t *op_n = NULL;
                rc = ir_add_node(ir, CDD_FFI_NODE_STRUCT, nm, &op_n);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_enrich;
                rc = cdd_ffi_ir_extract_preceding_doc(
                    raw_content, (size_t)(s_beg - clean), &op_n->doc);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup_enrich;
              }
            }
          } else if (strncmp(decl, "typedef ", 8) == 0 &&
                     strchr(decl, '(') == NULL) {
            /* Simple scalar/pointer/struct alias `typedef Base Alias;` */
            cdd_ffi_field_t td_fld;
            rc = cdd_ffi_ir_parse_c_param_item(decl + 8, dlen - 8, &td_fld);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(td_fld.name);
              C_CDD_FREE(td_fld.type.ref_name);
              goto cleanup_enrich;
            }
            if (td_fld.name) {
              int is_bi = 0;
              rc = cdd_ffi_ir_is_builtin_c_typedef_name(td_fld.name, &is_bi);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(td_fld.name);
                C_CDD_FREE(td_fld.type.ref_name);
                goto cleanup_enrich;
              }
              if (!is_bi) {
                size_t ni;
                int exists = 0;
                for (ni = 0; ni < ir->nodes_count; ni++) {
                  if (ir->nodes[ni].name &&
                      strcmp(ir->nodes[ni].name, td_fld.name) == 0) {
                    exists = 1;
                    break;
                  }
                }
                if (!exists) {
                  cdd_ffi_ir_node_t *td_n = NULL;
                  rc =
                      ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, td_fld.name, &td_n);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(td_fld.name);
                    C_CDD_FREE(td_fld.type.ref_name);
                    goto cleanup_enrich;
                  }
                  td_n->return_or_base_type = td_fld.type;
                  td_fld.type.ref_name = NULL;
                  rc = cdd_ffi_ir_extract_preceding_doc(
                      raw_content, (size_t)(s_beg - clean), &td_n->doc);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(td_fld.name);
                    goto cleanup_enrich;
                  }
                }
              }
            }
            C_CDD_FREE(td_fld.name);
            C_CDD_FREE(td_fld.type.ref_name);
          } else if (strncmp(decl, "typedef ", 8) == 0) {
            /* Function-pointer typedef `typedef Ret (*Alias)(Params...);` */
            char *fp_alias = NULL;
            cdd_ffi_type_t fp_type;
            rc =
                cdd_ffi_ir_parse_c_func_ptr_decl(decl + 8, &fp_alias, &fp_type);
            if (rc == CDD_C_ERROR_MEMORY) {
              C_CDD_FREE(fp_alias);
              goto cleanup_enrich;
            }
            if (rc == CDD_C_SUCCESS && fp_alias) {
              size_t ni;
              int exists = 0;
              for (ni = 0; ni < ir->nodes_count; ni++) {
                if (ir->nodes[ni].name &&
                    strcmp(ir->nodes[ni].name, fp_alias) == 0) {
                  exists = 1;
                  break;
                }
              }
              if (!exists) {
                cdd_ffi_ir_node_t *td_n = NULL;
                rc = ir_add_node(ir, CDD_FFI_NODE_TYPEDEF, fp_alias, &td_n);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(fp_alias);
                  C_CDD_FREE(clean);
                  return cdd_c_keep_err(
                      rc, cdd_ffi_ir_parsed_func_ptr_type_free(&fp_type));
                }
                td_n->return_or_base_type = fp_type;
                rc = cdd_ffi_ir_extract_preceding_doc(
                    raw_content, (size_t)(s_beg - clean), &td_n->doc);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(fp_alias);
                  goto cleanup_enrich;
                }
              } else {
                rc = cdd_ffi_ir_parsed_func_ptr_type_free(&fp_type);
              }
            } else if (rc == CDD_C_SUCCESS) {
              rc = cdd_ffi_ir_parsed_func_ptr_type_free(&fp_type);
            } else {
              rc = CDD_C_SUCCESS;
            }
            C_CDD_FREE(fp_alias);
          } else if (strchr(decl, '(') != NULL && strchr(decl, ')') != NULL &&
                     strncmp(decl, "static ", 7) != 0 &&
                     (!has_cah_api ||
                      strstr(decl, "C_ABSTRACT_HTTP_API") != NULL)) {
            /* Top-level C function prototype `RetType fn_name(params...);` */
            const char *lp = strchr(decl, '(');
            const char *rp = strrchr(decl, ')');
            if (rp > lp && lp > decl && lp[1] != '*') {
              const char *id_e = lp;
              const char *id_s;
              while (memchr(" \t\r\n", (unsigned char)id_e[-1], 4) != NULL)
                id_e--;
              id_s = id_e;
              while (id_s > decl &&
                     (isalnum((unsigned char)id_s[-1]) || id_s[-1] == '_'))
                id_s--;

              if (id_e > id_s && id_s > decl) {
                char fn_name[128];
                size_t fn_len = (size_t)(id_e - id_s);
                if (fn_len < sizeof(fn_name)) {
                  size_t ni;
                  int exists = 0;
                  memcpy(fn_name, id_s, fn_len);
                  fn_name[fn_len] = '\0';
                  if (strcmp(fn_name, "__attribute__") != 0 &&
                      strcmp(fn_name, "_Check_return_") != 0) {
                    for (ni = 0; ni < ir->nodes_count; ni++) {
                      if (ir->nodes[ni].kind == CDD_FFI_NODE_FUNCTION &&
                          ir->nodes[ni].name &&
                          strcmp(ir->nodes[ni].name, fn_name) == 0) {
                        exists = 1;
                        break;
                      }
                    }
                    if (!exists) {
                      cdd_ffi_ir_node_t *fn_n = NULL;
                      const char *p_cur = lp + 1;
                      rc = ir_add_node(ir, CDD_FFI_NODE_FUNCTION, fn_name,
                                       &fn_n);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      rc = cdd_ffi_ir_parse_c_simple_type_str(
                          decl, (size_t)(id_s - decl),
                          &fn_n->return_or_base_type);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      rc = cdd_ffi_ir_extract_preceding_doc(
                          raw_content, (size_t)(s_beg - clean), &fn_n->doc);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup_enrich;
                      if (fn_n->doc && (strstr(fn_n->doc, "@ffi_release_gil") ||
                                        strstr(fn_n->doc, "@blocking"))) {
                        fn_n->requires_gil_release = 1;
                      } else if (has_cah_api) {
                        static const char *const k_cah_blk[] = {
                            "_send",           "_await",
                            "_read_loop",      "http_loop_run",
                            "http_loop_tick",  "_intercept",
                            "_save_to_file",   "_cond_wait",
                            "_process_spawn",  "_process_wait",
                            "_ipc_read",       "_ipc_write",
                            "ws_async_connect"};
                        size_t bi;
                        for (bi = 0;
                             bi < sizeof(k_cah_blk) / sizeof(k_cah_blk[0]);
                             bi++) {
                          if (strstr(fn_name, k_cah_blk[bi]) != NULL) {
                            fn_n->requires_gil_release = 1;
                            break;
                          }
                        }
                      }

                      while (p_cur < rp) {
                        const char *p_end = p_cur;
                        int pd = 0;
                        const char *ts;
                        const char *te;
                        size_t tlen;

                        while (p_end < rp) {
                          if (*p_end == '(')
                            pd++;
                          else if (*p_end == ')' && pd > 0)
                            pd--;
                          else if (*p_end == ',' && pd == 0)
                            break;
                          p_end++;
                        }
                        ts = p_cur;
                        te = p_end;
                        while (ts < te &&
                               memchr(" \t\r\n", (unsigned char)*ts, 4) != NULL)
                          ts++;
                        while (te > ts &&
                               memchr(" \t\r\n", (unsigned char)te[-1], 4) !=
                                   NULL)
                          te--;
                        tlen = (size_t)(te - ts);

                        if (tlen == 3 && strncmp(ts, "...", 3) == 0) {
                          fn_n->is_variadic = 1;
                        } else if (tlen > 0 && !(tlen == 4 &&
                                                 strncmp(ts, "void", 4) == 0)) {
                          char p_slice[512];
                          cdd_ffi_field_t pf;
                          char *cb_nm = NULL;
                          cdd_ffi_type_t cb_t;
                          int got_p = 0;

                          if (tlen >= sizeof(p_slice))
                            tlen = sizeof(p_slice) - 1;
                          memcpy(p_slice, ts, tlen);
                          p_slice[tlen] = '\0';
                          memset(&pf, 0, sizeof(pf));

                          if (strstr(p_slice, "(*") != NULL) {
                            rc = cdd_ffi_ir_parse_c_func_ptr_decl(
                                p_slice, &cb_nm, &cb_t);
                            if (rc == CDD_C_ERROR_MEMORY) {
                              C_CDD_FREE(cb_nm);
                              goto cleanup_enrich;
                            }
                            if (rc == CDD_C_SUCCESS) {
                              pf.name = cb_nm ? cb_nm : CDD_STRDUP("cb");
                              if (!pf.name) {
                                C_CDD_FREE(clean);
                                return cdd_c_keep_err(
                                    CDD_C_ERROR_MEMORY,
                                    cdd_ffi_ir_parsed_func_ptr_type_free(
                                        &cb_t));
                              }
                              pf.type = cb_t;
                              got_p = 1;
                            } else {
                              C_CDD_FREE(cb_nm);
                              rc = CDD_C_SUCCESS;
                            }
                          } else {
                            rc = cdd_ffi_ir_parse_c_param_item(p_slice, tlen,
                                                               &pf);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              goto cleanup_enrich;
                            }
                            got_p = 1;
                          }

                          if (got_p) {
                            cdd_ffi_field_t *grown_p =
                                (cdd_ffi_field_t *)CDD_REALLOC(
                                    fn_n->fields, (fn_n->fields_count + 1) *
                                                      sizeof(cdd_ffi_field_t));
                            if (!grown_p) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              C_CDD_FREE(clean);
                              if (pf.type.fn_return_type) {
                                return cdd_c_keep_err(
                                    CDD_C_ERROR_MEMORY,
                                    cdd_ffi_ir_parsed_func_ptr_type_free(
                                        &pf.type));
                              }
                              return CDD_C_ERROR_MEMORY;
                            }
                            fn_n->fields = grown_p;
                            rc = cdd_ffi_ir_apply_param_intent(fn_n->doc,
                                                               p_slice, &pf);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(pf.name);
                              C_CDD_FREE(pf.type.ref_name);
                              if (pf.type.fn_return_type) {
                                C_CDD_FREE(clean);
                                return cdd_c_keep_err(
                                    rc, cdd_ffi_ir_parsed_func_ptr_type_free(
                                            &pf.type));
                              }
                              goto cleanup_enrich;
                            }
                            fn_n->fields[fn_n->fields_count++] = pf;
                          }
                        }
                        p_cur = (p_end < rp) ? (p_end + 1) : rp;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  rc = ffi_reconcile_type_refs(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_enrich;

cleanup_enrich:
  C_CDD_FREE(clean);
  return rc;
}

/*
 * @brief Extracts all exported C/C++ types, functions, and macros from
 * `filename` (and optionally its recursive includes) into a newly allocated
 * `cdd_ffi_ir_t`.
 *
 * @param[in] filename Header filename being analyzed.
 * @param[in] content Raw C/C++ header source text.
 * @param[in] config Optional binding generation configuration parameters.
 * @param[out] out_ir Output pointer receiving the newly allocated FFI IR
 * structure.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t
cdd_ffi_ir_extract_exports(const char *filename, const char *content,
                           const cdd_generate_bindings_config_t *config,
                           cdd_ffi_ir_t **out_ir) {
  cdd_ffi_ir_t *ir;
  struct IncludeMergeCtx ctx;
  struct PreprocessorContext pp_ctx;
  size_t k;
  cdd_c_error_t rc;

  if (!filename || !content || !out_ir) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  ir = (cdd_ffi_ir_t *)CDD_CALLOC(1, sizeof(cdd_ffi_ir_t));
  if (!ir) {
    return CDD_C_ERROR_MEMORY;
  }

  memset(&ctx, 0, sizeof(ctx));
  memset(&pp_ctx, 0, sizeof(pp_ctx));
  rc = pp_context_init(&pp_ctx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(ir);
    *out_ir = NULL;
    return rc;
  }

  ctx.ir = ir;
  ctx.config = config;
  ctx.pp_ctx = &pp_ctx;

  if (config && config->recursive_includes) {
    char *dir1 = NULL;
    char *dir2 = NULL;
    rc = get_dirname(filename, &dir1);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup_extract;
    }
    rc = pp_add_search_path(&pp_ctx, dir1);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    rc = get_dirname(dir1, &dir2);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    rc = pp_add_search_path(&pp_ctx, dir2);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dir2);
      C_CDD_FREE(dir1);
      goto cleanup_extract;
    }
    C_CDD_FREE(dir2);
    C_CDD_FREE(dir1);
#if defined(_WIN32)
    rc = pp_add_macro(&pp_ctx, "_WIN32", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__APPLE__)
    rc = pp_add_macro(&pp_ctx, "__APPLE__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__clang__)
    rc = pp_add_macro(&pp_ctx, "__clang__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
#if defined(__linux__)
    rc = pp_add_macro(&pp_ctx, "__linux__", "1");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_extract;
#endif
    if (strstr(filename, "c_abstract_http.h") != NULL ||
        strstr(content, "C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS") != NULL) {
      rc = pp_add_macro(&pp_ctx, "C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS", "1");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_extract;
      rc = pp_add_macro(&pp_ctx, "C_ABSTRACT_HTTP_ENABLE_SSE", "1");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_extract;
    }
  }

  rc = cdd_ffi_ir_extract_exports_recursive(filename, content, &ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_extract;
  rc = instantiate_templates(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_extract;

  for (k = 0; k < ctx.visited_count; k++) {
    C_CDD_FREE(ctx.visited[k]);
  }
  C_CDD_FREE(ctx.visited);
  *out_ir = ir;
  return pp_context_free(&pp_ctx);

cleanup_extract: {
  cdd_c_error_t f1;
  cdd_c_error_t f2;
  for (k = 0; k < ctx.visited_count; k++) {
    C_CDD_FREE(ctx.visited[k]);
  }
  C_CDD_FREE(ctx.visited);
  f1 = pp_context_free(&pp_ctx);
  f2 = cdd_ffi_ir_free(ir);
  C_CDD_FREE(ir);
  *out_ir = NULL;
  return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
}
}

/*
 * @brief Extracts all exported C/C++ types, functions, and macros from all
 * `.h`/`.hpp` headers in `dir_path` into a newly allocated `cdd_ffi_ir_t`.
 *
 * @param[in] dir_path Directory path containing C/C++ header files.
 * @param[in] config Optional binding generation configuration parameters.
 * @param[out] out_ir Output pointer receiving the newly allocated FFI IR.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t
cdd_ffi_ir_extract_dir_exports(const char *dir_path,
                               const cdd_generate_bindings_config_t *config,
                               cdd_ffi_ir_t **out_ir) {
  struct DirHeaderCollectCtx dctx;
  cdd_ffi_ir_t *ir = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!dir_path || !out_ir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  *out_ir = NULL;
  memset(&dctx, 0, sizeof(dctx));

  rc = walk_directory(dir_path, cdd_ffi_ir_collect_dir_header_cb, &dctx);
  if (rc != CDD_C_SUCCESS) {
    for (i = 0; i < dctx.count; i++) {
      C_CDD_FREE(dctx.paths[i]);
    }
    C_CDD_FREE(dctx.paths);
    return rc;
  }

  if (dctx.count > 1) {
    qsort(dctx.paths, dctx.count, sizeof(char *),
          cdd_ffi_ir_compare_header_paths_cmp);
  }

  ir = (cdd_ffi_ir_t *)CDD_CALLOC(1, sizeof(cdd_ffi_ir_t));
  if (!ir) {
    for (i = 0; i < dctx.count; i++) {
      C_CDD_FREE(dctx.paths[i]);
    }
    C_CDD_FREE(dctx.paths);
    return CDD_C_ERROR_MEMORY;
  }

  for (i = 0; i < dctx.count; i++) {
    char *content = NULL;
    size_t sz = 0;
    rc = read_to_file(dctx.paths[i], "r", &content, &sz);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_dir;
    rc = cdd_ffi_ir_extract_single_file_exports(ir, dctx.paths[i], content,
                                                config);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(content);
      goto cleanup_dir;
    }
    C_CDD_FREE(content);
  }

  rc = instantiate_templates(ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_dir;

  for (i = 0; i < dctx.count; i++) {
    C_CDD_FREE(dctx.paths[i]);
  }
  C_CDD_FREE(dctx.paths);
  *out_ir = ir;
  return CDD_C_SUCCESS;

cleanup_dir: {
  cdd_c_error_t frc = cdd_ffi_ir_free(ir);
  C_CDD_FREE(ir);
  for (i = 0; i < dctx.count; i++) {
    C_CDD_FREE(dctx.paths[i]);
  }
  C_CDD_FREE(dctx.paths);
  *out_ir = NULL;
  return cdd_c_keep_err(rc, frc);
}
}
