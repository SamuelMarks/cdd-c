/**
 * @file json_dom_ext.h
 * @brief RFC 6901 JSON Pointer, RFC 7396 Merge Patch, RFC 6902 JSON Patch,
 * RFC 9535 JSONPath, JSON Schema validation, and incremental push parser APIs.
 */

#ifndef C_CDD_JSON_DOM_EXT_H
#define C_CDD_JSON_DOM_EXT_H

/* clang-format off */
#include <stddef.h>
#include "c_cdd_export.h"
#include "cdd_c_error.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#ifndef CDD_JSON_DOM_OPAQUE_TYPES_DEFINED
/** @brief Guard indicating JSON DOM opaque forward typedefs are declared. */
#define CDD_JSON_DOM_OPAQUE_TYPES_DEFINED
/** @brief Forward declaration of JSON_Value. */
typedef struct json_value_t JSON_Value;
/** @brief Forward declaration of JSON_Object. */
typedef struct json_object_t JSON_Object;
/** @brief Forward declaration of JSON_Array. */
typedef struct json_array_t JSON_Array;
#endif /* CDD_JSON_DOM_OPAQUE_TYPES_DEFINED */

/* --- RFC 6901 JSON Pointer, RFC 7396 Merge Patch & RFC 6902 JSON Patch --- */

/**
 * @brief Unescapes a single RFC 6901 JSON Pointer reference token (`~1` -> `/`,
 * `~0` -> `~`).
 *
 * @param[in] in Token substring.
 * @param[in] len Byte length of token substring.
 * @param[out] out_token Newly allocated unescaped token string.
 * @return CDD_C_SUCCESS on success, or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_pointer_unescape(const char *in,
                                                            size_t len,
                                                            char **out_token);

/**
 * @brief Escapes a single raw string token into an RFC 6901 JSON Pointer
 * reference token (`~` -> `~0`, `/` -> `~1`).
 *
 * @param[in] token Raw unescaped token string.
 * @param[out] out_buf Destination buffer for escaped token.
 * @param[in] buf_sz Capacity of out_buf in bytes.
 * @return CDD_C_SUCCESS on success, or error code if buffer is too small.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_pointer_escape(const char *token,
                                                          char *out_buf,
                                                          size_t buf_sz);

/**
 * @brief Evaluates an RFC 6901 JSON Pointer against a root JSON_Value.
 *
 * @param[in] root Root JSON_Value document.
 * @param[in] pointer JSON Pointer string (e.g. `""`, `"/a/b/0"`, `"#/a/b"`).
 * @param[out] out_val Output pointer receiving the resolved JSON_Value.
 * @return CDD_C_SUCCESS if found, CDD_C_ERROR_NOT_FOUND if missing, or error
 * code.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_pointer_get(
    const JSON_Value *root, const char *pointer, const JSON_Value **out_val);

/**
 * @brief Sets or inserts a JSON_Value at an RFC 6901 JSON Pointer path within
 * a mutable root JSON_Value document.
 *
 * @param[in,out] root Mutable root JSON_Value container.
 * @param[in] pointer Non-empty RFC 6901 JSON Pointer path (e.g. `"/a/b"`).
 * @param[in] val Value to set (ownership transferred on success).
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_pointer_set(JSON_Value *root,
                                                       const char *pointer,
                                                       JSON_Value *val);

/**
 * @brief Removes and frees the value at an RFC 6901 JSON Pointer path within
 * a mutable root JSON_Value document.
 *
 * @param[in,out] root Mutable root JSON_Value container.
 * @param[in] pointer Non-empty RFC 6901 JSON Pointer path (e.g. `"/a/b"`).
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_pointer_remove(JSON_Value *root,
                                                          const char *pointer);

/**
 * @brief Evaluates an RFC 9535 JSONPath expression against a root JSON_Value.
 *
 * Supports dot selectors (`$.a.b`), wildcard selectors (`$.*`, `$[*]`),
 * bracketed string keys (`$['a']`, `$["a"]`), non-negative and negative array
 * indices (`$[0]`, `$[-1]`), array slice selectors (`[start:end:step]`), and
 * basic filter selectors (`[?(@.key == val)]`).
 *
 * @param[in] root Root JSON_Value document.
 * @param[in] jsonpath RFC 9535 JSONPath query string starting with `$`.
 * @param[out] out_val Output pointer receiving the matched JSON_Value.
 * @return CDD_C_SUCCESS on match, CDD_C_ERROR_NOT_FOUND if not matched,
 * CDD_C_ERROR_NOT_SUPPORTED for unsupported filter syntax, or
 * CDD_C_ERROR_INVALID_ARGUMENT if malformed.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_jsonpath_get(
    const JSON_Value *root, const char *jsonpath, const JSON_Value **out_val);

/**
 * @brief Evaluates an RFC 9535 JSONPath expression against a root JSON_Value
 * and returns a newly allocated `JSONArray` containing deep copies of all
 * matched nodes (nodelist).
 *
 * Supports dot selectors (`$.a.b`), recursive descent (`$..a`, `$..*`),
 * wildcard selectors (`$.*`, `$[*]`), bracketed string keys (`$['a']`,
 * `$["a"]`), union selectors (`$['a','b']`, `$[0,2]`), non-negative and
 * negative array indices (`$[0]`, `$[-1]`), array slice selectors
 * (`[start:end:step]`), and filter selectors (`[?(@.key == val)]`).
 *
 * @param[in] root Root JSON_Value document.
 * @param[in] jsonpath RFC 9535 JSONPath query string starting with `$`.
 * @param[out] out_array Output pointer receiving the newly allocated JSONArray
 * value.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_jsonpath_query(
    const JSON_Value *root, const char *jsonpath, JSON_Value **out_array);

/**
 * @brief Applies an RFC 7396 JSON Merge Patch to a target JSON_Value, producing
 * a newly allocated patched JSON_Value.
 *
 * @param[in] target Original JSON_Value (may be NULL).
 * @param[in] patch Merge patch JSON_Value.
 * @param[out] out Output pointer receiving the newly allocated patched tree.
 * @return CDD_C_SUCCESS on success, or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_merge_patch(const JSON_Value *target,
                                                       const JSON_Value *patch,
                                                       JSON_Value **out);

/**
 * @brief Applies an RFC 6902 JSON Patch array of operations (`add`, `remove`,
 * `replace`, `move`, `copy`, `test`) to a document, producing a newly allocated
 * patched JSON_Value.
 *
 * @param[in] doc Original document JSON_Value.
 * @param[in] patch_arr JSON_Value of type JSONArray containing patch ops.
 * @param[out] out Output pointer receiving the newly allocated patched tree.
 * @return CDD_C_SUCCESS on success, or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_apply_patch(
    const JSON_Value *doc, const JSON_Value *patch_arr, JSON_Value **out);

/**
 * @brief Computes an RFC 6902 JSON Patch array of operations (`add`, `remove`,
 * `replace`) that transforms `src` into `dst`.
 *
 * @param[in] src Source JSON_Value document.
 * @param[in] dst Target JSON_Value document.
 * @param[out] out_patch Output pointer receiving newly allocated JSONArray of
 * patch operations.
 * @return CDD_C_SUCCESS on success, or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_diff_patch(const JSON_Value *src,
                                                      const JSON_Value *dst,
                                                      JSON_Value **out_patch);

/**
 * @brief Retrieves the source line, column, and byte offset of a parsed
 * JSON_Value node.
 *
 * @param[in] val JSON_Value to inspect.
 * @param[out] out_line Optional output pointer receiving 1-based line number.
 * @param[out] out_col Optional output pointer receiving 1-based column number.
 * @param[out] out_offset Optional output pointer receiving 0-based byte offset.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if val is
 * NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_json_value_get_location(const JSON_Value *val, size_t *out_line,
                            size_t *out_col, size_t *out_offset);

/**
 * @brief Evaluates an RFC 9535 JSONPath query against a root JSON_Value and
 * returns a newly allocated JSONArray containing deep copies of all matching
 * nodes.
 *
 * @param[in] root Root JSON_Value document.
 * @param[in] jsonpath Null-terminated JSONPath expression starting with `$`.
 * @param[out] out_array Output pointer receiving newly allocated JSON_Value of
 * type JSONArray.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_path_query(const JSON_Value *root,
                                                      const char *jsonpath,
                                                      JSON_Value **out_array);

/**
 * @brief Validates a JSON_Value `instance` against a JSON Schema Draft 2020-12
 * / OpenAPI 3.2 `schema` DOM node.
 *
 * Supports boolean schemas (`true`/`false`), `$ref` / `$defs`, `type` (string
 * or array of strings including `"integer"`), `enum`, `const`, `minimum`,
 * `maximum`, `exclusiveMinimum`, `exclusiveMaximum`, `minLength`, `maxLength`,
 * `pattern` (RFC 9485 I-Regexp), `format`, `items`, `minItems`, `maxItems`,
 * `contains`, `minContains`, `maxContains`, `unevaluatedItems`, `required`,
 * `dependentRequired`, `dependentSchemas`, `propertyNames`, `properties`,
 * `additionalProperties`, `unevaluatedProperties`, `allOf`, `anyOf`, `oneOf`,
 * and `not`.
 *
 * @param[in] schema JSON Schema DOM node (JSONObject or JSONBoolean).
 * @param[in] instance JSON instance DOM node to validate.
 * @return CDD_C_SUCCESS if valid, CDD_C_ERROR_INVALID_ARGUMENT if validation
 * fails or arguments are NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_json_schema_validate(const JSON_Value *schema, const JSON_Value *instance);

/**
 * @brief Incremental non-blocking push JSON parser state.
 */
struct cdd_json_push_parser {
  /** @brief Dynamic accumulator buffer for incoming chunks. */
  char *buf;
  /** @brief Current byte length in `buf`. */
  size_t len;
  /** @brief Allocated byte capacity of `buf`. */
  size_t cap;
  /** @brief Non-zero if currently inside a double-quoted string literal. */
  int in_string;
  /** @brief Non-zero if the previous byte inside a string was a backslash. */
  int in_escape;
  /** @brief Current bracket/brace nesting depth. */
  int depth;
  /** @brief Stack of open container characters ('{' or '['). */
  char stack[64];
};

/**
 * @brief Initializes an incremental push JSON parser.
 *
 * @param[out] parser Push parser state to initialize.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_json_push_parser_init(struct cdd_json_push_parser *parser);

/**
 * @brief Feeds a chunk of UTF-8 JSON bytes into the incremental push parser.
 *
 * @param[in,out] parser Active push parser.
 * @param[in] chunk Input chunk bytes.
 * @param[in] chunk_len Number of bytes in `chunk`.
 * @return CDD_C_SUCCESS on success, or error code (`CDD_C_ERROR_MEMORY`,
 * `CDD_C_ERROR_INVALID_ARGUMENT`).
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_push_parser_feed(
    struct cdd_json_push_parser *parser, const char *chunk, size_t chunk_len);

/**
 * @brief Finalizes the incremental push parser and constructs the `JSON_Value`
 * DOM tree.
 *
 * @param[in,out] parser Active push parser.
 * @param[out] out Output pointer receiving the parsed `JSON_Value` tree.
 * @return CDD_C_SUCCESS on success, or error code (`CDD_C_ERROR_PARSE`,
 * `CDD_C_ERROR_INVALID_ARGUMENT`).
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_push_parser_finish(
    struct cdd_json_push_parser *parser, JSON_Value **out);

/**
 * @brief Frees internal buffer resources of an incremental push parser.
 *
 * @param[in,out] parser Push parser to clean up (safe if NULL).
 * @return CDD_C_SUCCESS.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_json_push_parser_free(struct cdd_json_push_parser *parser);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* C_CDD_JSON_DOM_EXT_H */
