/**
 * @file c_cdd_stdbool.h
 * @brief Cross-compiler C89 boolean compatibility header for test mocks.
 */
#ifndef C_CDD_STDBOOL_H_INTERNAL
#define C_CDD_STDBOOL_H_INTERNAL

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */
/* clang-format off */
#include <stddef.h>
#if (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) || (defined(_MSC_VER) && _MSC_VER >= 1800) || defined(__GNUC__) || defined(__clang__)
#include <stdbool.h>
#endif
/* clang-format on */
#if !((defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) ||            \
      (defined(_MSC_VER) && _MSC_VER >= 1800) || defined(__GNUC__) ||          \
      defined(__clang__))
/** @brief Fallback C89 boolean storage type. */
typedef unsigned char _c_cdd_bool;

#ifdef bool
#undef bool
#endif
#ifdef true
#undef true
#endif
#ifdef false
#undef false
#endif

/**
 * @brief Macro bool.
 */
#define bool _c_cdd_bool
/**
 * @brief Macro true.
 */
#define true 1
/**
 * @brief Macro false.
 */
#define false 0
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */
#endif
