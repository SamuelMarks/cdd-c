/**
 * @file cdd_ffi_emit_cobol_internal.h
 * @brief Internal shared scope types and COBOL type classification declarations
 * for the COBOL 2002+ / GnuCOBOL FFI binding emitter.
 */
#ifndef CDD_FFI_EMIT_COBOL_INTERNAL_H
/** @brief Header guard for cdd_ffi_emit_cobol_internal.h */
#define CDD_FFI_EMIT_COBOL_INTERNAL_H

/* clang-format off */
#include "cdd_ffi_emit_cobol.h"
#include "cdd_ffi_emit_common.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Maximum COBOL user-defined word length (30 chars satisfies 30/31
 * limits). */
#define COBOL_MAX_WORD_LEN 30

/** @brief Maximum file basename stem length to stay well within MAX_PATH. */
#define COBOL_MAX_FILE_STEM 48

/**
 * @brief Growable COBOL word registry for collision-free Copybook and
 * subprogram identifiers.
 */
typedef struct cobol_scope_t {
  char **words; /**< Registered uppercase COBOL words */
  size_t count; /**< Active entry count */
  size_t cap;   /**< Allocated capacity */
} cobol_scope_t;

/**
 * @brief Frees all entries in a `cobol_scope_t`.
 *
 * @param[in,out] scope Scope table to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_scope_free(cobol_scope_t *scope);

/**
 * @brief Registers a sanitized COBOL word in `scope`, disambiguating collisions
 * within the 30-character limit.
 *
 * @param[in,out] scope Active COBOL word scope.
 * @param[in] c_ident Source C identifier.
 * @param[in] prefix Optional explicit prefix.
 * @param[out] out_buf Destination buffer (`out_cap >= 8`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_scope_make_unique(cobol_scope_t *scope,
                                                     const char *c_ident,
                                                     const char *prefix,
                                                     char *out_buf,
                                                     size_t out_cap);

/**
 * @brief Sanitizes a C library/module name into a safe lowercase filename stem
 * (`[a-z0-9_]`, `<= COBOL_MAX_FILE_STEM`).
 *
 * @param[in] raw Raw library or module name.
 * @param[in] fallback Default stem if `raw` is NULL/empty.
 * @param[out] out_buf Destination buffer (`out_cap > COBOL_MAX_FILE_STEM`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_sanitize_file_stem(const char *raw,
                                                      const char *fallback,
                                                      char *out_buf,
                                                      size_t out_cap);

/**
 * @brief Looks up a non-function/non-macro IR node by exact C name.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] name C symbol name.
 * @param[out] out_node Receives pointer to matching node, or NULL.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_cobol_find_type_node(const cdd_ffi_ir_t *ir, const char *name,
                         const cdd_ffi_ir_node_t **out_node);

/**
 * @brief Classifies standard C word-width integer typedefs (`size_t`, `long`,
 * etc.) into 1 (`size_t`/`uintptr_t`), 2 (`unsigned long`), 3
 * (`ssize_t`/`ptrdiff_t`/`intptr_t`), 4 (`long`), or 0 (none).
 *
 * @param[in] name Candidate typedef name (may be NULL).
 * @param[out] out_cat Receives category code `0..4`.
 * @return CDD_C_SUCCESS on success, or error code on injected failure.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_classify_word_typedef(const char *name,
                                                         int *out_cat);

/**
 * @brief Maps an FFI type (ignoring `array_size`) to its native-endian COBOL
 * 2002+ / GnuCOBOL `USAGE` or `PIC X(n)` clause.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type FFI type descriptor.
 * @param[in] elem_bytes Known single-element byte size (0 if unknown).
 * @param[out] out_clause Destination buffer for COBOL usage/picture clause.
 * @param[in] clause_cap Capacity of `out_clause`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_map_usage_clause(const cdd_ffi_ir_t *ir,
                                                    const cdd_ffi_type_t *type,
                                                    size_t elem_bytes,
                                                    char *out_clause,
                                                    size_t clause_cap);

/**
 * @brief Emits `<lib_stem>.cpy` COBOL Data Copybook with exact C ABI struct
 * padding (`FILLER PIC X(n)`), `REDEFINES` unions, `OCCURS N TIMES` arrays, and
 * `CONSTANT AS` / `88`-level enums & macros.
 *
 * @param[in] ir Layout-annotated FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] cpy_file Copybook filename (`<lib_stem>.cpy`).
 * @param[in] mod_word Sanitized COBOL module word.
 * @param[in] node_words Parallel array of unique COBOL words for `ir->nodes`.
 * @return CDD_C_SUCCESS on success, or error code on I/O/OOM failure.
 */
NO_DISCARD cdd_c_error_t cdd_cobol_emit_copybook(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *cpy_file, const char *mod_word, char **node_words);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_FFI_EMIT_COBOL_INTERNAL_H */
