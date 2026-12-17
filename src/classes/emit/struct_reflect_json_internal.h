/**
 * @file struct_reflect_json_internal.h
 * @brief Internal shared helpers across runtime reflection JSON, Merge Patch,
 * JSON Schema, form-urlencoded, CLI, and JSON Patch modules.
 */

#ifndef CDD_CLASSES_EMIT_STRUCT_REFLECT_JSON_INTERNAL_H
#define CDD_CLASSES_EMIT_STRUCT_REFLECT_JSON_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "classes/emit/struct_internal.h"
#include "c_cdd/json_dom.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_cdd_export.h"
#include "win_compat_sym.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Cleans up and frees a heap-allocated reflected struct instance.
 *
 * @param[in,out] obj Heap struct pointer.
 * @param[in] ti Runtime type descriptor.
 * @return Cleanup status.
 */
cdd_c_error_t reflect_struct_cleanup_free(void *obj,
                                          const struct cdd_type_info *ti);

/**
 * @brief Looks up an optional JSON value property on `jobj`, leaving `*io_val`
 * NULL if absent while percolating fault injection.
 *
 * @param[in] jobj JSON object.
 * @param[in] key Property name.
 * @param[in,out] io_val Output JSON value pointer.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
cdd_c_error_t reflect_json_opt_value(const JSON_Object *jobj, const char *key,
                                     JSON_Value **io_val);

/**
 * @brief Looks up an optional JSON string property on `jobj`, setting
 * `*out_str` to NULL if absent while percolating fault injection.
 *
 * @param[in] jobj JSON object.
 * @param[in] key Property name.
 * @param[out] out_str Output string pointer or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
cdd_c_error_t reflect_json_opt_string(const JSON_Object *jobj, const char *key,
                                      const char **out_str);

/**
 * @brief Parses a JSON string into `*out_root` if valid and matching
 * `expected_type`, setting `*out_ok` to 1 on match or 0 otherwise (freeing any
 * mismatched `JSON_Value`).
 *
 * @param[in] json_str Input JSON string.
 * @param[in] expected_type Expected root `JSON_Value_Type`.
 * @param[out] out_root Parsed `JSON_Value *` on match, or NULL.
 * @param[out] out_ok Receives 1 on match, 0 on parse/type mismatch.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
cdd_c_error_t reflect_parse_typed_json(const char *json_str,
                                       JSON_Value_Type expected_type,
                                       JSON_Value **out_root, int *out_ok);

/**
 * @brief Looks up an optional reflected field by name/wire_name/alias, setting
 * `*out_field` to NULL when not found while percolating fault injection.
 *
 * @param[in] ti Runtime type descriptor.
 * @param[in] name Field key name.
 * @param[out] out_field Output field descriptor or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
cdd_c_error_t reflect_find_field_opt(const struct cdd_type_info *ti,
                                     const char *name,
                                     const struct cdd_field_info **out_field);

/**
 * @brief Serializes and frees `root` into a `C_CDD_MALLOC`-duplicated string at
 * `*out_json`.
 *
 * @param[in,out] root Parson root value (always freed).
 * @param[out] out_json Output heap-allocated JSON string.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t reflect_serialize_root_dup(JSON_Value *root, char **out_json);

/**
 * @brief Converts a single reflected field `f` on `obj` into a Parson
 * `JSON_Value *` (or flattens its properties onto `parent_jobj` when
 * `f->flatten != 0`).
 *
 * @param[in] obj Struct instance.
 * @param[in] f Field descriptor.
 * @param[in,out] parent_jobj Target JSON object.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t serialize_field_to_json(const void *obj,
                                      const struct cdd_field_info *f,
                                      JSON_Object *parent_jobj);

/**
 * @brief Populates a single reflected field `f` on `obj` from `jobj`.
 *
 * @param[in] jobj Source JSON object.
 * @param[in] f Field descriptor.
 * @param[in,out] obj Target struct instance.
 * @return CDD_C_SUCCESS on success, or error code on type mismatch/OOM.
 */
cdd_c_error_t deserialize_field_from_json(const JSON_Object *jobj,
                                          const struct cdd_field_info *f,
                                          void *obj);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_CLASSES_EMIT_STRUCT_REFLECT_JSON_INTERNAL_H */
