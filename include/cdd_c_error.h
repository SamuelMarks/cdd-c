/**
 * @file cdd_c_error.h
 * @brief Core cdd c error definitions and implementation.
 */
#ifndef CDD_C_ERROR_H
#define CDD_C_ERROR_H

/* clang-format off */
#include "c_cdd/no_discard.h"
#ifndef C_CDD_EXPORT
#include "c_cdd_export.h"
#endif
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */
/**
 * @brief Global error enumeration for cdd-c project.
 */
typedef enum NO_DISCARD_TYPE cdd_c_error {
  /** @brief Force signed underlying integer type. */
  CDD_C_ERROR_FORCE_SIGNED = -1,
  /** @brief Operation succeeded. */
  CDD_C_SUCCESS = 0,
  /** @brief Out of memory. */
  CDD_C_ERROR_MEMORY = 1,
  /** @brief Invalid argument passed to function. */
  CDD_C_ERROR_INVALID_ARGUMENT = 2,
  /** @brief Input/output failure. */
  CDD_C_ERROR_IO = 3,
  /** @brief System or OS-level failure. */
  CDD_C_ERROR_SYSTEM = 4,
  /** @brief Requested item was not found. */
  CDD_C_ERROR_NOT_FOUND = 5,
  /** @brief Parsing failed. */
  CDD_C_ERROR_PARSE = 6,
  /** @brief Unknown or unspecified error. */
  CDD_C_ERROR_UNKNOWN = 7
} cdd_c_error_t NO_DISCARD_TYPEDEF;

/** @brief Alias for unsupported specification features or selectors. */
#define CDD_C_ERROR_NOT_SUPPORTED CDD_C_ERROR_UNKNOWN

/** @brief Scratch error code storing the status of the most recent operation */
extern C_CDD_EXPORT cdd_c_error_t g_cdd_last_alloc_err;

/**
 * @brief Converts a cdd_c_error_t to a string.
 *
 * @param[in] err The error code.
 * @param[out] out The output string pointer.
 * @return cdd_c_error_t CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT
 * otherwise.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_c_strerror(cdd_c_error_t err,
                                                     const char **out);

/**
 * @brief Preserves the first non-success error code across primary and cleanup
 * steps.
 *
 * @param[in] primary Primary operation status code.
 * @param[in] cleanup_rc Cleanup operation status code.
 * @return `primary` when `primary != CDD_C_SUCCESS`, otherwise `cleanup_rc`.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_c_keep_err(cdd_c_error_t primary,
                                                     cdd_c_error_t cleanup_rc);

/**
 * @brief Branchless C89 first-error preservation macro for status variables.
 *
 * Preserves `primary` when `primary != CDD_C_SUCCESS` and evaluates
 * `cleanup_rc` unconditionally once without introducing a conditional branch.
 * `primary` must be a side-effect-free `cdd_c_error_t` variable.
 *
 * @param[in] primary Primary status variable (`cdd_c_error_t`).
 * @param[in] cleanup_rc Cleanup status expression (`cdd_c_error_t`).
 */
#define CDD_C_FIRST_ERR(primary, cleanup_rc)                                   \
  ((cdd_c_error_t)((((primary) != CDD_C_SUCCESS) * (int)(primary)) +           \
                   (((primary) == CDD_C_SUCCESS) * (int)(cleanup_rc))))

#ifdef CDD_BUILD_TESTS
/** @brief Countdown counter for step-level error-percolation fault injection in
 * tests. */
extern C_CDD_EXPORT int g_cdd_step_fail;

/** @brief Caller source line tag captured at leaf-helper callsites in tests. */
extern C_CDD_EXPORT int g_cdd_step_caller_id;

/** @brief Monotonic fault-sweep generation counter for O(1) table resets. */
extern C_CDD_EXPORT unsigned long g_cdd_step_run_id;

/**
 * @brief Per-callsite bounded fault-injection countdown helper for arbitrary
 * step counters called inside tight loops.
 *
 * Caps repeated `*counter_ptr` decrements at the exact same `(site_id,
 * caller_id)` pair within a single fault-injection run using O(1) generation
 * numbering without GNU extensions or per-iteration table `memset`.
 *
 * @param[in,out] counter_ptr Countdown fault counter to decrement.
 * @param[in] site_id Source line identifier of the callee fault point.
 * @param[in] caller_id Explicit caller tag, or 0 to consume
 * `g_cdd_step_caller_id`.
 * @param[in] fail_rc Error code returned when `*counter_ptr` decrements to 0.
 * @return `fail_rc` when `*counter_ptr` reaches 0, else `CDD_C_SUCCESS`.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_step_fail_hit_ptr(
    int *counter_ptr, int site_id, int caller_id, cdd_c_error_t fail_rc);

/**
 * @brief Per-callsite bounded fault-injection countdown helper for
 * `g_cdd_step_fail` in leaf predicates called inside tight token/byte loops.
 *
 * @param[in] site_id Source line identifier of the callee fault point.
 * @param[in] caller_id Explicit caller tag, or 0 to consume
 * `g_cdd_step_caller_id`.
 * @return `CDD_C_ERROR_UNKNOWN` when `g_cdd_step_fail` decrements to 0, else
 * `CDD_C_SUCCESS`.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_step_fail_hit(int site_id,
                                                        int caller_id);

/**
 * @brief Starts a fresh fault-injection run for `g_cdd_step_fail` in O(1).
 *
 * @param[in] val Initial countdown step index (`>= 0`).
 */
#define CDD_STEP_FAIL_BEGIN(val)                                               \
  do {                                                                         \
    ++g_cdd_step_run_id;                                                       \
    g_cdd_step_caller_id = 0;                                                  \
    g_cdd_step_fail = (val);                                                   \
  } while (0)

/**
 * @brief Stores `caller_id` into `g_cdd_step_caller_id` across a C89
 * function-call sequence point.
 *
 * @param[in] caller_id Caller source line identifier.
 * @return 0.
 */
C_CDD_EXPORT int test_cdd_step_set_caller(int caller_id);

/**
 * @brief Records `line_tag` in `g_cdd_step_caller_id` before evaluating
 * `call_expr` using a sequence-point-safe ISO C89 comma expression.
 *
 * @param[in] line_tag Caller source line identifier.
 * @param[in] call_expr Function call expression returning `cdd_c_error_t`.
 */
#define CDD_STEP_CALL(line_tag, call_expr)                                     \
  (test_cdd_step_set_caller((int)(line_tag)), (call_expr))

/** @brief Evaluates to non-zero when a callsite-deduplicated step fault fires.
 */
#define CDD_STEP_FAIL_TRIGGERED()                                              \
  (g_cdd_step_fail > 0 && cdd_step_fail_hit(__LINE__, 0) != CDD_C_SUCCESS)
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_C_ERROR_H */
