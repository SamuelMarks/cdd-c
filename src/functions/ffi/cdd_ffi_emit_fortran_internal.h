/**
 * @file cdd_ffi_emit_fortran_internal.h
 * @brief Internal shared types and helper declarations for the ISO Fortran
 * 2003/2008 (`ISO_C_BINDING`) FFI binding emitter.
 */
#ifndef CDD_FFI_EMIT_FORTRAN_INTERNAL_H
/** @brief Header guard for cdd_ffi_emit_fortran_internal.h */
#define CDD_FFI_EMIT_FORTRAN_INTERNAL_H

/* clang-format off */
#include "cdd_ffi_emit_fortran.h"
#include "cdd_ffi_emit_common.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief ISO Fortran maximum identifier length (Fortran 2003/2008). */
#define FORTRAN_MAX_IDENT_LEN 63

/** @brief Maximum column width before free-form `&` continuation wrapping. */
#define FORTRAN_WRAP_COL 120

/**
 * @brief Case-insensitive scope symbol table to disambiguate C identifiers like
 * `Foo` vs `foo` in Fortran's case-insensitive namespace.
 */
typedef struct fortran_scope_t {
  char **names; /**< Array of lowercase Fortran names registered in scope */
  size_t count; /**< Number of registered names */
  size_t cap;   /**< Allocated capacity of `names` */
} fortran_scope_t;

/**
 * @brief Frees all entries in a `fortran_scope_t`.
 *
 * @param[in,out] scope Scope table to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_scope_free(fortran_scope_t *scope);

/**
 * @brief Registers a sanitized lowercase identifier in `scope`, appending `_2`,
 * `_3`, ... on case-insensitive collision while staying `<= 63` characters.
 *
 * @param[in,out] scope Active Fortran scope table.
 * @param[in,out] io_ident Identifier buffer (`ident_cap >= 64`) to disambiguate
 * and register.
 * @param[in] ident_cap Capacity of `io_ident`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_scope_register(fortran_scope_t *scope,
                                                    char *io_ident,
                                                    size_t ident_cap);

/**
 * @brief Formats a `printf`-style line and writes it via
 * `cdd_fortran_write_wrapped_line`.
 *
 * @param[in,out] fp Open output file stream.
 * @param[in] fmt Printf-style format string.
 * @return CDD_C_SUCCESS on success, or error code on formatting/I/O failure.
 */
#if defined(__GNUC__) || defined(__clang__)
NO_DISCARD cdd_c_error_t cdd_fortran_write_line_fmt(FILE *fp, const char *fmt,
                                                    ...)
    __attribute__((format(printf, 2, 3)));
#else
NO_DISCARD cdd_c_error_t cdd_fortran_write_line_fmt(FILE *fp, const char *fmt,
                                                    ...);
#endif

/**
 * @brief Normalizes a C integer/enum literal (including C23 hex `0x`, octal
 * `0`, binary `0b`, and `'` digit separators) into an ISO Fortran 2008 constant
 * expression.
 *
 * @param[in] raw Raw C integer literal string.
 * @param[in] kind_name Fortran kind parameter (e.g. `"C_INT"` or
 * `"C_INT64_T"`).
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_normalize_int_literal(
    const char *raw, const char *kind_name, char *out_buf, size_t out_cap);

/**
 * @brief Normalizes a C floating-point literal into a Fortran `REAL(C_DOUBLE)`
 * literal.
 *
 * @param[in] raw Raw C float literal.
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_normalize_float_literal(const char *raw,
                                                             char *out_buf,
                                                             size_t out_cap);

/**
 * @brief Maps an unindirected (`pointer_depth == 0`, `array_size <= 0`) FFI
 * base type to its Fortran `ISO_C_BINDING` specifier and records its required
 * `IMPORT ::` symbol.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] type FFI type descriptor (base kind).
 * @param[out] out_spec Destination buffer for Fortran type specifier.
 * @param[in] spec_cap Capacity of `out_spec`.
 * @param[in,out] io_imports Optional `IMPORT ::` accumulator buffer (may be
 * NULL).
 * @param[in] imports_cap Capacity of `io_imports`.
 * @param[out] out_is_bindable Receives 1 if passable as typed pointee, 0 if
 * opaque/void.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_map_base_type(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_type_t *type,
    char *out_spec, size_t spec_cap, char *io_imports, size_t imports_cap,
    int *out_is_bindable);

/**
 * @brief Formats a dummy argument declaration inside a `BIND(C)` `INTERFACE`
 * block with exact ISO Fortran 2003/2008 `VALUE`, `INTENT`, and `DIMENSION`
 * attributes.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] fld Parameter field descriptor.
 * @param[in] arg_name Sanitized Fortran dummy argument name.
 * @param[out] out_decl Destination buffer for full declaration line.
 * @param[in] decl_cap Capacity of `out_decl`.
 * @param[in,out] io_imports `IMPORT ::` symbol list accumulator.
 * @param[in] imports_cap Capacity of `io_imports`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_format_param_decl(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_field_t *fld,
    const char *arg_name, char *out_decl, size_t decl_cap, char *io_imports,
    size_t imports_cap);

/**
 * @brief Formats a function return type declaration inside a `BIND(C)`
 * `FUNCTION ... RESULT(cdd_ret_)` block.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] ret_type Return FFI type descriptor.
 * @param[out] out_spec Destination buffer for return Fortran type specifier.
 * @param[in] spec_cap Capacity of `out_spec`.
 * @param[in,out] io_imports `IMPORT ::` symbol list accumulator.
 * @param[in] imports_cap Capacity of `io_imports`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_format_return_spec(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_type_t *ret_type,
    char *out_spec, size_t spec_cap, char *io_imports, size_t imports_cap);

/**
 * @brief Checks if a function parameter is mapped as a `const char *` C string
 * (`CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(IN)`).
 *
 * @param[in] fld Parameter field descriptor.
 * @param[out] out_is_cstr Receives 1 if C string input, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_fortran_is_const_cstr_param(const cdd_ffi_field_t *fld, int *out_is_cstr);

/**
 * @brief Checks if a function return type is `const char *` / `char *` eligible
 * for Fortran `CHARACTER(LEN=:), ALLOCATABLE` conversion in `CONTAINS`.
 *
 * @param[in] ret_type Return type descriptor.
 * @param[out] out_is_cstr_ret Receives 1 if `char *` return, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_is_cstr_return(
    const cdd_ffi_type_t *ret_type, int *out_is_cstr_ret);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_FFI_EMIT_FORTRAN_INTERNAL_H */
