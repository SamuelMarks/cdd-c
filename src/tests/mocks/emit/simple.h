/**
 * @file simple.h
 * @brief Unit tests and mocks in simple.h.
 */
#ifndef C_CDD_TESTS_MOCKS_SIMPLE_H
#define C_CDD_TESTS_MOCKS_SIMPLE_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "cdd_c_error.h"
#include "simple_mocks_export.h"
/* clang-format on */

/** \brief mock */
struct Haz {
  char *bzr;
};

extern SIMPLE_MOCKS_EXPORT cdd_c_error_t Haz_cleanup(struct Haz *);

/** @brief Test definition Foo. */
struct Foo {
  char *bar;
  int can;
  struct Haz *haz;
};

extern SIMPLE_MOCKS_EXPORT cdd_c_error_t Foo_cleanup(struct Foo *);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !C_CDD_TESTS_MOCKS_SIMPLE_H */
