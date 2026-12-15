/**
 * @file test_cdd_cst_emit_unit2.c
 * @brief Unit tests and mocks in test_cdd_cst_emit_unit2.c.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "c_cdd_export.h"
#include <stdlib.h>
/* clang-format on */

/* Moved extern declarations for C89 compliance */

/*  (moved to global) */

/* Mmm, we shouldn't define this here, we can't easily mock malloc since other
 * things use it, but wait! We can define a test specific cdd_cst_emit function
 * or just not hit 100% lines in cdd_cst_emit without doing a LD_PRELOAD.
 * Actually, I am missing 8 branches... */
