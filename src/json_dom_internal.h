/**
 * @file json_dom_internal.h
 * @brief Internal shared constants, structures, allocator hooks, and helper
 * prototypes for the modular C89 JSON DOM implementation.
 */

#ifndef C_CDD_JSON_DOM_INTERNAL_H
/** @brief Header guard for json_dom_internal.h. */
#define C_CDD_JSON_DOM_INTERNAL_H

/* clang-format off */
#include <stddef.h>
#include <stdio.h>

#include "c_cdd/json_dom.h"
#include "c_cdd/memory.h"
#include "c_cdd/no_discard.h"
#include "cdd_c_error.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Maximum nesting depth for JSON parsing. */
#define CDD_JSON_MAX_DEPTH 2048

/** @brief Initial capacity for object/array tables. */
#define CDD_JSON_INIT_CAP 16

/**
 * @brief Growable string buffer for JSON serialization.
 */
struct cdd_json_ser_buf {
  /** @brief Heap-allocated character buffer. */
  char *data;
  /** @brief Current string length. */
  size_t len;
  /** @brief Allocated buffer capacity. */
  size_t cap;
  /** @brief Optional direct FILE* output stream. */
  FILE *fp;
  /** @brief Sticky error status (`CDD_C_SUCCESS` if no error occurred). */
  cdd_c_error_t err;
};

/**
 * @brief Allocates `sz` bytes via custom allocator or `malloc`.
 *
 * @param[in] sz Number of bytes to allocate.
 * @param[out] out_ptr Output allocated pointer.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_json_alloc_fn(size_t sz, void **out_ptr);

/**
 * @brief Allocates `sz` bytes via custom allocator or `C_CDD_MALLOC`.
 *
 * @param[in] sz Number of bytes to allocate.
 * @param[out] out_ptr Output allocated pointer.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_json_ctx_alloc_fn(size_t sz, void **out_ptr);

/**
 * @brief Frees `p` via custom deallocator or `free`.
 *
 * @param[in] p Pointer to free.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_json_dealloc_free(void *p);

/**
 * @brief Frees `p` via custom deallocator or `C_CDD_FREE`.
 *
 * @param[in] p Pointer to free.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_json_ctx_dealloc_free(void *p);

/**
 * @brief Allocates a duplicate of a byte buffer of length n using
 * g_json_malloc.
 *
 * @param[in] str Source string bytes.
 * @param[in] n Number of bytes to copy.
 * @param[out] out Output heap string (NUL-terminated at index n).
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_json_strndup(const char *str, size_t n,
                                          char **out);

/**
 * @brief Initializes a JSONString value taking ownership of an allocated
 * string with explicit byte length.
 *
 * @param[in] owned_str Heap-allocated string.
 * @param[in] str_len Explicit byte length of owned_str.
 * @param[out] out Output pointer receiving the new JSON_Value.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_json_value_init_string_no_copy_len(
    char *owned_str, size_t str_len, JSON_Value **out);

/**
 * @brief Looks up a child value by key in a JSON_Object using an explicit key
 * length.
 *
 * @param[in] obj Object to search.
 * @param[in] name Key string.
 * @param[in] name_len Length of key string.
 * @param[out] out Output child JSON_Value.
 * @return CDD_C_SUCCESS if found, or CDD_C_ERROR_NOT_FOUND.
 */
NO_DISCARD cdd_c_error_t cdd_json_object_getn_value(const JSON_Object *obj,
                                                    const char *name,
                                                    size_t name_len,
                                                    JSON_Value **out);

/**
 * @brief Sets a key-value pair in a JSON_Object with explicit key length.
 *
 * @param[in,out] obj Target object.
 * @param[in] name Key string.
 * @param[in] name_len Key length.
 * @param[in] val Child value.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_json_object_setn_value(JSON_Object *obj,
                                                    const char *name,
                                                    size_t name_len,
                                                    JSON_Value *val);

/**
 * @brief Sets `name` to newly allocated `val` on `obj`, freeing `val` on
 * failure.
 *
 * @param[in,out] obj Target JSON_Object (non-NULL).
 * @param[in] name Property name (non-NULL).
 * @param[in] val Newly initialized JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_json_object_set_owned(JSON_Object *obj,
                                                   const char *name,
                                                   JSON_Value *val);

/**
 * @brief Appends a newly allocated `val` to `arr`, freeing `val` if resizing
 * fails.
 *
 * @param[in,out] arr Target JSON_Array (non-NULL).
 * @param[in] val Newly initialized JSON_Value (non-NULL, parent == NULL).
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_json_array_append_owned(JSON_Array *arr,
                                                     JSON_Value *val);

/**
 * @brief Parses 4 hex digits into an unsigned int.
 *
 * @param[in] s Pointer to 4 hex characters.
 * @param[out] out Parsed 16-bit value.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_PARSE.
 */
NO_DISCARD cdd_c_error_t cdd_json_parse_hex4(const char *s, unsigned int *out);

/**
 * @brief Validates that every `~` in `in[0..len-1]` is followed by `0` or `1`
 * per RFC 6901, then unescapes the token.
 *
 * @param[in] in Pointer segment.
 * @param[in] len Segment byte length.
 * @param[out] out_token Newly allocated unescaped token.
 * @return CDD_C_SUCCESS, CDD_C_ERROR_INVALID_ARGUMENT, or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_json_pointer_unescape_strict(const char *in,
                                                          size_t len,
                                                          char **out_token);

/**
 * @brief Frees a token allocated by cdd_json_pointer_unescape.
 *
 * @param[in] tok Token buffer to free.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_json_pointer_token_free(char *tok);

/**
 * @brief Evaluates an I-Regexp pattern (supporting `|` alternation) against
 * `str[str_pos..str_len]`.
 *
 * @param[in] pat Pattern string.
 * @param[in] pat_len Length of pattern string.
 * @param[in] str Input string to match against.
 * @param[in] str_len Length of input string.
 * @param[in] str_pos Starting byte offset in `str`.
 * @param[in] anchor_end Non-zero if match must reach `str_len`.
 * @param[out] out_matched Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on valid evaluation, or error code on invalid pattern.
 */
NO_DISCARD cdd_c_error_t cdd_json_iregexp_exec(const char *pat, size_t pat_len,
                                               const char *str, size_t str_len,
                                               size_t str_pos, int anchor_end,
                                               int *out_matched);

/**
 * @brief Searches for any unanchored substring match of I-Regexp `pat` inside
 * `str`.
 *
 * @param[in] pat I-Regexp pattern string.
 * @param[in] pat_len Byte length of `pat`.
 * @param[in] str Input string to search.
 * @param[in] str_len Byte length of `str`.
 * @param[out] out_matched Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on valid evaluation, or error code on invalid pattern.
 */
NO_DISCARD cdd_c_error_t cdd_json_iregexp_search(const char *pat,
                                                 size_t pat_len,
                                                 const char *str,
                                                 size_t str_len,
                                                 int *out_matched);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* C_CDD_JSON_DOM_INTERNAL_H */
