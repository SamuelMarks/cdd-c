/**
 * @file json_dom_serialize.c
 * @brief Compact, pretty-printed, RFC 8785 Canonical JSON (JCS), and NDJSON
 * serializers.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_dom_internal.h"
/* clang-format on */

/* --- Serializer --- */

/**
 * @brief Appends n bytes to a serialization buffer using g_json_malloc.
 *
 * @param[in,out] b Buffer.
 * @param[in] s Source bytes.
 * @param[in] n Byte length.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_ser_append(struct cdd_json_ser_buf *b,
                                         const char *s, size_t n) {
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  if (b->fp) {
    if (fwrite(s, 1, n, b->fp) != n) {
      b->err = CDD_C_ERROR_IO;
      return b->err;
    }
    b->len += n;
    return CDD_C_SUCCESS;
  }
  if (b->len + n + 1 > b->cap) {
    size_t ncap = b->cap * 2 + n + 256;
    char *nbuf = NULL;
    cdd_c_error_t rc = cdd_json_alloc_fn(ncap, (void **)&nbuf);
    if (rc != CDD_C_SUCCESS) {
      b->err = rc;
      return rc;
    }
    if (b->len > 0) {
      memcpy(nbuf, b->data, b->len);
      rc_free = cdd_json_dealloc_free(b->data);
    }
    b->data = nbuf;
    b->cap = ncap;
  }
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = 0;
  return cdd_c_keep_err(b->err, rc_free);
}

/**
 * @brief Decodes the next UTF-16 code unit from a UTF-8 byte sequence for
 * RFC 8785 §3.2.3 key ordering.
 *
 * @param[in] s UTF-8 string bytes.
 * @param[in] len Total byte length of `s`.
 * @param[in,out] pos Current byte offset in `s`.
 * @param[in,out] pending_low Pending low surrogate (0 if none).
 * @return Next 16-bit UTF-16 code unit.
 */
static int sort_next_utf16_unit(const char *s, size_t len, size_t *pos,
                                unsigned int *pending_low) {
  unsigned char b0;
  unsigned int cp;
  if (*pending_low != 0) {
    unsigned int low = *pending_low;
    *pending_low = 0;
    return (int)low;
  }
  b0 = (unsigned char)s[*pos];
  if (b0 < 0x80) {
    (*pos) += 1;
    return (int)b0;
  }
  if ((b0 & 0xE0) == 0xC0 && *pos + 1 < len) {
    cp = ((unsigned int)(b0 & 0x1F) << 6) |
         (unsigned int)((unsigned char)s[*pos + 1] & 0x3F);
    (*pos) += 2;
    return (int)cp;
  }
  if ((b0 & 0xF0) == 0xE0 && *pos + 2 < len) {
    cp = ((unsigned int)(b0 & 0x0F) << 12) |
         ((unsigned int)((unsigned char)s[*pos + 1] & 0x3F) << 6) |
         (unsigned int)((unsigned char)s[*pos + 2] & 0x3F);
    (*pos) += 3;
    return (int)cp;
  }
  if ((b0 & 0xF8) == 0xF0 && *pos + 3 < len) {
    cp = ((unsigned int)(b0 & 0x07) << 18) |
         ((unsigned int)((unsigned char)s[*pos + 1] & 0x3F) << 12) |
         ((unsigned int)((unsigned char)s[*pos + 2] & 0x3F) << 6) |
         (unsigned int)((unsigned char)s[*pos + 3] & 0x3F);
    (*pos) += 4;
    cp -= 0x10000;
    *pending_low = 0xDC00u + (cp & 0x3FFu);
    return (int)(0xD800u + (cp >> 10));
  }
  (*pos) += 1;
  return (int)b0;
}

/**
 * @brief Compares two UTF-8 strings by their UTF-16 code unit sequences per
 * RFC 8785 §3.2.3.
 *
 * @param[in] a First string.
 * @param[in] la Byte length of `a`.
 * @param[in] b Second string.
 * @param[in] lb Byte length of `b`.
 * @return Negative if `a < b`, positive if `a > b`.
 */
static int cdd_json_utf16_keys_cmp(const char *a, size_t la, const char *b,
                                   size_t lb) {
  size_t pa = 0, pb = 0;
  unsigned int low_a = 0, low_b = 0;
  for (;;) {
    int ua, ub;
    if (pa >= la && low_a == 0) {
      return -1;
    }
    if (pb >= lb && low_b == 0) {
      return 1;
    }
    ua = sort_next_utf16_unit(a, la, &pa, &low_a);
    ub = sort_next_utf16_unit(b, lb, &pb, &low_b);
    if (ua != ub) {
      return (ua < ub) ? -1 : 1;
    }
  }
}

/**
 * @brief Formats and appends a `JSONNumber` value according to RFC 8785
 * §3.2.2.3 (ECMAScript Number::toString canonicalization).
 *
 * @param[in] val JSONNumber value.
 * @param[in,out] b Output serialization buffer.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_ser_canonical_number(const JSON_Value *val,
                                                   struct cdd_json_ser_buf *b) {
  char nbuf[64];
  char *e_ptr;
  uint64_t max_safe = (((uint64_t)1u) << 53) - 1u;
  int64_t max_safe_s = (int64_t)max_safe;
  if (val->number_val == 0.0) {
    return cdd_json_ser_append(b, "0", 1);
  }
  if (val->num_kind == 1 && val->int64_val >= -max_safe_s &&
      val->int64_val <= max_safe_s) {
    char rev[32];
    size_t rlen = 0;
    size_t pos = 0;
    uint64_t uval = (val->int64_val < 0)
                        ? (uint64_t)(-(val->int64_val + 1)) + 1u
                        : (uint64_t)val->int64_val;
    while (uval > 0) {
      rev[rlen++] = (char)('0' + (int)(uval % 10u));
      uval /= 10u;
    }
    if (val->int64_val < 0)
      nbuf[pos++] = '-';
    while (rlen > 0) {
      nbuf[pos++] = rev[--rlen];
    }
    nbuf[pos] = '\0';
    return cdd_json_ser_append(b, nbuf, pos);
  }
#if defined(_MSC_VER)
  sprintf_s(nbuf, sizeof(nbuf), "%.15g", val->number_val);
#else
  sprintf(nbuf, "%.15g", val->number_val);
#endif
  if (strtod(nbuf, NULL) != val->number_val) {
#if defined(_MSC_VER)
    sprintf_s(nbuf, sizeof(nbuf), "%.17g", val->number_val);
#else
    sprintf(nbuf, "%.17g", val->number_val);
#endif
  }
  e_ptr = strchr(nbuf, 'e');
  if (e_ptr) {
    char *exp_p = e_ptr + 2;
    while (*exp_p == '0') {
      memmove(exp_p, exp_p + 1, strlen(exp_p));
    }
  }
  return cdd_json_ser_append(b, nbuf, strlen(nbuf));
}

/**
 * @brief Appends an indentation prefix of 4 * level spaces.
 *
 * @param[in,out] b Buffer.
 * @param[in] level Indentation depth.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_ser_indent(struct cdd_json_ser_buf *b,
                                         size_t level) {
  size_t i;
  for (i = 0; i < level; ++i) {
    cdd_c_error_t rc = cdd_json_ser_append(b, "    ", 4);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return b->err;
}

/**
 * @brief Appends an escaped JSON string literal of explicit byte length
 * (including quotes) to b.
 *
 * @param[in,out] b Buffer.
 * @param[in] s String bytes to escape.
 * @param[in] len Explicit byte length of s.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_ser_string_len(struct cdd_json_ser_buf *b,
                                             const char *s, size_t len) {
  size_t i;
  cdd_c_error_t rc;
  static const char k_quote[1] = {34};
  static const char k_esc_quote[2] = {92, 34};
  static const char k_esc_bs[2] = {92, 92};
  static const char k_esc_slash[2] = {92, 47};
  static const char k_esc_b[2] = {92, 98};
  static const char k_esc_f[2] = {92, 102};
  static const char k_esc_n[2] = {92, 110};
  static const char k_esc_r[2] = {92, 114};
  static const char k_esc_t[2] = {92, 116};
  rc = cdd_json_ser_append(b, k_quote, 1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; i < len; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == 34) {
      rc = cdd_json_ser_append(b, k_esc_quote, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 92) {
      rc = cdd_json_ser_append(b, k_esc_bs, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 47) {
      rc = cdd_json_ser_append(b, k_esc_slash, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 8) {
      rc = cdd_json_ser_append(b, k_esc_b, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 12) {
      rc = cdd_json_ser_append(b, k_esc_f, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 10) {
      rc = cdd_json_ser_append(b, k_esc_n, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 13) {
      rc = cdd_json_ser_append(b, k_esc_r, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c == 9) {
      rc = cdd_json_ser_append(b, k_esc_t, 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (c < 0x20) {
      static const char k_hex_digits[] = "0123456789abcdef";
      char uhex[6];
      uhex[0] = 92;
      uhex[1] = 117;
      uhex[2] = '0';
      uhex[3] = '0';
      uhex[4] = k_hex_digits[(c >> 4) & 0x0F];
      uhex[5] = k_hex_digits[c & 0x0F];
      rc = cdd_json_ser_append(b, uhex, 6);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      char ch = (char)c;
      rc = cdd_json_ser_append(b, &ch, 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return cdd_json_ser_append(b, k_quote, 1);
}

/**
 * @brief Serializes a JSONNumber leaf value into `b` using a leaf stack frame
 * so recursive `cdd_json_ser_value` frames stay compact under ASan.
 *
 * @param[in] val JSONNumber value to serialize.
 * @param[in,out] b Output serialization buffer.
 * @param[in] canonical Non-zero for RFC 8785 canonical number formatting.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_ser_number(const JSON_Value *val,
                                         struct cdd_json_ser_buf *b,
                                         int canonical) {
  char nbuf[64];
  if (canonical) {
    return cdd_json_ser_canonical_number(val, b);
  }
  if (val->raw_num_str) {
    return cdd_json_ser_append(b, val->raw_num_str, strlen(val->raw_num_str));
  }
#if defined(_MSC_VER)
  sprintf_s(nbuf, sizeof(nbuf), "%1.17g", val->number_val);
#else
  sprintf(nbuf, "%1.17g", val->number_val);
#endif
  return cdd_json_ser_append(b, nbuf, strlen(nbuf));
}

/**
 * @brief Explicit worklist frame for iterative JSON serialization.
 */
struct cdd_json_ser_frame {
  /** @brief Value being serialized at this nesting level. */
  const JSON_Value *val;
  /** @brief Next child index to emit for arrays/objects. */
  size_t idx;
  /** @brief Optional sorted index permutation for canonical objects. */
  size_t *order;
};

/**
 * @brief Builds a lexicographically sorted UTF-16 code-unit key index array
 * for RFC 8785 canonical JSON object serialization.
 *
 * @param[in] obj Non-empty JSON object with count > 1.
 * @param[in,out] b Serialization buffer tracking error state.
 * @param[out] out_order Output pointer receiving allocated index array.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_build_canonical_order(const JSON_Object *obj,
                                                    struct cdd_json_ser_buf *b,
                                                    size_t **out_order) {
  size_t *order = NULL;
  size_t a_idx, gap;
  cdd_c_error_t rc =
      cdd_json_alloc_fn(obj->count * sizeof(size_t), (void **)&order);
  if (rc != CDD_C_SUCCESS) {
    b->err = rc;
    return rc;
  }
  for (a_idx = 0; a_idx < obj->count; ++a_idx)
    order[a_idx] = a_idx;
  for (gap = obj->count / 2; gap > 0; gap /= 2) {
    for (a_idx = gap; a_idx < obj->count; ++a_idx) {
      size_t temp = order[a_idx];
      size_t tl = obj->name_lens[temp];
      size_t j = a_idx;
      while (j >= gap) {
        size_t prev = order[j - gap];
        size_t pl = obj->name_lens[prev];
        int cmp =
            cdd_json_utf16_keys_cmp(obj->names[prev], pl, obj->names[temp], tl);
        if (cmp > 0) {
          order[j] = prev;
          j -= gap;
        } else {
          break;
        }
      }
      order[j] = temp;
    }
  }
  *out_order = order;
  return CDD_C_SUCCESS;
}

/**
 * @brief Pushes a child `JSON_Value` onto the iterative serialization stack.
 *
 * @param[in,out] stack_ptr Pointer to active frame array (inline or heap).
 * @param[in] inline_base Base address of inline stack buffer.
 * @param[in,out] cap_ptr Pointer to frame array capacity.
 * @param[in,out] sp_ptr Pointer to active stack depth.
 * @param[in] child Child value to push.
 * @param[in,out] b Serialization buffer tracking error state.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_ser_push(struct cdd_json_ser_frame **stack_ptr,
                                       struct cdd_json_ser_frame *inline_base,
                                       size_t *cap_ptr, size_t *sp_ptr,
                                       const JSON_Value *child,
                                       struct cdd_json_ser_buf *b) {
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  if (*sp_ptr >= *cap_ptr) {
    size_t ncap = *cap_ptr * 2;
    struct cdd_json_ser_frame *nstack = NULL;
    cdd_c_error_t rc = cdd_json_alloc_fn(
        ncap * sizeof(struct cdd_json_ser_frame), (void **)&nstack);
    if (rc != CDD_C_SUCCESS) {
      b->err = rc;
      return rc;
    }
    memcpy(nstack, *stack_ptr, *sp_ptr * sizeof(struct cdd_json_ser_frame));
    if (*stack_ptr != inline_base) {
      rc_free = cdd_json_dealloc_free(*stack_ptr);
    }
    *stack_ptr = nstack;
    *cap_ptr = ncap;
  }
  (*stack_ptr)[*sp_ptr].val = child;
  (*stack_ptr)[*sp_ptr].idx = 0;
  (*stack_ptr)[*sp_ptr].order = NULL;
  (*sp_ptr)++;
  return rc_free;
}

/**
 * @brief Executes a single iterative serialization worklist step.
 *
 * @param[in,out] stack_ptr Active frame stack pointer.
 * @param[in] inline_frames Base inline frame buffer.
 * @param[in,out] cap_ptr Active frame stack capacity.
 * @param[in,out] sp_ptr Active frame stack depth.
 * @param[in,out] b Output serialization buffer.
 * @param[in] pretty Non-zero for pretty printing.
 * @param[in] canonical Non-zero for RFC 8785 canonical key sorting.
 * @param[in] level Current nesting depth.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_ser_step(struct cdd_json_ser_frame **stack_ptr,
                                       struct cdd_json_ser_frame *inline_frames,
                                       size_t *cap_ptr, size_t *sp_ptr,
                                       struct cdd_json_ser_buf *b, int pretty,
                                       int canonical, size_t level) {
  static const char k_arr_pretty_open[2] = {91, 10};
  static const char k_obj_pretty_open[2] = {123, 10};
  static const char k_comma_nl[2] = {44, 10};
  static const char k_nl[1] = {10};
  struct cdd_json_ser_frame *top = &(*stack_ptr)[*sp_ptr - 1];
  const JSON_Value *cur = top->val;
  cdd_c_error_t rc;

  switch (cur->type) {
  case JSONNull: {
    (*sp_ptr)--;
    return cdd_json_ser_append(b, "null", 4);
  }
  case JSONBoolean: {
    (*sp_ptr)--;
    return cdd_json_ser_append(b, cur->boolean_val ? "true" : "false",
                               cur->boolean_val ? 4 : 5);
  }
  case JSONNumber: {
    (*sp_ptr)--;
    return cdd_json_ser_number(cur, b, canonical);
  }
  case JSONString: {
    (*sp_ptr)--;
    return cdd_json_ser_string_len(b, cur->string_val, cur->string_len);
  }
  case JSONArray: {
    const JSON_Array *arr = cur->array_val;
    if (arr->count == 0) {
      (*sp_ptr)--;
      return cdd_json_ser_append(b, "[]", 2);
    }
    if (top->idx == 0) {
      rc = cdd_json_ser_append(b, pretty ? k_arr_pretty_open : "[",
                               pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pretty) {
        rc = cdd_json_ser_indent(b, level + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      top->idx = 1;
      return cdd_json_ser_push(stack_ptr, inline_frames, cap_ptr, sp_ptr,
                               arr->items[0], b);
    }
    if (top->idx < arr->count) {
      const JSON_Value *item = arr->items[top->idx];
      rc = cdd_json_ser_append(b, pretty ? k_comma_nl : ",", pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pretty) {
        rc = cdd_json_ser_indent(b, level + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      top->idx++;
      return cdd_json_ser_push(stack_ptr, inline_frames, cap_ptr, sp_ptr, item,
                               b);
    }
    if (pretty) {
      rc = cdd_json_ser_append(b, k_nl, 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_json_ser_indent(b, level);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    (*sp_ptr)--;
    return cdd_json_ser_append(b, "]", 1);
  }
  case JSONObject: {
    const JSON_Object *obj = cur->object_val;
    if (obj->count == 0) {
      (*sp_ptr)--;
      return cdd_json_ser_append(b, "{}", 2);
    }
    if (top->idx == 0) {
      size_t real_idx;
      if (canonical && obj->count > 1) {
        rc = cdd_json_build_canonical_order(obj, b, &top->order);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = cdd_json_ser_append(b, pretty ? k_obj_pretty_open : "{",
                               pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pretty) {
        rc = cdd_json_ser_indent(b, level + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      real_idx = top->order ? top->order[0] : 0;
      rc = cdd_json_ser_string_len(b, obj->names[real_idx],
                                   obj->name_lens[real_idx]);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_json_ser_append(b, pretty ? ": " : ":", pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      top->idx = 1;
      return cdd_json_ser_push(stack_ptr, inline_frames, cap_ptr, sp_ptr,
                               obj->values[real_idx], b);
    }
    if (top->idx < obj->count) {
      size_t real_idx = top->order ? top->order[top->idx] : top->idx;
      rc = cdd_json_ser_append(b, pretty ? k_comma_nl : ",", pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pretty) {
        rc = cdd_json_ser_indent(b, level + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = cdd_json_ser_string_len(b, obj->names[real_idx],
                                   obj->name_lens[real_idx]);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_json_ser_append(b, pretty ? ": " : ":", pretty ? 2 : 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      top->idx++;
      return cdd_json_ser_push(stack_ptr, inline_frames, cap_ptr, sp_ptr,
                               obj->values[real_idx], b);
    }
    {
      cdd_c_error_t rc_free = CDD_C_SUCCESS;
      if (top->order) {
        rc_free = cdd_json_dealloc_free(top->order);
        top->order = NULL;
      }
      if (pretty) {
        rc = cdd_json_ser_append(b, k_nl, 1);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        rc = cdd_json_ser_indent(b, level);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
      }
      (*sp_ptr)--;
      return cdd_c_keep_err(cdd_json_ser_append(b, "}", 1), rc_free);
    }
  }
  default:
    b->err = CDD_C_ERROR_INVALID_ARGUMENT;
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
}

/**
 * @brief Iteratively serializes a JSON_Value into b using O(1) call-stack
 * space.
 *
 * @param[in] val Value to serialize.
 * @param[in,out] b Output buffer.
 * @param[in] pretty Non-zero for pretty printing.
 * @param[in] canonical Non-zero for RFC 8785 lexicographical key sorting.
 * @param[in] start_level Initial indentation/nesting level.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_ser_value(const JSON_Value *val,
                                        struct cdd_json_ser_buf *b, int pretty,
                                        int canonical, size_t start_level) {
  struct cdd_json_ser_frame inline_frames[32];
  struct cdd_json_ser_frame *stack = inline_frames;
  size_t cap = sizeof(inline_frames) / sizeof(inline_frames[0]);
  size_t sp = 1;
  size_t k;
  cdd_c_error_t step_rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;

  inline_frames[0].val = val;
  inline_frames[0].idx = 0;
  inline_frames[0].order = NULL;

  while (sp > 0) {
    size_t level = start_level + (sp - 1);
    if (level > CDD_JSON_MAX_DEPTH) {
      b->err = CDD_C_ERROR_PARSE;
      step_rc = CDD_C_ERROR_PARSE;
      break;
    }
    step_rc = cdd_json_ser_step(&stack, inline_frames, &cap, &sp, b, pretty,
                                canonical, level);
    if (step_rc != CDD_C_SUCCESS)
      goto cleanup;
  }

cleanup:
  for (k = 0; k < sp; ++k) {
    if (stack[k].order) {
      rc_ign = cdd_json_dealloc_free(stack[k].order);
    }
  }
  if (stack != inline_frames) {
    rc_ign = cdd_json_dealloc_free(stack);
  }
  return cdd_c_keep_err(step_rc, cdd_c_keep_err(b->err, rc_ign));
}

/**
 * @brief Internal serializer entry point allocating and returning a string.
 *
 * @param[in] val Root JSON_Value.
 * @param[in] pretty Non-zero for pretty output.
 * @param[in] canonical Non-zero for RFC 8785 canonical output.
 * @param[out] out Output string pointer.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_serialize_internal(const JSON_Value *val,
                                                 int pretty, int canonical,
                                                 char **out) {
  struct cdd_json_ser_buf b;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  b.data = NULL;
  b.len = 0;
  b.cap = 0;
  b.fp = NULL;
  b.err = CDD_C_SUCCESS;
  rc = cdd_json_ser_value(val, &b, pretty, canonical, 0);
  if (rc != CDD_C_SUCCESS) {
    if (b.data) {
      return cdd_c_keep_err(rc, cdd_json_dealloc_free(b.data));
    }
    return rc;
  }
  *out = b.data;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_serialize_to_string(const JSON_Value *val, char **out) {
  return cdd_json_serialize_internal(val, 0, 0, out);
}

cdd_c_error_t cdd_json_serialize_to_string_pretty(const JSON_Value *val,
                                                  char **out) {
  return cdd_json_serialize_internal(val, 1, 0, out);
}

cdd_c_error_t cdd_json_serialize_to_string_canonical(const JSON_Value *val,
                                                     char **out) {
  return cdd_json_serialize_internal(val, 0, 1, out);
}

cdd_c_error_t cdd_json_serialization_size(const JSON_Value *val, int pretty,
                                          size_t *out_size) {
  char *s = NULL;
  cdd_c_error_t rc;
  if (!val || !out_size)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_size = 0;
  rc = cdd_json_serialize_internal(val, pretty ? 1 : 0, 0, &s);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_size = strlen(s) + 1;
  return cdd_json_dealloc_free(s);
}

cdd_c_error_t cdd_json_serialize_to_buffer(const JSON_Value *val, char *buf,
                                           size_t buf_size, int pretty) {
  char *s = NULL;
  size_t len;
  cdd_c_error_t rc;
  if (!val || !buf || buf_size == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_serialize_internal(val, pretty ? 1 : 0, 0, &s);
  if (rc != CDD_C_SUCCESS)
    return rc;
  len = strlen(s);
  if (len + 1 > buf_size) {
    return (cdd_c_error_t)((int)CDD_C_ERROR_INVALID_ARGUMENT |
                           (int)cdd_json_dealloc_free(s));
  }
  memcpy(buf, s, len + 1);
  return cdd_json_dealloc_free(s);
}

cdd_c_error_t cdd_json_serialize_to_fp(const JSON_Value *val, FILE *fp,
                                       int pretty) {
  struct cdd_json_ser_buf b;
  if (!val || !fp)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  b.data = NULL;
  b.len = 0;
  b.cap = 0;
  b.fp = fp;
  b.err = CDD_C_SUCCESS;
  return cdd_json_ser_value(val, &b, pretty ? 1 : 0, 0, 0);
}

/**
 * @brief Closes an open file stream and propagates `rc`.
 * @param[in,out] fp Open file stream to close.
 * @param[in] rc Error status to propagate.
 * @return `rc` unaltered.
 */
static cdd_c_error_t cdd_json_close_fp_and_return(FILE *fp, cdd_c_error_t rc) {
  fclose(fp);
  return rc;
}

cdd_c_error_t cdd_json_serialize_to_file_pretty(const JSON_Value *val,
                                                const char *filename) {
  FILE *fp = NULL;
  if (!val || !filename)
    return CDD_C_ERROR_INVALID_ARGUMENT;
#if defined(_MSC_VER)
  if (fopen_s(&fp, filename, "wb") != 0 || !fp)
    return CDD_C_ERROR_IO;
#else
  fp = fopen(filename, "wb");
  if (!fp)
    return CDD_C_ERROR_IO;
#endif
  return cdd_json_close_fp_and_return(fp, cdd_json_serialize_to_fp(val, fp, 1));
}

JSON_Status json_serialize_to_file_pretty(const JSON_Value *val,
                                          const char *filename) {
  return (cdd_json_serialize_to_file_pretty(val, filename) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_ndjson_serialize_array(const JSON_Array *arr,
                                              char **out_ndjson) {
  struct cdd_json_ser_buf b;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;
  if (!out_ndjson)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_ndjson = NULL;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  b.data = NULL;
  b.len = 0;
  b.cap = 0;
  b.fp = NULL;
  b.err = CDD_C_SUCCESS;
  if (arr->count == 0) {
    return cdd_json_strndup("", 0, out_ndjson);
  }
  for (i = 0; i < arr->count; ++i) {
    rc = cdd_json_ser_value(arr->items[i], &b, 0, 0, 0);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_json_ser_append(&b, "\n", 1);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  *out_ndjson = b.data;
  return CDD_C_SUCCESS;
cleanup:
  if (b.data) {
    rc_ign = cdd_json_dealloc_free(b.data);
  }
  return cdd_c_keep_err(rc, rc_ign);
}
