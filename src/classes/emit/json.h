/**
 * @file json.h
 * @brief JSON Serialization Generator.
 *
 * Provides functionality to generate C functions that convert Structs to JSON
 * strings and parse JSON strings into Structs. Uses the `parson` library for
 * parsing and `jasprintf` (safe append) pattern for emission.
 *
 * This module replaces the JSON-specific portions of the monolithic
 * `codegen.c`.
 *
 * @author Samuel Marks
 */

#ifndef C_CDD_CODEGEN_JSON_H
#define C_CDD_CODEGEN_JSON_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */
/* clang-format off */
#include <stdio.h>

#include "c_cdd_export.h"
#include "cdd_c_error.h"
#include "classes/emit/struct.h" /* Reuses StructFields definition */
/* clang-format on */

/**
 * @brief Configuration for JSON generation.
 * Allows optional build guards (e.g. \#ifdef ENABLE_JSON).
 */
struct CodegenJsonConfig {
  /**
   * @brief Macro name to guard generated functions.
   * If NULL, no guards are emitted.
   */
  const char *guard_macro;
};

/**
 * @brief Generate `_to_json` implementation.
 *
 * Generates serialization logic:
 * `\@brief Converts the struct to a JSON string.`
 * `int Struct_to_json(const struct Struct *obj, char **out);`
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] sf Fields descriptor.
 * @param[in] config Optional config.
 * @return 0 on success, error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_to_json_func(
    FILE *fp, const char *struct_name, const struct StructFields *sf,
    const struct CodegenJsonConfig *config);

/**
 * @brief Generate `_to_jsonObject` implementation using `c_cdd/json_dom.h` API.
 *
 * Generates the recursive serializer that populates a `JSON_Object` via
 * `cdd_json_object_set_*` and `cdd_json_array_append_*`:
 * `cdd_c_error_t Struct_to_jsonObject(const struct Struct *obj, JSON_Object
 * *jsonObject);`
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] sf Fields descriptor.
 * @param[in] config Optional config.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_to_jsonObject_func(
    FILE *fp, const char *struct_name, const struct StructFields *sf,
    const struct CodegenJsonConfig *config);

/**
 * @brief Generate `_from_json` implementation (Wrapper).
 *
 * Generates the top-level string parser wrapper:
 * `\@brief Converts the struct to a JSON string.`
 * `int Struct_from_json(const char *json, struct Struct **out);`
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] config Optional config.
 * @return 0 on success.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_from_json_func(
    FILE *fp, const char *struct_name, const struct CodegenJsonConfig *config);

/**
 * @brief Generate `_from_jsonObject` implementation (Core Logic).
 *
 * Generates the recursive parser that reads from a `JSON_Object`:
 * `\@brief Converts the struct to a JSON string.`
 * `int Struct_from_jsonObject(const JSON_Object *obj, struct Struct **out);`
 * Includes validation logic (min/max/regex) if constraints are present in
 * fields.
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] sf Fields descriptor.
 * @param[in] config Optional config.
 * @return 0 on success.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_from_jsonObject_func(
    FILE *fp, const char *struct_name, const struct StructFields *sf,
    const struct CodegenJsonConfig *config);

/**
 * @brief Emits a standalone zero-allocation JSON parser function for a struct.
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] sf Fields descriptor.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_from_json_standalone_func(
    FILE *fp, const char *struct_name, const struct StructFields *sf);

/**
 * @brief Emits a standalone zero-dependency JSON emitter function for a struct.
 *
 * @param[in] fp Output stream.
 * @param[in] struct_name Name of the struct.
 * @param[in] sf Fields descriptor.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_to_json_standalone_func(
    FILE *fp, const char *struct_name, const struct StructFields *sf);

/**
 * @brief Emits C source code for struct array from json func.
 * @param[in,out] fp The file pointer to write to.
 * @param[in] struct_name The name of the struct.
 * @param[in] config The code generation configuration.
 * @return 0 on success, or an error code.
 */
extern C_CDD_EXPORT cdd_c_error_t write_struct_array_from_json_func(
    FILE *fp, const char *struct_name, const struct CodegenJsonConfig *config);

/**
 * @brief Allocates a JSON-escaped copy of a C string (escaping quotes,
 * backslashes, and control characters `\b`, `\f`, `\n`, `\r`, `\t`, `\u00XX`).
 *
 * @param[in] s Input NUL-terminated string.
 * @param[out] out Output pointer receiving the newly allocated escaped string.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_json_escape_str(const char *s,
                                                      char **out);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* C_CDD_CODEGEN_JSON_H */
