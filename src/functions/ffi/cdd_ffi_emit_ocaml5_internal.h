/**
 * @file cdd_ffi_emit_ocaml5_internal.h
 * @brief Internal shared type resolution structures and native C89 stub helper
 * declarations for the OCaml 5.5 FFI binding emitter.
 */
#ifndef CDD_FFI_EMIT_OCAML5_INTERNAL_H
/** @brief Header guard for cdd_ffi_emit_ocaml5_internal.h */
#define CDD_FFI_EMIT_OCAML5_INTERNAL_H

/* clang-format off */
#include "cdd_ffi_emit_ocaml.h"
#include "cdd_ffi_emit_common.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Maximum file stem capacity for generated OCaml 5.5 artifacts. */
#define OCAML5_MAX_STEM 64

/**
 * @brief Classification of how a parameter or field maps across OCaml 5.5 and
 * C.
 */
typedef enum ocaml5_val_kind {
  OC5_VOID = 0, /**< `void` / `unit` */
  OC5_BOOL,     /**< `bool` */
  OC5_INT,   /**< 63-bit OCaml `int` (`int8..uint16`, `int`, `size_t`, enums) */
  OC5_INT32, /**< Boxed `int32` (`int32_t`) */
  OC5_INT64, /**< Boxed `int64` (`uint32_t`, `int64_t`, `uint64_t`) */
  OC5_FLOAT, /**< Boxed `float` (`float`, `double`) */
  OC5_CSTR,  /**< `const char *` NUL-terminated string (`string`) */
  OC5_BYTES_PTR,     /**< `const uint8_t *` byte buffer (`bytes`) */
  OC5_BIGBYTES_PTR,  /**< `ocaml_orm_bigbytes_t *` (`Bigarray.Array1`) */
  OC5_OPAQUE_HANDLE, /**< Opaque struct pointer (`type t = external "..."`) */
  OC5_POD_STRUCT,    /**< Concrete POD struct (`record`) */
  OC5_FN_PTR,        /**< C callback / function pointer (`nativeint`) */
  OC5_RAW_PTR        /**< Fallback `nativeint` raw pointer */
} ocaml5_val_kind_t;

/**
 * @brief Resolved type mapping metadata for an FFI IR type.
 */
typedef struct ocaml5_resolved_t {
  ocaml5_val_kind_t kind; /**< Categorized marshaling kind */
  char ml_type[384];      /**< OCaml `.ml`/`.mli` type expression */
  char c_decl[384];       /**< C variable type spelling (for pointee/value) */
  char handle_lid[96]; /**< Sanitized lowercase struct name for handles/PODs */
  char raw_c_tag[96];  /**< Original C struct/typedef identifier */
  int is_const;        /**< Non-zero if pointee is `const`-qualified */
  long array_size;     /**< Fixed C array count (`> 0` inside POD structs) */
} ocaml5_resolved_t;

/**
 * @brief Extracts the basename of an input header path for `#include` emission.
 *
 * @param[in] path Full or relative header path (may be NULL or empty).
 * @param[out] out_base Receives pointer to basename segment or default header.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_header_basename(const char *path,
                                                 const char **out_base);

/**
 * @brief Sanitizes raw C/Doxygen prose into single-line `odoc`-safe text
 * (escaping `[`, `]`, `{`, `}`, `@`, and `*)`).
 *
 * @param[in] raw Raw Doxygen comment or NULL.
 * @param[in] fallback Non-NULL default summary when `raw` has no prose.
 * @param[out] out_buf Destination buffer (`out_cap >= 8`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_clean_odoc_summary(const char *raw,
                                                    const char *fallback,
                                                    char *out_buf,
                                                    size_t out_cap);

/**
 * @brief Checks if `name` ends with `suffix`.
 *
 * @param[in] name Non-NULL candidate string.
 * @param[in] suffix Non-NULL suffix string.
 * @param[out] out_match Receives 1 if `name` ends with `suffix`, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_ends_with(const char *name, const char *suffix,
                                           int *out_match);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `cdd_oc5_ends_with`. */
#define cdd_oc5_ends_with(name, suffix, out_match)                             \
  CDD_STEP_CALL(OC5_TU_STEP_TAG ^ __LINE__,                                    \
                cdd_oc5_ends_with((name), (suffix), (out_match)))
#endif

/**
 * @brief Checks whether `fn_node` is a single-argument handle destructor
 * (`*_free`, `*_destroy`, `*_disconnect`, `*_finalize`, `*_close`) for opaque
 * struct `struct_name`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] fn_node Candidate function node.
 * @param[in] struct_name Target C struct name (e.g. `"ocaml_orm_db"`).
 * @param[out] out_is_dtor Receives 1 if destructor for `struct_name`, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_destructor_for(
    const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *fn_node,
    const char *struct_name, int *out_is_dtor);

/**
 * @brief Resolves an FFI type (at effective pointer depth `ptr_depth`) into
 * OCaml 5.5 and C stub marshaling metadata.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] orig Original FFI type descriptor.
 * @param[in] ptr_depth Effective pointer indirection depth to resolve.
 * @param[out] out Resolved type metadata.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_resolve_type(const cdd_ffi_ir_t *ir,
                                              const cdd_ffi_type_t *orig,
                                              int ptr_depth,
                                              ocaml5_resolved_t *out);

/**
 * @brief Checks if a C function parameter is an `[out]` slot (`\@param[out]` or
 * `out_*` pointer) that should be synthesized in C and returned inside `Ok`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] fld Parameter field descriptor.
 * @param[out] out_is_out Receives 1 if synthesizable `[out]` parameter, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_out_param(const cdd_ffi_ir_t *ir,
                                              const cdd_ffi_field_t *fld,
                                              int *out_is_out);

/**
 * @brief Checks if `ret_type` is a direct C error-code enum (`*_error_t` or
 * `c_orm_error_t`) where `0` represents success.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] ret_type Function return type descriptor.
 * @param[out] out_is_err Receives 1 if direct error-enum return, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_error_enum_return(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *ret_type, int *out_is_err);

/**
 * @brief Checks if `[j, j+1]` in `node->fields` is an `[out]` `(uint8_t **,
 * size_t *)` byte-buffer pair that collapses into a single `bytes` return.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node Enclosing function node.
 * @param[in] j Index of candidate `uint8_t **` parameter.
 * @param[out] out_pair Receives 1 if `(uint8_t **, size_t *)` out-pair, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t
cdd_oc5_is_bytes_out_pair(const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *node,
                          size_t j, int *out_pair);

/**
 * @brief Emits a C expression converting an OCaml `value` (`v_expr`) into a C
 * value of `resolved` kind.
 *
 * @param[in,out] fp Output C stream.
 * @param[in] r Resolved type metadata.
 * @param[in] v_expr C expression evaluating to OCaml `value`.
 * @param[in] dst_var Target C variable name to assign.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_IO on write failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_ml_to_c_assign(FILE *fp,
                                                     const ocaml5_resolved_t *r,
                                                     const char *v_expr,
                                                     const char *dst_var);

/**
 * @brief Emits a C statement assigning an OCaml `value` variable (`ml_var`)
 * from a C variable (`c_var`) of `resolved` kind.
 *
 * @param[in,out] fp Output C stream.
 * @param[in] r Resolved type metadata.
 * @param[in] c_var Source C variable name.
 * @param[in] is_owned_heap Non-zero if `char *` must be `free`d after copy.
 * @param[in] ml_var Destination `CAMLlocal` `value` variable name.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_IO on write failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_c_to_ml_assign(FILE *fp,
                                                     const ocaml5_resolved_t *r,
                                                     const char *c_var,
                                                     int is_owned_heap,
                                                     const char *ml_var);

/**
 * @brief Emits file-scope C89 `typedef` declarations for any inline unnamed
 * function-pointer parameters of `node`.
 *
 * @param[in,out] fp Open `<stem>_native_stubs.c` stream.
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node Function IR node.
 * @param[in] fn_lid Sanitized lowercase function identifier.
 * @param[in] is_err_ret Non-zero if `node` returns an error-code enum.
 * @return CDD_C_SUCCESS on success, or error code on I/O/formatting failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_inline_fn_ptr_typedefs(
    FILE *fp, const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *node,
    const char *fn_lid, int is_err_ret);

/**
 * @brief Emits opaque custom-block wrappers, host constant/sizeof/offsetof
 * probes, and POD struct C<->OCaml record converters into
 * `<stem>_native_stubs.c`.
 *
 * @param[in,out] fp Open `<stem>_native_stubs.c` stream.
 * @param[in] ir Enclosing FFI IR.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_type_stubs(FILE *fp,
                                                 const cdd_ffi_ir_t *ir);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_FFI_EMIT_OCAML5_INTERNAL_H */
