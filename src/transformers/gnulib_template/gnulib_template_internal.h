/**
 * @file gnulib_template_internal.h
 * @brief Internal declarations for Autoconf `config_h.in`, Gnulib `.in.h`, and
 * Glibc `.gl.h` CST template lowering (`CDD_PASS_GNULIB`).
 */
#ifndef CDD_TRANSFORMERS_GNULIB_TEMPLATE_INTERNAL_H
#define CDD_TRANSFORMERS_GNULIB_TEMPLATE_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_cst_transform.h"
#include "transformers/c_lowering/c_lowering_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Checks whether NUL-terminated `key` equals `slice[0..slice_len)`.
 *
 * @param[in] key Candidate NUL-terminated macro name (may be NULL).
 * @param[in] slice Target identifier slice.
 * @param[in] slice_len Length of `slice` in bytes.
 * @param[out] out_eq Set to 1 on exact match, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_key_matches(const char *key,
                                                const char *slice,
                                                size_t slice_len, int *out_eq);

/**
 * @brief Lowers Autoconf `config_h.in` `#undef` directives, outer header
 * guards, and prepended/appended `#include` directives in `tree`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Active transformation configuration.
 * @param[out] out_mutated Set to 1 if any token or node in `tree` was modified.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_autoconf_config(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated);

/**
 * @brief Instantiates Gnulib `.in.h` `@VAR@` placeholders, lowers/elides
 * `# @INCLUDE_NEXT@`, folds `#if` feature macros, and splices canonical Gnulib
 * snippet marker comments (`c++defs.h`, `arg-nonnull.h`, `warn-on-use.h`).
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Active transformation configuration.
 * @param[out] out_mutated Set to 1 if any token or trivia in `tree` changed.
 * @return CDD_C_SUCCESS on success, or error code on unresolved `@VAR@`/IO/OOM.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_inh_template(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated);

/**
 * @brief Lowers Glibc-shared `.h` / `-skeleton.c` templates into Gnulib `.gl.h`
 * headers (`libc_hidden_*` stripping, `<malloc/dynarray.h>` -> `.gl.h`
 * rewriting, and `__always_inline` / `__glibc_likely` / `__attribute_*__`
 * lowering).
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Active transformation configuration.
 * @param[out] out_mutated Set to 1 if any token in `tree` was modified.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_gnulib_apply_glibc_glh(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int *out_mutated);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_GNULIB_TEMPLATE_INTERNAL_H */
