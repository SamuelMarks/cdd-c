/**
 * @file cdd_ffi_emit_ocaml_internal.h
 * @brief Internal shared constants and Ctypes formatting helpers for the OCaml
 * FFI binding emitter.
 */
#ifndef CDD_FFI_EMIT_OCAML_INTERNAL_H
/** @brief Header guard for cdd_ffi_emit_ocaml_internal.h */
#define CDD_FFI_EMIT_OCAML_INTERNAL_H

/* clang-format off */
#include "cdd_ffi_emit_ocaml.h"
#include "cdd_ffi_emit_common.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Maximum length of sanitized OCaml file basename to stay well within
 * Windows MAX_PATH. */
#define OCAML_MAX_FILE_STEM 64

/**
 * @brief Normalizes a C integer/enum literal (including C23 hex, binary, octal,
 * and `'` digit separators) into a valid OCaml `int` literal expression.
 *
 * @param[in] raw Raw C integer literal string.
 * @param[out] out_buf Destination buffer for OCaml literal (`out_cap >= 16`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_normalize_int_literal(const char *raw,
                                                         char *out_buf,
                                                         size_t out_cap);

/**
 * @brief Normalizes a C floating-point literal into a valid OCaml `float`
 * literal.
 *
 * @param[in] raw Raw C float literal string.
 * @param[out] out_buf Destination buffer (`out_cap >= 16`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_normalize_float_literal(const char *raw,
                                                           char *out_buf,
                                                           size_t out_cap);

/**
 * @brief Formats both the OCaml `Ctypes` combinator expression (`ctyp_buf`) and
 * the corresponding `.mli` OCaml type expression (`ml_buf`) for an FFI type.
 *
 * @param[in] ir Enclosing FFI IR (used to resolve struct/union/enum/typedef
 * refs).
 * @param[in] type FFI type descriptor.
 * @param[in] for_out_param Non-zero if parameter is `[out]`/`[inout]` (avoid
 * mapping `char *` to immutable `string`).
 * @param[out] ctyp_buf Output buffer for `Ctypes` value combinator.
 * @param[in] ctyp_cap Capacity of `ctyp_buf`.
 * @param[out] ml_buf Output buffer for OCaml `.mli` type signature.
 * @param[in] ml_cap Capacity of `ml_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_format_type_pair(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type, int for_out_param,
    char *ctyp_buf, size_t ctyp_cap, char *ml_buf, size_t ml_cap);

/**
 * @brief Determines the default zero-value OCaml expression for allocating a
 * pointee `Ctypes` storage slot via `Ctypes.allocate`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] pointee Pointee FFI type (pointer_depth decremented by 1).
 * @param[out] zero_buf Output buffer receiving the zero initializer expression.
 * @param[in] zero_cap Capacity of `zero_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_pointee_zero_expr(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *pointee, char *zero_buf,
    size_t zero_cap);

/**
 * @brief Checks if an FFI parameter is a marshaled `[out]` or `[inout]` typed
 * single-indirection pointer eligible for `Ctypes.allocate` wrapping.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] f Function parameter field.
 * @param[out] out_is_marshaled Receives 1 if eligible, 0 otherwise.
 * @param[out] out_pointee Receives dereferenced pointee type when eligible.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_check_out_param(const cdd_ffi_ir_t *ir,
                                                   const cdd_ffi_field_t *f,
                                                   int *out_is_marshaled,
                                                   cdd_ffi_type_t *out_pointee);

/**
 * @brief Sanitizes raw Doxygen comment text into single-line `odoc`-safe text.
 *
 * @param[in] raw Raw comment or NULL.
 * @param[in] fallback Default summary when `raw` is empty.
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_clean_odoc_summary(const char *raw,
                                                      const char *fallback,
                                                      char *out_buf,
                                                      size_t out_cap);

/**
 * @brief Checks if `type` is an error-code enum (`*_error_t`) present in `ir`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type Function return type.
 * @param[out] out_is_err_enum Receives 1 if error enum, 0 otherwise.
 * @param[out] out_enum_uid Receives capitalized enum module name when matched.
 * @param[in] uid_cap Capacity of `out_enum_uid`.
 * @return CDD_C_SUCCESS on success.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_is_err_enum_return(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type, int *out_is_err_enum,
    char *out_enum_uid, size_t uid_cap);

/**
 * @brief Checks if `type` is `cdd_ffi_error_t` (by value or single pointer).
 *
 * @param[in] type FFI type descriptor.
 * @param[out] out_is_err Receives 1 if `cdd_ffi_error_t` by value, 2 if
 * pointer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_is_ffi_error_type(const cdd_ffi_type_t *type,
                                                     int *out_is_err);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_FFI_EMIT_OCAML_INTERNAL_H */
