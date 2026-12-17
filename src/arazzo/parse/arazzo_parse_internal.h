/**
 * @file arazzo_parse_internal.h
 * @brief Internal shared JSON and component helpers for the Arazzo v1.1.0
 * parser and validator.
 */
#ifndef C_CDD_ARAZZO_PARSE_INTERNAL_H
#define C_CDD_ARAZZO_PARSE_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "arazzo/parse/arazzo.h"
#include "arazzo/parse/arazzo_expr.h"
#include "c_cdd/memory.h"
#include "openapi/parse/openapi_internal.h"
#include "openapi/parse/openapi_schema.h"
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Table-driven helper to populate reflected fields from a `JSON_Object`
 * using `cdd_reflect_from_json_object`.
 *
 * @param[in] obj Source JSON object.
 * @param[in] ti Runtime reflection descriptor.
 * @param[in,out] target Target C struct pointer.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
NO_DISCARD cdd_c_error_t arazzo_parse_reflected_strings(
    const JSON_Object *obj, const struct cdd_type_info *ti, void *target);

/**
 * @brief Looks up an optional JSON value property on `obj`, setting `*out_val`
 * to NULL when absent while percolating fault injection.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_val Output JSON value pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t arazzo_json_opt_value(const JSON_Object *obj,
                                               const char *key,
                                               JSON_Value **out_val);

/**
 * @brief Looks up an optional JSON string property on `obj`, setting
 * `*out_str` to NULL when absent or non-string.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_str Output string pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t arazzo_json_opt_string(const JSON_Object *obj,
                                                const char *key,
                                                const char **out_str);

/**
 * @brief Looks up an optional child `JSON_Object` property on `obj`, setting
 * `*out_obj` to NULL when absent or non-object.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_obj Output child object pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t arazzo_json_opt_object(const JSON_Object *obj,
                                                const char *key,
                                                JSON_Object **out_obj);

/**
 * @brief Looks up an optional child `JSON_Array` property on `obj`, setting
 * `*out_arr` to NULL when absent or non-array.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_arr Output child array pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t arazzo_json_opt_array(const JSON_Object *obj,
                                               const char *key,
                                               JSON_Array **out_arr);

/**
 * @brief Looks up an optional numeric property on `obj`, setting `*out_has` to
 * 1 and populating `*out_num` when present and numeric.
 *
 * @param[in] obj JSON object.
 * @param[in] key Property name.
 * @param[out] out_num Output numeric value.
 * @param[out] out_has Receives 1 if numeric property exists, 0 otherwise.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t arazzo_json_opt_number(const JSON_Object *obj,
                                                const char *key,
                                                double *out_num, int *out_has);

/**
 * @brief Extracts all `^x-` specification extensions from a `JSON_Object` into
 * `ext_list`.
 *
 * @param[in] obj Source JSON object.
 * @param[in,out] ext_list Destination extension list.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
NO_DISCARD cdd_c_error_t arazzo_parse_extensions(
    const JSON_Object *obj, struct Arazzo_ExtensionList *ext_list);

/**
 * @brief Duplicates an optional string field from a `JSON_Object` into
 * `*out_str`.
 *
 * @param[in] obj Source JSON object.
 * @param[in] key Property name.
 * @param[out] out_str Destination string pointer.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
NO_DISCARD cdd_c_error_t arazzo_dup_opt_json_str(const JSON_Object *obj,
                                                 const char *key,
                                                 char **out_str);

/**
 * @brief Parses a single `Workflow Object` from `wobj`.
 *
 * @param[in] wobj Source JSON object.
 * @param[out] wf Destination workflow structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD cdd_c_error_t arazzo_parse_workflow_object(
    const JSON_Object *wobj, struct Arazzo_Workflow *wf);

/**
 * @brief Parses the root `components` object into `spec->components`.
 *
 * @param[in] cobj Source `components` JSON object.
 * @param[in,out] comp Destination `Arazzo_Components` structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD cdd_c_error_t arazzo_parse_components_object(
    const JSON_Object *cobj, struct Arazzo_Components *comp);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* C_CDD_ARAZZO_PARSE_INTERNAL_H */
