/**
 * @file cdd_ffi_ir_extractor_internal.h
 * @brief Internal shared extraction context, fault-injection counters, and
 * cross-TU helper declarations for the FFI IR extractor.
 */
#ifndef CDD_FFI_IR_EXTRACTOR_INTERNAL_H
/** @brief Header guard for cdd_ffi_ir_extractor_internal.h */
#define CDD_FFI_IR_EXTRACTOR_INTERNAL_H

/* clang-format off */
#include "cdd_ffi_ir_extractor.h"
#include "functions/ffi/cdd_ffi_ir_internal.h"
#include "../../classes/parse/cdd_cst_parser.h"
#include "../../functions/parse/preprocessor.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#ifdef CDD_BUILD_TESTS
/** @brief Flag to simulate class name lookup failure in tests. */
extern C_CDD_EXPORT int g_cdd_ffi_fail_class_name;
/** @brief Flag to simulate `is_visited` failure in tests. */
extern C_CDD_EXPORT int g_cdd_ffi_fail_is_visited;
/** @brief Selector to simulate internal extractor step failures in tests. */
extern C_CDD_EXPORT int g_cdd_ffi_extractor_fail;
/** @brief Flag to simulate CST node lookup failure in tests. */
extern C_CDD_EXPORT int g_cdd_ffi_fail_cst_node;
/** @brief Flag to simulate CST token lookup failure in tests. */
extern C_CDD_EXPORT int g_cdd_ffi_fail_token;
#endif

/**
 * @brief Context for merging included header files into FFI IR.
 */
struct IncludeMergeCtx {
  cdd_ffi_ir_t *ir; /**< FFI IR being built */
  const cdd_generate_bindings_config_t
      *config;                        /**< Binding generation config */
  char **visited;                     /**< Array of visited file paths */
  size_t visited_count;               /**< Number of visited paths */
  size_t visited_capacity;            /**< Capacity of visited array */
  cdd_c_error_t err;                  /**< Error code accumulated */
  struct PreprocessorContext *pp_ctx; /**< Preprocessor context */
};

/**
 * @brief Context for collecting header files during directory FFI extraction.
 */
struct DirHeaderCollectCtx {
  char **paths;    /**< Dynamically allocated array of header file paths */
  size_t count;    /**< Number of collected header file paths */
  size_t capacity; /**< Allocated capacity of `paths` */
};

/**
 * @brief Converts a 64-bit signed integer to a string.
 *
 * @param[in] val Value to convert.
 * @param[in,out] buf Output buffer.
 * @param[in] buf_sz Size of output buffer.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_int64_to_str(int64_t val, char *buf,
                                                 size_t buf_sz);

/**
 * @brief Parses a simple C type slice (e.g., `const char *`, `struct Foo *`,
 * `int32_t`) into a `cdd_ffi_type_t`.
 *
 * @param[in] raw Start of C type text.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_type Destination FFI type structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_simple_type_str(
    const char *raw, size_t len, cdd_ffi_type_t *out_type);

/**
 * @brief Splits a single trimmed C declaration/parameter into type and optional
 * name (preserving `[N]` as `array_size` for struct members when
 * `keep_fixed_array != 0`, or decaying to `pointer_depth++` for parameters).
 *
 * @param[in] param_str Trimmed declaration slice (`param_len > 0`).
 * @param[in] param_len Length of `param_str`.
 * @param[in] keep_fixed_array Non-zero for struct members, 0 for parameters.
 * @param[out] out_field Destination field structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_parse_c_decl_item(const char *param_str, size_t param_len,
                             int keep_fixed_array, cdd_ffi_field_t *out_field);

/**
 * @brief Splits a single trimmed C parameter declaration into type and optional
 * name (decaying `[N]` parameter arrays to pointers per ISO C).
 *
 * @param[in] param_str Trimmed parameter slice (`param_len > 0`).
 * @param[in] param_len Length of `param_str`.
 * @param[out] out_field Destination parameter field structure.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_param_item(
    const char *param_str, size_t param_len, cdd_ffi_field_t *out_field);

/**
 * @brief Releases heap allocations owned by a parsed function-pointer
 * `cdd_ffi_type_t` descriptor (`fn_return_type` and `fn_params`).
 *
 * @param[in,out] t Non-NULL function-pointer type descriptor to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_parsed_func_ptr_type_free(cdd_ffi_type_t *t);

/**
 * @brief Parses a C function-pointer declaration/parameter/typedef body of the
 * form `RetType (*Name)(Param1, Param2, ...)` into `out_name` and `out_type`.
 *
 * @param[in] decl Null-terminated declaration text (without trailing `;`).
 * @param[out] out_name Non-NULL pointer receiving duplicated identifier name
 * (or NULL if unnamed).
 * @param[out] out_type Destination FFI type descriptor.
 * @return CDD_C_SUCCESS if matched and parsed, CDD_C_ERROR_NOT_FOUND if `decl`
 * is not a function-pointer declaration, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_parse_c_func_ptr_decl(
    const char *decl, char **out_name, cdd_ffi_type_t *out_type);

/**
 * @brief Parses `content` into a CST tree and extracts single-file FFI exports
 * into `ir`.
 *
 * @param[in,out] ir Target FFI IR structure to populate.
 * @param[in] filename Path to the header file being analyzed.
 * @param[in] content Raw source text of the header file.
 * @param[in] config Optional bindings generation configuration.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_single_file_exports(
    cdd_ffi_ir_t *ir, const char *filename, const char *content,
    const cdd_generate_bindings_config_t *config);

/**
 * @brief Scans raw header text to extract `typedef Ret (*Name)(Args);`
 * function-pointer typedefs, struct callback field signatures, and packed
 * struct attributes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] content Raw C/C++ header content.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_func_ptr_typedefs_and_packed(
    cdd_ffi_ir_t *ir, const char *content);

/**
 * @brief Produces a byte-offset-preserving copy of `src` with C/C++ comments
 * and `#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION` sections blanked to spaces.
 *
 * @param[in] src Raw C/C++ header source text.
 * @param[out] out_clean Newly allocated cleaned buffer (`strlen ==
 * strlen(src)`).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_make_clean_code_view(const char *src,
                                                         char **out_clean);

/**
 * @brief Checks if `name` is a standard C / `<stdint.h>` / `<stddef.h>` builtin
 * typedef that should not be re-emitted as a user typedef node.
 *
 * @param[in] name Candidate typedef alias name.
 * @param[out] out_is_builtin Receives 1 if builtin, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_is_builtin_c_typedef_name(const char *name, int *out_is_builtin);

/**
 * @brief Seeds standard POSIX/ISO `<errno.h>` integer constants into `pp_ctx`
 * when not already defined in the header, enabling deterministic enum constant
 * evaluation (e.g. `EACCES`, `EINVAL`, `ENOMEM`).
 *
 * @param[in,out] pp_ctx Preprocessor context to seed.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_seed_errno_fallbacks(struct PreprocessorContext *pp_ctx);

/**
 * @brief Extracts a preceding Doxygen or C block comment immediately before
 * `decl_offset` in `raw_content`.
 *
 * @param[in] raw_content Original unstripped C header text.
 * @param[in] decl_offset Byte offset of declaration start in `raw_content`.
 * @param[out] out_doc Receives newly allocated docstring or NULL if none.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_preceding_doc(
    const char *raw_content, size_t decl_offset, char **out_doc);

/**
 * @brief Infers parameter `[in]` / `[out]` / `[in,out]` intent from `doc` and
 * SAL annotations in `param_slice`.
 *
 * @param[in] doc Optional function Doxygen comment string.
 * @param[in] param_slice Raw parameter declaration text.
 * @param[in,out] fld Parameter field to annotate.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_apply_param_intent(const char *doc,
                                                       const char *param_slice,
                                                       cdd_ffi_field_t *fld);

/**
 * @brief Enriches `ir` with exact C enum constant values, exact C ABI struct
 * fields, opaque forward declarations, scalar typedefs, and `;`-terminated
 * header function prototypes.
 *
 * @param[in,out] ir Target FFI IR structure.
 * @param[in] raw_content Original C/C++ header source text.
 * @param[in,out] pp_ctx Preprocessor context seeded with file macros.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
NO_DISCARD cdd_c_error_t
cdd_ffi_ir_enrich_c_header_exports(cdd_ffi_ir_t *ir, const char *raw_content,
                                   struct PreprocessorContext *pp_ctx);

/**
 * @brief Recursively extracts exports from an included header file.
 *
 * @param[in] filename File name.
 * @param[in] content File contents string.
 * @param[in,out] ctx Pointer to merge context.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_extract_exports_recursive(
    const char *filename, const char *content, struct IncludeMergeCtx *ctx);

/**
 * @brief Lexical `qsort` comparator for `const char *` header paths.
 *
 * @param[in] a Pointer to first `char *` element.
 * @param[in] b Pointer to second `char *` element.
 * @return Negative, zero, or positive lexical ordering.
 */
int cdd_ffi_ir_compare_header_paths_cmp(const void *a, const void *b);

/**
 * @brief `walk_directory` callback collecting `.h` and `.hpp` header paths.
 *
 * @param[in] path Candidate regular file path.
 * @param[in,out] user_data Pointer to `struct DirHeaderCollectCtx`.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_ir_collect_dir_header_cb(const char *path,
                                                          void *user_data);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_FFI_IR_EXTRACTOR_INTERNAL_H */
