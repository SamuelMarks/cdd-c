/**
 * @file simple.c
 * @brief Mock cleanup implementations in simple.c.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <stdlib.h>

#include "simple.h"
#include "cdd_test_helpers/cdd_crt_bridge.h"
/* clang-format on */

/**
 * @brief Releases memory owned by a Haz instance.
 *
 * @param[in,out] haz Pointer to Haz instance to free.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT`.
 */
cdd_c_error_t Haz_cleanup(struct Haz *haz) {
  if (!haz)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  free(haz->bzr);
  free(haz);
  return CDD_C_SUCCESS;
}

/**
 * @brief Releases memory owned by a Foo instance.
 *
 * @param[in,out] foo Pointer to Foo instance to free.
 * @return `CDD_C_SUCCESS` on success, or error code from nested cleanup.
 */
cdd_c_error_t Foo_cleanup(struct Foo *foo) {
  struct Haz *haz;
  if (foo == NULL) {
    return CDD_C_SUCCESS;
  }
  haz = foo->haz;
  free(foo->bar);
  free(foo);
  return Haz_cleanup(haz);
}
