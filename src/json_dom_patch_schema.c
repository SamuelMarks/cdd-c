/**
 * @file json_dom_patch_schema.c
 * @brief RFC 9485 I-Regexp engine, RFC 7396 JSON Merge Patch, RFC 6902 JSON
 * Patch, and JSON Schema validation.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_dom_internal.h"
/* clang-format on */

/**
 * @brief Checks if character `ch` matches a bracketed character class
 * `[...]` at `pat[0..c_end-1]`.
 *
 * @param[in] pat Inside of `[...]` (after `[`).
 * @param[in] c_end Length of class content before `]`.
 * @param[in] ch Character to test.
 * @param[out] out_matched 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_iregexp_class(const char *pat, size_t c_end,
                                            unsigned char ch,
                                            int *out_matched) {
  size_t i = 0;
  int neg = 0;
  int found = 0;
  if (pat[0] == '^') {
    neg = 1;
    ++i;
  }
  while (i < c_end) {
    unsigned char c1 = (unsigned char)pat[i++];
    if (c1 == '\\')
      c1 = (unsigned char)pat[i++];
    if (i + 1 < c_end && pat[i] == '-') {
      unsigned char c2 = (unsigned char)pat[i + 1];
      i += 2;
      if (c2 == '\\')
        c2 = (unsigned char)pat[i++];
      if (ch >= c1 && ch <= c2)
        found = 1;
    } else {
      if (ch == c1)
        found = 1;
    }
  }
  *out_matched = neg ? !found : found;
  return CDD_C_SUCCESS;
}

/**
 * @brief Matches a single I-Regexp atom against `ch`.
 *
 * @param[in] atom_p Atom start in pattern.
 * @param[in] atom_len Atom byte length.
 * @param[in] ch Input character.
 * @param[out] out_matched 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_iregexp_atom(const char *atom_p, size_t atom_len,
                                           unsigned char ch, int *out_matched) {
  *out_matched = 0;
  if (atom_p[0] == '.') {
    *out_matched = (ch != '\n' && ch != '\r') ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  if (atom_p[0] == '\\') {
    char esc = atom_p[1];
    if (esc == 'd' || esc == 'D') {
      int is_d = (ch >= '0' && ch <= '9');
      *out_matched = (esc == 'd') ? is_d : !is_d;
    } else if (esc == 's' || esc == 'S') {
      int is_s = (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r');
      *out_matched = (esc == 's') ? is_s : !is_s;
    } else if (esc == 'w' || esc == 'W') {
      int is_w = ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '_');
      *out_matched = (esc == 'w') ? is_w : !is_w;
    } else if (esc == 'n')
      *out_matched = (ch == '\n');
    else if (esc == 'r')
      *out_matched = (ch == '\r');
    else if (esc == 't')
      *out_matched = (ch == '\t');
    else
      *out_matched = (ch == (unsigned char)esc);
    return CDD_C_SUCCESS;
  }
  if (atom_p[0] == '[') {
    return cdd_json_iregexp_class(atom_p + 1, atom_len - 2, ch, out_matched);
  }
  *out_matched = (ch == (unsigned char)atom_p[0]) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates the syntax of an I-Regexp pattern (checking balanced
 * `[...]` and trailing `\`).
 *
 * @param[in] pat Pattern string.
 * @param[in] pat_len Pattern byte length.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t cdd_json_iregexp_validate(const char *pat,
                                               size_t pat_len) {
  size_t i = 0;
  while (i < pat_len) {
    if (pat[i] == '\\') {
      if (i + 1 >= pat_len)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      i += 2;
    } else if (pat[i] == '[') {
      ++i;
      if (pat[i] == '^')
        ++i;
      if (pat[i] == ']')
        ++i;
      while (i < pat_len && pat[i] != ']') {
        if (pat[i] == '\\') {
          if (i + 1 >= pat_len)
            return CDD_C_ERROR_INVALID_ARGUMENT;
          i += 2;
        } else {
          ++i;
        }
      }
      if (i >= pat_len)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      ++i;
    } else {
      ++i;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a validated I-Regexp pattern branch (without top-level `|`)
 * against `str[str_pos..str_len]`.
 *
 * @param[in] pat Pattern branch string.
 * @param[in] pat_len Length of pattern branch string.
 * @param[in] str Input string to match against.
 * @param[in] str_len Length of input string.
 * @param[in] str_pos Starting byte offset in `str`.
 * @param[in] anchor_end Non-zero if match must reach `str_len`.
 * @param[out] out_matched Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_iregexp_branch(const char *pat, size_t pat_len,
                                             const char *str, size_t str_len,
                                             size_t str_pos, int anchor_end,
                                             int *out_matched) {
  size_t atom_len = 0;
  char quant = 0;
  size_t next_pat;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  *out_matched = 0;
  if (pat_len == 0) {
    *out_matched = (!anchor_end || str_pos == str_len) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  if (pat[0] == '^') {
    if (str_pos != 0)
      return CDD_C_SUCCESS;
    return cdd_json_iregexp_branch(pat + 1, pat_len - 1, str, str_len, str_pos,
                                   anchor_end, out_matched);
  }
  if (pat[0] == '$' && pat_len == 1) {
    *out_matched = (str_pos == str_len) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  if (pat[0] == '[') {
    size_t k = 1;
    if (pat[k] == '^')
      ++k;
    if (pat[k] == ']')
      ++k;
    while (pat[k] != ']') {
      if (pat[k] == '\\')
        ++k;
      ++k;
    }
    atom_len = k + 1;
  } else if (pat[0] == '\\') {
    atom_len = 2;
  } else {
    atom_len = 1;
  }
  next_pat = atom_len;
  if (next_pat < pat_len &&
      (pat[next_pat] == '*' || pat[next_pat] == '+' || pat[next_pat] == '?')) {
    quant = pat[next_pat];
    ++next_pat;
  }
  if (quant == '*') {
    size_t cur = str_pos;
    for (;;) {
      int m = 0;
      rc = cdd_json_iregexp_branch(pat + next_pat, pat_len - next_pat, str,
                                   str_len, cur, anchor_end, &m);
      if (m) {
        *out_matched = 1;
        return rc;
      }
      if (cur >= str_len)
        return rc;
      rc = cdd_json_iregexp_atom(pat, atom_len, (unsigned char)str[cur], &m);
      if (!m)
        return rc;
      ++cur;
    }
  }
  if (quant == '+') {
    size_t cur = str_pos;
    int m_atom = 0;
    if (cur >= str_len)
      return CDD_C_SUCCESS;
    rc = cdd_json_iregexp_atom(pat, atom_len, (unsigned char)str[cur], &m_atom);
    if (!m_atom)
      return rc;
    ++cur;
    for (;;) {
      int m = 0;
      rc = cdd_json_iregexp_branch(pat + next_pat, pat_len - next_pat, str,
                                   str_len, cur, anchor_end, &m);
      if (m) {
        *out_matched = 1;
        return rc;
      }
      if (cur >= str_len)
        return rc;
      rc = cdd_json_iregexp_atom(pat, atom_len, (unsigned char)str[cur], &m);
      if (!m)
        return rc;
      ++cur;
    }
  }
  if (quant == '?') {
    int m = 0;
    if (str_pos < str_len) {
      int m_atom = 0;
      rc = cdd_json_iregexp_atom(pat, atom_len, (unsigned char)str[str_pos],
                                 &m_atom);
      if (m_atom) {
        cdd_c_error_t rc_sub =
            cdd_json_iregexp_branch(pat + next_pat, pat_len - next_pat, str,
                                    str_len, str_pos + 1, anchor_end, &m);
        if (m) {
          *out_matched = 1;
          return cdd_c_keep_err(rc, rc_sub);
        }
      }
    }
    return cdd_json_iregexp_branch(pat + next_pat, pat_len - next_pat, str,
                                   str_len, str_pos, anchor_end, out_matched);
  }
  if (str_pos < str_len) {
    int m_atom = 0;
    rc = cdd_json_iregexp_atom(pat, atom_len, (unsigned char)str[str_pos],
                               &m_atom);
    if (m_atom) {
      return cdd_c_keep_err(
          rc, cdd_json_iregexp_branch(pat + next_pat, pat_len - next_pat, str,
                                      str_len, str_pos + 1, anchor_end,
                                      out_matched));
    }
    return rc;
  }
  return CDD_C_SUCCESS;
}

/* Evaluates an RFC 9485 I-Regexp pattern against an input slice. */
cdd_c_error_t cdd_json_iregexp_exec(const char *pat, size_t pat_len,
                                    const char *str, size_t str_len,
                                    size_t str_pos, int anchor_end,
                                    int *out_matched) {
  size_t i = 0;
  size_t seg_start = 0;
  int in_brackets = 0;
  cdd_c_error_t rc;
  *out_matched = 0;
  rc = cdd_json_iregexp_validate(pat, pat_len);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; i <= pat_len; ++i) {
    if (i < pat_len && pat[i] == '\\') {
      ++i;
      continue;
    }
    if (i < pat_len && pat[i] == '[')
      in_brackets = 1;
    else if (i < pat_len && pat[i] == ']')
      in_brackets = 0;
    if (i == pat_len || (!in_brackets && pat[i] == '|')) {
      int m = 0;
      rc = (cdd_c_error_t)((int)rc | (int)cdd_json_iregexp_branch(
                                         pat + seg_start, i - seg_start, str,
                                         str_len, str_pos, anchor_end, &m));
      if (m) {
        *out_matched = 1;
        return rc;
      }
      seg_start = i + 1;
    }
  }
  return rc;
}

/* Searches for any unanchored substring match of an I-Regexp pattern. */
cdd_c_error_t cdd_json_iregexp_search(const char *pat, size_t pat_len,
                                      const char *str, size_t str_len,
                                      int *out_matched) {
  size_t si;
  *out_matched = 0;
  if (pat_len == 0) {
    *out_matched = 1;
    return CDD_C_SUCCESS;
  }
  for (si = 0; si <= str_len; ++si) {
    int m = 0;
    cdd_c_error_t rc =
        cdd_json_iregexp_exec(pat, pat_len, str, str_len, si, 0, &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m) {
      *out_matched = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Removes `key` from `obj` if present, ignoring missing keys.
 *
 * @param[in,out] obj Target JSON_Object.
 * @param[in] key Key to remove.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_merge_patch_remove_opt(JSON_Object *obj,
                                                     const char *key) {
  cdd_c_error_t rc = cdd_json_object_remove(obj, key);
  if (rc == CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies a single RFC 7396 merge-patch property onto `res_obj`.
 *
 * @param[in,out] res_obj Destination JSON_Object.
 * @param[in] key Property name.
 * @param[in] pval Patch property value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_merge_patch_entry(JSON_Object *res_obj,
                                                const char *key,
                                                const JSON_Value *pval) {
  JSON_Value *orig_child = NULL;
  JSON_Value *merged_child = NULL;
  size_t k, klen;
  cdd_c_error_t rc;
  if (pval->type == JSONNull) {
    return cdd_json_merge_patch_remove_opt(res_obj, key);
  }
  klen = strlen(key);
  for (k = 0; k < res_obj->count; ++k) {
    if (res_obj->name_lens[k] == klen &&
        memcmp(res_obj->names[k], key, klen) == 0) {
      orig_child = res_obj->values[k];
      break;
    }
  }
  rc = cdd_json_merge_patch(orig_child, pval, &merged_child);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(res_obj, key, merged_child);
}

cdd_c_error_t cdd_json_merge_patch(const JSON_Value *target,
                                   const JSON_Value *patch, JSON_Value **out) {
  JSON_Value *result = NULL;
  size_t i;
  cdd_c_error_t rc;
  if (!out || !patch)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (patch->type != JSONObject) {
    return cdd_json_value_deep_copy(patch, out);
  }
  if (target && target->type == JSONObject) {
    rc = cdd_json_value_deep_copy(target, &result);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = cdd_json_value_init_object(&result);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (i = 0; i < patch->object_val->count; ++i) {
    rc = cdd_json_merge_patch_entry(result->object_val,
                                    patch->object_val->names[i],
                                    patch->object_val->values[i]);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(result));
    }
  }
  *out = result;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the parent container and final unescaped token of a JSON
 * Pointer for RFC 6902 mutation operations.
 *
 * @param[in] root Root JSON_Value.
 * @param[in] path JSON Pointer string (must start with `/`).
 * @param[out] out_parent Resolved parent container.
 * @param[out] out_token Newly allocated unescaped leaf token.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_patch_resolve_parent(JSON_Value *root,
                                                   const char *path,
                                                   JSON_Value **out_parent,
                                                   char **out_token) {
  const char *last_slash;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  *out_parent = NULL;
  *out_token = NULL;
  last_slash = strrchr(path, '/');
  if (last_slash == path) {
    *out_parent = root;
  } else {
    char *parent_ptr = NULL;
    const JSON_Value *cparent = NULL;
    rc = cdd_json_strndup(path, (size_t)(last_slash - path), &parent_ptr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_pointer_get(root, parent_ptr, &cparent);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_dealloc_free(parent_ptr));
    }
    rc_free = cdd_json_dealloc_free(parent_ptr);
    *out_parent = (JSON_Value *)(size_t)cparent;
  }
  return cdd_c_keep_err(cdd_json_pointer_unescape_strict(
                            last_slash + 1, strlen(last_slash + 1), out_token),
                        rc_free);
}

/**
 * @brief Inserts or replaces `val` at `pointer` in `root`.
 *
 * @param[in,out] root Root JSON_Value.
 * @param[in] pointer JSON Pointer string.
 * @param[in] val Value to insert.
 * @param[in] replace_existing Non-zero to replace existing array element, 0 to
 * insert before.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_pointer_set_internal(JSON_Value *root,
                                                   const char *pointer,
                                                   JSON_Value *val,
                                                   int replace_existing) {
  const char *p;
  JSON_Value *parent = NULL;
  char *token = NULL;
  cdd_c_error_t rc;
  if (!root || !pointer || !val || val->parent != NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  p = pointer;
  if (*p == '#')
    p++;
  if (*p != '/')
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_patch_resolve_parent(root, p, &parent, &token);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (parent->type == JSONObject) {
    rc = cdd_json_object_set_value(parent->object_val, token, val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_pointer_token_free(token));
    }
    return cdd_json_pointer_token_free(token);
  }
  if (parent->type == JSONArray) {
    JSON_Array *arr = parent->array_val;
    char *endp = NULL;
    unsigned long idx;
    cdd_c_error_t rc_tok;
    if (strcmp(token, "-") == 0) {
      rc_tok = cdd_json_pointer_token_free(token);
      return cdd_c_keep_err(cdd_json_array_append_value(arr, val), rc_tok);
    }
    if (token[0] == '\0' || (token[0] == '0' && token[1] != '\0')) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_json_pointer_token_free(token));
    }
    idx = strtoul(token, &endp, 10);
    if (*endp != '\0' || idx > arr->count) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_json_pointer_token_free(token));
    }
    rc_tok = cdd_json_pointer_token_free(token);
    if (replace_existing && idx < arr->count) {
      return cdd_c_keep_err(cdd_json_array_replace_value(arr, (size_t)idx, val),
                            rc_tok);
    }
    return cdd_c_keep_err(cdd_json_array_insert_value(arr, (size_t)idx, val),
                          rc_tok);
  }
  return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                        cdd_json_pointer_token_free(token));
}

cdd_c_error_t cdd_json_pointer_set(JSON_Value *root, const char *pointer,
                                   JSON_Value *val) {
  return cdd_json_pointer_set_internal(root, pointer, val, 1);
}

/**
 * @brief Deep-copies `v_src`, optionally removes `remove_from`, and applies an
 * RFC 6902 `add` operation at `path` (updating `*root_ptr` on empty path, or
 * freeing the copy on error).
 *
 * @param[in,out] root_ptr Pointer to root JSON_Value.
 * @param[in] path Target JSON Pointer.
 * @param[in] v_src Source value to clone and insert.
 * @param[in] remove_from Optional JSON Pointer to remove after cloning `v_src`
 * (or NULL).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_patch_add_path(JSON_Value **root_ptr,
                                             const char *path,
                                             const JSON_Value *v_src,
                                             const char *remove_from) {
  JSON_Value *v_copy = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ign;
  rc = cdd_json_value_deep_copy(v_src, &v_copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (remove_from) {
    rc = cdd_json_pointer_remove(*root_ptr, remove_from);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(v_copy));
    }
  }
  if (path[0] == '\0') {
    rc_ign = cdd_json_value_free(*root_ptr);
    *root_ptr = v_copy;
    return rc_ign;
  }
  rc = cdd_json_pointer_set_internal(*root_ptr, path, v_copy, 0);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(v_copy));
  }
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_pointer_remove(JSON_Value *root, const char *pointer) {
  const char *p;
  JSON_Value *parent = NULL;
  char *token = NULL;
  cdd_c_error_t rc;
  if (!root || !pointer)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  p = pointer;
  if (*p == '#')
    p++;
  if (*p != '/')
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_patch_resolve_parent(root, p, &parent, &token);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (parent->type == JSONObject) {
    rc = cdd_json_object_remove(parent->object_val, token);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_pointer_token_free(token));
    }
    return cdd_json_pointer_token_free(token);
  }
  if (parent->type == JSONArray) {
    char *endp = NULL;
    unsigned long idx;
    cdd_c_error_t rc_tok;
    if (token[0] == '\0' || (token[0] == '0' && token[1] != '\0')) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_json_pointer_token_free(token));
    }
    idx = strtoul(token, &endp, 10);
    if (*endp != '\0' || idx >= parent->array_val->count) {
      return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND,
                            cdd_json_pointer_token_free(token));
    }
    rc_tok = cdd_json_pointer_token_free(token);
    return cdd_c_keep_err(cdd_json_array_remove(parent->array_val, (size_t)idx),
                          rc_tok);
  }
  return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                        cdd_json_pointer_token_free(token));
}

/**
 * @brief Executes a single RFC 6902 patch operation object against `*cur_ptr`.
 *
 * @param[in,out] cur_ptr Pointer to active document root.
 * @param[in] op_val Patch operation object.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_apply_patch_op(JSON_Value **cur_ptr,
                                             const JSON_Value *op_val) {
  const char *op = NULL;
  const char *path = NULL;
  cdd_c_error_t rc;
  if (op_val->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_string(op_val->object_val, "op", &op);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  }
  rc = cdd_json_object_get_string(op_val->object_val, "path", &path);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  }
  if (strcmp(op, "test") == 0) {
    const JSON_Value *target_val = NULL;
    JSON_Value *expected_val = NULL;
    int eq = 0;
    rc = cdd_json_object_get_value(op_val->object_val, "value", &expected_val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_pointer_get(*cur_ptr, path, &target_val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_value_equals(target_val, expected_val, &eq);
    if (!eq) {
      return cdd_c_keep_err(rc, CDD_C_ERROR_INVALID_ARGUMENT);
    }
    return rc;
  }
  if (strcmp(op, "add") == 0 || strcmp(op, "replace") == 0) {
    JSON_Value *v_src = NULL;
    rc = cdd_json_object_get_value(op_val->object_val, "value", &v_src);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    if (strcmp(op, "replace") == 0 && path[0] != '\0') {
      rc = cdd_json_pointer_remove(*cur_ptr, path);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return cdd_json_patch_add_path(cur_ptr, path, v_src, NULL);
  }
  if (strcmp(op, "remove") == 0) {
    return cdd_json_pointer_remove(*cur_ptr, path);
  }
  if (strcmp(op, "copy") == 0 || strcmp(op, "move") == 0) {
    const char *from_path = NULL;
    const JSON_Value *from_val = NULL;
    size_t from_len;
    const char *rem;
    rc = cdd_json_object_get_string(op_val->object_val, "from", &from_path);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    if (strcmp(op, "move") == 0 && from_path[0] == '\0')
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_json_pointer_get(*cur_ptr, from_path, &from_val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    from_len = strlen(from_path);
    if (strcmp(op, "move") == 0 && strncmp(path, from_path, from_len) == 0 &&
        path[from_len] == '/') {
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    rem = (strcmp(op, "move") == 0 && strcmp(from_path, path) != 0) ? from_path
                                                                    : NULL;
    return cdd_json_patch_add_path(cur_ptr, path, from_val, rem);
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

cdd_c_error_t cdd_json_apply_patch(const JSON_Value *doc,
                                   const JSON_Value *patch_arr,
                                   JSON_Value **out) {
  JSON_Value *cur = NULL;
  size_t i;
  cdd_c_error_t rc;
  if (!doc || !patch_arr || !out || patch_arr->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_value_deep_copy(doc, &cur);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < patch_arr->array_val->count; ++i) {
    rc = cdd_json_apply_patch_op(&cur, patch_arr->array_val->items[i]);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(cur));
    }
  }
  *out = cur;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a single RFC 6902 patch operation object (`op`, `path`, and
 * optional deep-copied `value`) to `patch_arr`.
 *
 * @param[in,out] patch_arr Target JSON_Array of patch operations.
 * @param[in] op Operation name (`"add"`, `"remove"`, `"replace"`).
 * @param[in] path JSON Pointer path string.
 * @param[in] val Optional value for `"add"` or `"replace"` (NULL for
 * `"remove"`).
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_diff_emit_op(JSON_Array *patch_arr,
                                           const char *op, const char *path,
                                           const JSON_Value *val) {
  JSON_Value *op_val = NULL;
  cdd_c_error_t rc = cdd_json_value_init_object(&op_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_object_set_string(op_val->object_val, "op", op);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(op_val));
  }
  rc = cdd_json_object_set_string(op_val->object_val, "path", path);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(op_val));
  }
  if (val) {
    JSON_Value *vcopy = NULL;
    rc = cdd_json_value_deep_copy(val, &vcopy);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(op_val));
    }
    rc = cdd_json_object_set_value(op_val->object_val, "value", vcopy);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_json_value_free(vcopy),
                                               cdd_json_value_free(op_val)));
    }
  }
  rc = cdd_json_array_append_value(patch_arr, op_val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(op_val));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Builds a child JSON Pointer path `<base_path>/<escaped_token>`.
 *
 * @param[in] base_path Parent JSON Pointer string (empty string for root).
 * @param[in] token Unescaped child key or index string.
 * @param[out] out_child Newly allocated child JSON Pointer string.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_diff_join_pointer(const char *base_path,
                                                const char *token,
                                                char **out_child) {
  size_t base_len = strlen(base_path);
  size_t tok_len = strlen(token);
  size_t esc_cap = tok_len * 2 + 2;
  char *buf = NULL;
  cdd_c_error_t rc = cdd_json_alloc_fn(base_len + 1 + esc_cap, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (base_len > 0)
    memcpy(buf, base_path, base_len);
  buf[base_len] = '/';
  *out_child = buf;
  return cdd_json_pointer_escape(token, buf + base_len + 1, esc_cap);
}

/**
 * @brief Recursively diffs `src` and `dst` at `base_path`, appending RFC 6902
 * operations to `patch_arr`.
 *
 * @param[in] src Source JSON_Value node.
 * @param[in] dst Target JSON_Value node.
 * @param[in] base_path Current JSON Pointer string.
 * @param[in,out] patch_arr Output JSON_Array of patch operations.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static cdd_c_error_t cdd_json_diff_walk(const JSON_Value *src,
                                        const JSON_Value *dst,
                                        const char *base_path,
                                        JSON_Array *patch_arr) {
  int eq = 0;
  size_t i;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  cdd_c_error_t rc = cdd_json_value_equals(src, dst, &eq);
  if (rc != CDD_C_SUCCESS || eq)
    return rc;

  if (src->type == JSONObject && dst->type == JSONObject) {
    for (i = 0; i < src->object_val->count; ++i) {
      const char *k = src->object_val->names[i];
      JSON_Value *dv = NULL;
      cdd_c_error_t get_rc = cdd_json_object_get_value(dst->object_val, k, &dv);
      if (get_rc != CDD_C_SUCCESS) {
        char *cpath = NULL;
        rc = cdd_json_diff_join_pointer(base_path, k, &cpath);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(get_rc, rc_free));
        }
        rc = cdd_json_diff_emit_op(patch_arr, "remove", cpath, NULL);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath)));
        }
        rc_free =
            (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
      }
    }
    for (i = 0; i < dst->object_val->count; ++i) {
      const char *k = dst->object_val->names[i];
      const JSON_Value *dv = dst->object_val->values[i];
      JSON_Value *sv = NULL;
      char *cpath = NULL;
      cdd_c_error_t get_rc;
      rc = cdd_json_diff_join_pointer(base_path, k, &cpath);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      get_rc = cdd_json_object_get_value(src->object_val, k, &sv);
      if (get_rc != CDD_C_SUCCESS) {
        rc = cdd_json_diff_emit_op(patch_arr, "add", cpath, dv);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(
                      get_rc,
                      cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath))));
        }
        rc_free =
            (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
      } else {
        rc = cdd_json_diff_walk(sv, dv, cpath, patch_arr);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath)));
        }
        rc_free =
            (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
      }
    }
    return rc_free;
  }

  if (src->type == JSONArray && dst->type == JSONArray) {
    size_t scnt = src->array_val->count;
    size_t dcnt = dst->array_val->count;
    size_t common = scnt < dcnt ? scnt : dcnt;
    char ibuf[32];
    for (i = 0; i < common; ++i) {
      char *cpath = NULL;
#if defined(_MSC_VER)
      sprintf_s(ibuf, sizeof(ibuf), "%lu", (unsigned long)i);
#else
      sprintf(ibuf, "%lu", (unsigned long)i);
#endif
      rc = cdd_json_diff_join_pointer(base_path, ibuf, &cpath);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      rc = cdd_json_diff_walk(src->array_val->items[i],
                              dst->array_val->items[i], cpath, patch_arr);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath)));
      }
      rc_free =
          (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
    }
    if (dcnt > scnt) {
      char *cpath = NULL;
      rc = cdd_json_diff_join_pointer(base_path, "-", &cpath);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      for (i = scnt; i < dcnt; ++i) {
        rc = cdd_json_diff_emit_op(patch_arr, "add", cpath,
                                   dst->array_val->items[i]);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath)));
        }
      }
      rc_free =
          (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
    } else if (scnt > dcnt) {
      for (i = scnt; i > dcnt; --i) {
        char *cpath = NULL;
#if defined(_MSC_VER)
        sprintf_s(ibuf, sizeof(ibuf), "%lu", (unsigned long)(i - 1));
#else
        sprintf(ibuf, "%lu", (unsigned long)(i - 1));
#endif
        rc = cdd_json_diff_join_pointer(base_path, ibuf, &cpath);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        rc = cdd_json_diff_emit_op(patch_arr, "remove", cpath, NULL);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_dealloc_free(cpath)));
        }
        rc_free =
            (cdd_c_error_t)((int)rc_free | (int)cdd_json_dealloc_free(cpath));
      }
    }
    return rc_free;
  }

  return cdd_json_diff_emit_op(patch_arr, "replace", base_path, dst);
}

cdd_c_error_t cdd_json_diff_patch(const JSON_Value *src, const JSON_Value *dst,
                                  JSON_Value **out_patch) {
  JSON_Value *patch_val = NULL;
  cdd_c_error_t rc;
  if (!out_patch)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_patch = NULL;
  if (!src || !dst)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_array(&patch_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_diff_walk(src, dst, "", patch_val->array_val);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc | (int)cdd_json_value_free(patch_val));
  }
  *out_patch = patch_val;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `instance` matches a single JSON Schema `"type"` keyword
 * string (`"null"`, `"boolean"`, `"object"`, `"array"`, `"number"`,
 * `"integer"`, `"string"`).
 *
 * @param[in] tname Type name string.
 * @param[in] instance Instance node.
 * @param[out] out_matches 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_schema_match_type(const char *tname,
                                                const JSON_Value *instance,
                                                int *out_matches) {
  *out_matches = 0;
  if (strcmp(tname, "null") == 0) {
    *out_matches = (instance->type == JSONNull);
  } else if (strcmp(tname, "boolean") == 0) {
    *out_matches = (instance->type == JSONBoolean);
  } else if (strcmp(tname, "object") == 0) {
    *out_matches = (instance->type == JSONObject);
  } else if (strcmp(tname, "array") == 0) {
    *out_matches = (instance->type == JSONArray);
  } else if (strcmp(tname, "string") == 0) {
    *out_matches = (instance->type == JSONString);
  } else if (strcmp(tname, "number") == 0) {
    *out_matches = (instance->type == JSONNumber);
  } else if (strcmp(tname, "integer") == 0) {
    if (instance->type == JSONNumber) {
      if (instance->num_kind != 0 ||
          (double)(int64_t)instance->number_val == instance->number_val) {
        *out_matches = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t
cdd_json_schema_validate_with_root(const JSON_Value *root_schema,
                                   const JSON_Value *schema,
                                   const JSON_Value *instance);

/**
 * @brief Validates the `"type"` keyword value (`JSONString` or `JSONArray` of
 * strings) against `instance`.
 *
 * @param[in] kw `"type"` keyword value.
 * @param[in] instance Instance node.
 * @return CDD_C_SUCCESS if matched, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t cdd_json_schema_match_type_kw(const JSON_Value *kw,
                                                   const JSON_Value *instance) {
  int m = 0;
  size_t i;
  cdd_c_error_t rc;
  if (kw->type == JSONString) {
    rc = cdd_json_schema_match_type(kw->string_val, instance, &m);
    if (!m) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    return rc;
  }
  if (kw->type == JSONArray) {
    for (i = 0; i < kw->array_val->count; ++i) {
      const JSON_Value *titem = kw->array_val->items[i];
      if (titem->type == JSONString) {
        rc = cdd_json_schema_match_type(titem->string_val, instance, &m);
        if (m)
          return rc;
      }
    }
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Validates the `"enum"` keyword array against `instance`.
 *
 * @param[in] kw `"enum"` keyword value.
 * @param[in] instance Instance node.
 * @return CDD_C_SUCCESS if matched, or error code.
 */
static cdd_c_error_t cdd_json_schema_match_enum_kw(const JSON_Value *kw,
                                                   const JSON_Value *instance) {
  size_t i;
  if (kw->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < kw->array_val->count; ++i) {
    int eq = 0;
    cdd_c_error_t rc =
        cdd_json_value_equals(instance, kw->array_val->items[i], &eq);
    if (eq)
      return rc;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Checks if any `"allOf"` subschema object defines `ikey` inside its
 * `"properties"` map.
 *
 * @param[in] sobj Parent schema object.
 * @param[in] ikey Instance property name.
 * @param[out] out_has Receives 1 if declared in an `"allOf"` subschema, 0
 * otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_schema_allof_has_prop(const JSON_Object *sobj,
                                                    const char *ikey,
                                                    int *out_has) {
  JSON_Array *all_of_arr = NULL;
  size_t ai;
  cdd_c_error_t rc;
  *out_has = 0;
  rc = cdd_json_object_get_array(sobj, "allOf", &all_of_arr);
  if (rc == CDD_C_SUCCESS) {
    for (ai = 0; ai < all_of_arr->count; ++ai) {
      const JSON_Value *sub_s = all_of_arr->items[ai];
      if (sub_s->type == JSONObject) {
        JSON_Object *sub_props = NULL;
        cdd_c_error_t sp_rc = cdd_json_object_get_object(
            sub_s->object_val, "properties", &sub_props);
        if (sp_rc == CDD_C_SUCCESS) {
          JSON_Value *sub_p = NULL;
          cdd_c_error_t p_rc =
              cdd_json_object_get_value(sub_props, ikey, &sub_p);
          if (p_rc == CDD_C_SUCCESS) {
            *out_has = 1;
            return cdd_c_keep_err(rc, cdd_c_keep_err(sp_rc, p_rc));
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates `"anyOf"` subschemas against `instance`.
 *
 * @param[in] root_schema Root schema document.
 * @param[in] kw `"anyOf"` keyword value.
 * @param[in] instance Instance node.
 * @return CDD_C_SUCCESS if at least one subschema validates, or
 * CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t cdd_json_schema_match_anyof(const JSON_Value *root_schema,
                                                 const JSON_Value *kw,
                                                 const JSON_Value *instance) {
  size_t i;
  if (kw->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < kw->array_val->count; ++i) {
    cdd_c_error_t rc = cdd_json_schema_validate_with_root(
        root_schema, kw->array_val->items[i], instance);
    if (rc == CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Validates `"oneOf"` subschemas against `instance`.
 *
 * @param[in] root_schema Root schema document.
 * @param[in] kw `"oneOf"` keyword value.
 * @param[in] instance Instance node.
 * @return CDD_C_SUCCESS if exactly one subschema validates, or
 * CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t cdd_json_schema_match_oneof(const JSON_Value *root_schema,
                                                 const JSON_Value *kw,
                                                 const JSON_Value *instance) {
  size_t i;
  size_t ok_cnt = 0;
  if (kw->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < kw->array_val->count; ++i) {
    cdd_c_error_t rc = cdd_json_schema_validate_with_root(
        root_schema, kw->array_val->items[i], instance);
    if (rc == CDD_C_SUCCESS) {
      ++ok_cnt;
      if (ok_cnt > 1) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
      }
    }
  }
  return (ok_cnt == 1) ? CDD_C_SUCCESS : CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Internal recursive JSON Schema Draft 2020-12 validator carrying the
 * root schema document for `$ref` resolution.
 *
 * @param[in] root_schema Top-level root schema document.
 * @param[in] schema Current subschema node.
 * @param[in] instance Instance node to validate.
 * @return CDD_C_SUCCESS if valid, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t
cdd_json_schema_validate_with_root(const JSON_Value *root_schema,
                                   const JSON_Value *schema,
                                   const JSON_Value *instance) {
  const JSON_Object *sobj;
  JSON_Value *kw = NULL;
  const char *ref_str = NULL;
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;

  if (!schema || !instance)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (schema->type == JSONBoolean) {
    return schema->boolean_val ? CDD_C_SUCCESS : CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (schema->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  sobj = schema->object_val;

  /* 0. "$ref" (local JSON Pointer against root_schema) */
  rc = cdd_json_object_get_string(sobj, "$ref", &ref_str);
  if (rc == CDD_C_SUCCESS) {
    const JSON_Value *target_schema = NULL;
    cdd_c_error_t ref_rc;
    if (strcmp(ref_str, "#") == 0) {
      target_schema = root_schema;
    } else if (ref_str[0] == '#' && ref_str[1] == '/') {
      ref_rc = cdd_json_pointer_get(root_schema, ref_str + 1, &target_schema);
      if (ref_rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                              cdd_c_keep_err(rc, ref_rc));
      }
    } else {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    ref_rc = cdd_json_schema_validate_with_root(root_schema, target_schema,
                                                instance);
    if (ref_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(ref_rc, rc);
    }
  }

  /* 1. "type" (string or array of strings) */
  rc = cdd_json_object_get_value(sobj, "type", &kw);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t mt_rc = cdd_json_schema_match_type_kw(kw, instance);
    if (mt_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(mt_rc, rc);
    }
  }

  /* 2. "const" */
  rc = cdd_json_object_get_value(sobj, "const", &kw);
  if (rc == CDD_C_SUCCESS) {
    int eq = 0;
    cdd_c_error_t eq_rc = cdd_json_value_equals(instance, kw, &eq);
    if (!eq) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_c_keep_err(rc, eq_rc));
    }
  }

  /* 3. "enum" */
  rc = cdd_json_object_get_value(sobj, "enum", &kw);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t en_rc = cdd_json_schema_match_enum_kw(kw, instance);
    if (en_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(en_rc, rc);
    }
  }

  /* 4. Numeric constraints */
  if (instance->type == JSONNumber) {
    double v = instance->number_val;
    double lim = 0.0;
    rc = cdd_json_object_get_number(sobj, "minimum", &lim);
    if (rc == CDD_C_SUCCESS && v < lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "maximum", &lim);
    if (rc == CDD_C_SUCCESS && v > lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "exclusiveMinimum", &lim);
    if (rc == CDD_C_SUCCESS && v <= lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "exclusiveMaximum", &lim);
    if (rc == CDD_C_SUCCESS && v >= lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "multipleOf", &lim);
    if (rc == CDD_C_SUCCESS) {
      double q, r_rem;
      if (lim <= 0.0) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
      }
      q = v / lim;
      r_rem = q - (double)(int64_t)(q >= 0.0 ? (q + 0.5) : (q - 0.5));
      if (r_rem < -1e-9 || r_rem > 1e-9) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
      }
    }
  }

  /* 5. String constraints */
  if (instance->type == JSONString) {
    double lim = 0.0;
    const char *pat = NULL;
    const char *c_enc = NULL;
    const char *c_mt = NULL;
    rc = cdd_json_object_get_number(sobj, "minLength", &lim);
    if (rc == CDD_C_SUCCESS && (double)instance->string_len < lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "maxLength", &lim);
    if (rc == CDD_C_SUCCESS && (double)instance->string_len > lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_string(sobj, "pattern", &pat);
    if (rc == CDD_C_SUCCESS) {
      int matched = 0;
      cdd_c_error_t pat_rc =
          cdd_json_iregexp_search(pat, strlen(pat), instance->string_val,
                                  instance->string_len, &matched);
      if (pat_rc != CDD_C_SUCCESS || !matched) {
        return cdd_c_keep_err(pat_rc,
                              cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc));
      }
    }
    rc = cdd_json_object_get_string(sobj, "contentEncoding", &c_enc);
    if (rc == CDD_C_SUCCESS) {
      size_t si;
      int is_url = (strcmp(c_enc, "base64url") == 0);
      if (strcmp(c_enc, "base64") == 0 || is_url) {
        if (!is_url && (instance->string_len % 4) != 0) {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
        }
        for (si = 0; si < instance->string_len; ++si) {
          char ch = instance->string_val[si];
          int valid_ch = ((ch >= 'A' && ch <= 'Z') ||
                          (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'));
          if (is_url) {
            valid_ch = valid_ch || (ch == '-' || ch == '_' || ch == '=');
          } else {
            valid_ch = valid_ch || (ch == '+' || ch == '/' || ch == '=');
          }
          if (!valid_ch) {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
          }
        }
      } else {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
      }
    }
    rc = cdd_json_object_get_string(sobj, "contentMediaType", &c_mt);
    if (rc == CDD_C_SUCCESS) {
      if (strcmp(c_mt, "application/json") == 0) {
        JSON_Value *parsed_content = NULL;
        cdd_c_error_t p_rc = cdd_json_parse_buffer(
            instance->string_val, instance->string_len, &parsed_content);
        if (p_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                cdd_c_keep_err(rc, p_rc));
        }
        rc_ign = cdd_json_value_free(parsed_content);
      }
    }
  }

  /* 6. Array constraints */
  if (instance->type == JSONArray) {
    double lim = 0.0;
    size_t prefix_cnt = 0;
    int items_evaluated = 0;
    int uniq = 0;
    JSON_Array *pitems = NULL;
    JSON_Value *uneval_items = NULL;
    rc = cdd_json_object_get_number(sobj, "minItems", &lim);
    if (rc == CDD_C_SUCCESS && (double)instance->array_val->count < lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_number(sobj, "maxItems", &lim);
    if (rc == CDD_C_SUCCESS && (double)instance->array_val->count > lim) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    rc = cdd_json_object_get_boolean(sobj, "uniqueItems", &uniq);
    if (rc == CDD_C_SUCCESS && uniq) {
      size_t j;
      for (i = 0; i < instance->array_val->count; ++i) {
        for (j = i + 1; j < instance->array_val->count; ++j) {
          int eq = 0;
          cdd_c_error_t eq_rc =
              cdd_json_value_equals(instance->array_val->items[i],
                                    instance->array_val->items[j], &eq);
          if (eq_rc != CDD_C_SUCCESS || eq) {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                  cdd_c_keep_err(rc, eq_rc));
          }
        }
      }
    }
    rc = cdd_json_object_get_array(sobj, "prefixItems", &pitems);
    if (rc == CDD_C_SUCCESS) {
      prefix_cnt = pitems->count;
      for (i = 0; i < prefix_cnt && i < instance->array_val->count; ++i) {
        cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
            root_schema, pitems->items[i], instance->array_val->items[i]);
        if (sub_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(sub_rc, rc);
        }
      }
    }
    rc = cdd_json_object_get_value(sobj, "items", &kw);
    if (rc == CDD_C_SUCCESS) {
      items_evaluated = 1;
      for (i = prefix_cnt; i < instance->array_val->count; ++i) {
        cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
            root_schema, kw, instance->array_val->items[i]);
        if (sub_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(sub_rc, rc);
        }
      }
    }
    if (!items_evaluated) {
      rc = cdd_json_object_get_value(sobj, "unevaluatedItems", &uneval_items);
      if (rc == CDD_C_SUCCESS) {
        for (i = prefix_cnt; i < instance->array_val->count; ++i) {
          cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
              root_schema, uneval_items, instance->array_val->items[i]);
          if (sub_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(sub_rc, rc);
          }
        }
      }
    }
  }

  /* 7. Object constraints */
  if (instance->type == JSONObject) {
    JSON_Array *req_arr = NULL;
    JSON_Object *props_obj = NULL;
    JSON_Object *pat_props_obj = NULL;
    JSON_Value *addl_val = NULL;
    JSON_Value *uneval_props = NULL;
    JSON_Value *pnames_val = NULL;
    JSON_Object *dep_req_obj = NULL;
    JSON_Object *dep_sch_obj = NULL;
    rc = cdd_json_object_get_array(sobj, "required", &req_arr);
    if (rc == CDD_C_SUCCESS) {
      for (i = 0; i < req_arr->count; ++i) {
        const char *rkey = NULL;
        JSON_Value *child = NULL;
        cdd_c_error_t r_rc = cdd_json_array_get_string(req_arr, i, &rkey);
        if (r_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                cdd_c_keep_err(rc, r_rc));
        }
        r_rc = cdd_json_object_get_value(instance->object_val, rkey, &child);
        if (r_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                cdd_c_keep_err(rc, r_rc));
        }
      }
    }
    rc = cdd_json_object_get_value(sobj, "propertyNames", &pnames_val);
    if (rc == CDD_C_SUCCESS) {
      for (i = 0; i < instance->object_val->count; ++i) {
        JSON_Value k_val;
        cdd_c_error_t sub_rc;
        memset(&k_val, 0, sizeof(k_val));
        k_val.type = JSONString;
        k_val.string_val = instance->object_val->names[i];
        k_val.string_len = instance->object_val->name_lens[i];
        sub_rc =
            cdd_json_schema_validate_with_root(root_schema, pnames_val, &k_val);
        if (sub_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(sub_rc, rc);
        }
      }
    }
    rc = cdd_json_object_get_object(sobj, "dependentRequired", &dep_req_obj);
    if (rc == CDD_C_SUCCESS) {
      for (i = 0; i < dep_req_obj->count; ++i) {
        const char *dkey = dep_req_obj->names[i];
        JSON_Value *present_v = NULL;
        cdd_c_error_t p_rc =
            cdd_json_object_get_value(instance->object_val, dkey, &present_v);
        if (p_rc == CDD_C_SUCCESS) {
          const JSON_Value *darr_v = dep_req_obj->values[i];
          size_t di;
          if (darr_v->type != JSONArray) {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                  cdd_c_keep_err(rc, p_rc));
          }
          for (di = 0; di < darr_v->array_val->count; ++di) {
            const char *req_k = NULL;
            JSON_Value *dep_child = NULL;
            cdd_c_error_t dr_rc =
                cdd_json_array_get_string(darr_v->array_val, di, &req_k);
            if (dr_rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                    cdd_c_keep_err(rc, dr_rc));
            }
            dr_rc = cdd_json_object_get_value(instance->object_val, req_k,
                                              &dep_child);
            if (dr_rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                    cdd_c_keep_err(rc, dr_rc));
            }
          }
        }
      }
    }
    rc = cdd_json_object_get_object(sobj, "dependentSchemas", &dep_sch_obj);
    if (rc == CDD_C_SUCCESS) {
      for (i = 0; i < dep_sch_obj->count; ++i) {
        const char *dkey = dep_sch_obj->names[i];
        JSON_Value *present_v = NULL;
        cdd_c_error_t p_rc =
            cdd_json_object_get_value(instance->object_val, dkey, &present_v);
        if (p_rc == CDD_C_SUCCESS) {
          cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
              root_schema, dep_sch_obj->values[i], instance);
          if (sub_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(sub_rc, cdd_c_keep_err(rc, p_rc));
          }
        }
      }
    }
    for (i = 0; i < instance->object_val->count; ++i) {
      const char *ikey = instance->object_val->names[i];
      size_t ikey_len = instance->object_val->name_lens[i];
      const JSON_Value *ival = instance->object_val->values[i];
      JSON_Value *pschema = NULL;
      int prop_eval = 0;
      rc = cdd_json_object_get_object(sobj, "properties", &props_obj);
      if (rc == CDD_C_SUCCESS) {
        cdd_c_error_t p_rc =
            cdd_json_object_get_value(props_obj, ikey, &pschema);
        if (p_rc == CDD_C_SUCCESS) {
          cdd_c_error_t sub_rc;
          prop_eval = 1;
          sub_rc =
              cdd_json_schema_validate_with_root(root_schema, pschema, ival);
          if (sub_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(sub_rc, cdd_c_keep_err(rc, p_rc));
          }
        }
      }
      rc =
          cdd_json_object_get_object(sobj, "patternProperties", &pat_props_obj);
      if (rc == CDD_C_SUCCESS) {
        size_t pi;
        for (pi = 0; pi < pat_props_obj->count; ++pi) {
          const char *ppat = pat_props_obj->names[pi];
          size_t pplen = pat_props_obj->name_lens[pi];
          int pmatched = 0;
          cdd_c_error_t pm_rc =
              cdd_json_iregexp_search(ppat, pplen, ikey, ikey_len, &pmatched);
          if (pm_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(pm_rc, rc);
          }
          if (pmatched) {
            cdd_c_error_t sub_rc;
            prop_eval = 1;
            sub_rc = cdd_json_schema_validate_with_root(
                root_schema, pat_props_obj->values[pi], ival);
            if (sub_rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(sub_rc, rc);
            }
          }
        }
      }
      if (!prop_eval) {
        rc = cdd_json_object_get_value(sobj, "additionalProperties", &addl_val);
        if (rc == CDD_C_SUCCESS) {
          cdd_c_error_t sub_rc =
              cdd_json_schema_validate_with_root(root_schema, addl_val, ival);
          if (sub_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(sub_rc, rc);
          }
        } else {
          rc = cdd_json_object_get_value(sobj, "unevaluatedProperties",
                                         &uneval_props);
          if (rc == CDD_C_SUCCESS) {
            int sub_eval = 0;
            cdd_c_error_t ao_rc =
                cdd_json_schema_allof_has_prop(sobj, ikey, &sub_eval);
            if (!sub_eval) {
              cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
                  root_schema, uneval_props, ival);
              if (sub_rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(sub_rc, cdd_c_keep_err(rc, ao_rc));
              }
            }
          }
        }
      }
    }
  }

  /* 8. Conditional keywords ("if", "then", "else") */
  rc = cdd_json_object_get_value(sobj, "if", &kw);
  if (rc == CDD_C_SUCCESS) {
    JSON_Value *branch_kw = NULL;
    cdd_c_error_t if_rc =
        cdd_json_schema_validate_with_root(root_schema, kw, instance);
    if (if_rc == CDD_C_SUCCESS) {
      cdd_c_error_t th_rc = cdd_json_object_get_value(sobj, "then", &branch_kw);
      if (th_rc == CDD_C_SUCCESS) {
        cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
            root_schema, branch_kw, instance);
        if (sub_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              sub_rc, cdd_c_keep_err(rc, cdd_c_keep_err(if_rc, th_rc)));
        }
      }
    } else {
      cdd_c_error_t el_rc = cdd_json_object_get_value(sobj, "else", &branch_kw);
      if (el_rc == CDD_C_SUCCESS) {
        cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
            root_schema, branch_kw, instance);
        if (sub_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(sub_rc, cdd_c_keep_err(rc, el_rc));
        }
      }
    }
  }

  /* 9. Composition keywords ("allOf", "anyOf", "oneOf", "not") */
  rc = cdd_json_object_get_value(sobj, "allOf", &kw);
  if (rc == CDD_C_SUCCESS) {
    if (kw->type != JSONArray) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
    }
    for (i = 0; i < kw->array_val->count; ++i) {
      cdd_c_error_t sub_rc = cdd_json_schema_validate_with_root(
          root_schema, kw->array_val->items[i], instance);
      if (sub_rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(sub_rc, rc);
      }
    }
  }
  rc = cdd_json_object_get_value(sobj, "anyOf", &kw);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t ao_rc =
        cdd_json_schema_match_anyof(root_schema, kw, instance);
    if (ao_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(ao_rc, rc);
    }
  }
  rc = cdd_json_object_get_value(sobj, "oneOf", &kw);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t oo_rc =
        cdd_json_schema_match_oneof(root_schema, kw, instance);
    if (oo_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(oo_rc, rc);
    }
  }
  rc = cdd_json_object_get_value(sobj, "not", &kw);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t sub_rc =
        cdd_json_schema_validate_with_root(root_schema, kw, instance);
    if (sub_rc == CDD_C_SUCCESS) {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_c_keep_err(rc, sub_rc));
    }
  }

  return rc_ign;
}

cdd_c_error_t cdd_json_schema_validate(const JSON_Value *schema,
                                       const JSON_Value *instance) {
  return cdd_json_schema_validate_with_root(schema, schema, instance);
}
