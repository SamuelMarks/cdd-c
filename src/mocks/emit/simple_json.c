/**
 * @file simple_json.c
 * @brief Unit tests and mocks in simple_json.c.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/safe_crt.h"
#include "cdd_c_error.h"
#include "c_cdd/json_dom.h"
#include "cdd_test_helpers/cdd_crt_bridge.h"
#include "simple_json.h"
#include "cdd_src_mocks_export.h"

#include <c89stringutils_string_extras.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifndef va_copy
#if defined(_MSC_VER) || defined(__GNUC__)
/** @brief Copies a va_list object. */
#define va_copy(dest, src) (dest = src)
#else
/**
 * @brief Macro va_copy.
 * @param[in] dest Macro argument dest.
 * @param[in] src Macro argument src.
 */
#define va_copy(dest, src) memcpy(&dest, &src, sizeof(va_list))
#endif
#endif

#ifndef c89stringutils_jasprintf
/**
 * @brief Macro c89stringutils_jasprintf.
 */
#define c89stringutils_jasprintf jasprintf
#endif

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) && !defined(strdup)
/** @brief Maps strdup to _strdup on MSVC. */
#define strdup _strdup
#endif

#ifdef CDD_BUILD_TESTS
/** @brief Fault-injection counter for simple_json allocations. */
CDD_SRC_MOCKS_EXPORT int g_simple_json_fail_alloc = 0;
/** @brief Fault-injection counter for simple_json stream output. */
CDD_SRC_MOCKS_EXPORT int g_simple_json_fail_io = 0;
/** @brief Fault-injection counter for simple_json error-percolation steps. */
CDD_SRC_MOCKS_EXPORT int g_simple_json_fail_step = 0;

/**
 * @brief Fault-injecting wrapper around `malloc`.
 * @param[in] size Allocation size in bytes.
 * @return Allocated buffer or NULL on simulated OOM.
 */
static void *test_malloc(size_t size) {
  if (g_simple_json_fail_alloc > 0) {
    g_simple_json_fail_alloc--;
    if (g_simple_json_fail_alloc == 0)
      return NULL;
  }
  return malloc(size);
}

/**
 * @brief Fault-injecting wrapper around `calloc`.
 * @param[in] count Element count.
 * @param[in] size Element size in bytes.
 * @return Zeroed buffer or NULL on simulated OOM.
 */
static void *test_calloc(size_t count, size_t size) {
  if (g_simple_json_fail_alloc > 0) {
    g_simple_json_fail_alloc--;
    if (g_simple_json_fail_alloc == 0)
      return NULL;
  }
  return calloc(count, size);
}

/**
 * @brief Fault-injecting wrapper around `strdup`.
 * @param[in] s Source string.
 * @return Duplicated string or NULL on simulated OOM.
 */
static char *test_strdup(const char *s) {
  size_t len;
  if (g_simple_json_fail_alloc > 0) {
    g_simple_json_fail_alloc--;
    if (g_simple_json_fail_alloc == 0)
      return NULL;
  }
  len = strlen(s) + 1;
  return (char *)memcpy(malloc(len), s, len);
}

/**
 * @brief Fault-injecting wrapper around `jasprintf`.
 * @param[in,out] unto Destination string pointer.
 * @param[in] fmt Format string.
 * @return Number of bytes written or -1 on error.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
static int
test_jasprintf(char **unto, const char *fmt, ...) {
  char *new_part = NULL;
  int rc = -1;

  if (g_simple_json_fail_alloc <= 0 || --g_simple_json_fail_alloc != 0) {
    va_list args;
    va_start(args, fmt);
    rc = c89stringutils_vasprintf(&new_part, fmt, args);
    va_end(args);
  }

  if (rc >= 0) {
    rc = c89stringutils_jasprintf(unto, "%s", new_part);
    free(new_part);
  } else if (*unto) {
    free(*unto);
    *unto = NULL;
  }
  return rc;
}

/**
 * @brief Fault-injecting wrapper around `fputs`.
 * @param[in] s String to write.
 * @param[in,out] fh Output stream.
 * @return Non-negative on success, or EOF on simulated IO failure.
 */
static int test_mock_fputs(const char *s, FILE *fh) {
  if (g_simple_json_fail_io > 0) {
    g_simple_json_fail_io--;
    if (g_simple_json_fail_io == 0)
      return EOF;
  }
  return fputs(s, fh);
}

/**
 * @brief Fault-injecting wrapper around `fprintf`.
 * @param[in,out] fh Output stream.
 * @param[in] fmt Format string.
 * @return Bytes written, or -1 on simulated IO failure.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
static int
test_mock_fprintf(FILE *fh, const char *fmt, ...) {
  va_list args;
  int rc;
  if (g_simple_json_fail_io > 0) {
    g_simple_json_fail_io--;
    if (g_simple_json_fail_io == 0)
      return -1;
  }
  va_start(args, fmt);
  rc = vfprintf(fh, fmt, args);
  va_end(args);
  return rc;
}

#undef malloc
/** @brief Redirects `malloc` to `test_malloc` for fault injection. */
#define malloc test_malloc
#undef calloc
/** @brief Redirects `calloc` to `test_calloc` for fault injection. */
#define calloc test_calloc
#undef strdup
/** @brief Redirects `strdup` to `test_strdup` for fault injection. */
#define strdup test_strdup
#undef c89stringutils_jasprintf
/** @brief Redirects `c89stringutils_jasprintf` to `test_jasprintf` for fault
 * injection. */
#define c89stringutils_jasprintf test_jasprintf
#undef fputs
/** @brief Redirects `fputs` to `test_mock_fputs` for fault injection. */
#define fputs test_mock_fputs
#undef fprintf
/** @brief Redirects `fprintf` to `test_mock_fprintf` for fault injection. */
#define fprintf test_mock_fprintf
#endif

/**
 * @brief Helper function quote_or_null.
 * @param[in] s Parameter s.
 * @param[in,out] s1 Parameter s1.
 * @return Result status or value.
 */
static cdd_c_error_t quote_or_null(const char *s, char **s1) {
  size_t n;
  size_t i;
  if (s == NULL) {
    *s1 = strdup("(null)");
    if (*s1 == NULL)
      return CDD_C_ERROR_MEMORY;
    return CDD_C_SUCCESS;
  }
  n = strlen(s);
  *s1 = (char *)malloc((n + 3) * sizeof(char));
  if (*s1 == NULL)
    return CDD_C_ERROR_MEMORY;
  (*s1)[0] = '"';
  for (i = 0; i < n; ++i)
    (*s1)[i + 1] = s[i];
  (*s1)[n + 1] = '"';
  (*s1)[n + 2] = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Helper function c_str_eq.
 * @param[in] s0 Parameter s0.
 * @param[in] s1 Parameter s1.
 * @return Result status or value.
 */
static cdd_c_error_t c_str_eq(const char *s0, const char *s1) {
  return ((s0 == NULL && s1 == NULL) ||
          (s0 != NULL && s1 != NULL && strcmp(s0, s1) == 0))
             ? CDD_C_SUCCESS
             : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Populates the default Tank enum value.
 */
cdd_c_error_t Tank_default(enum Tank *out) {
  if (out)
    *out = Tank_BIG;
  return CDD_C_SUCCESS;
}

/**
 * @brief Converts a Tank enum value to a newly allocated string.
 */
cdd_c_error_t Tank_to_str(const enum Tank tank, char **str) {
  if (str == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (tank) {
  case Tank_BIG:
    *str = strdup("BIG");
    break;
  case Tank_SMALL:
    *str = strdup("SMALL");
    break;
  case Tank_UNKNOWN:
  default:
    *str = strdup("UNKNOWN");
    break;
  }

  if (*str == NULL)
    return CDD_C_ERROR_MEMORY;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a Tank enum value from a string.
 */
cdd_c_error_t Tank_from_str(const char *str, enum Tank *val) {
#ifdef CDD_BUILD_TESTS
  if (g_simple_json_fail_step > 0 && --g_simple_json_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (val == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  else if (str == NULL)
    *val = Tank_UNKNOWN;
  else if (strcmp(str, "BIG") == 0)
    *val = Tank_BIG;
  else if (strcmp(str, "SMALL") == 0)
    *val = Tank_SMALL;
  else if (strcmp(str, "UNKNOWN") == 0)
    *val = Tank_UNKNOWN;
  else
    *val = Tank_UNKNOWN;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a HazE struct and its members.
 */
cdd_c_error_t HazE_cleanup(struct HazE *haz_e) {
  if (haz_e == NULL)
    return CDD_C_SUCCESS;

  free(haz_e->bzr);
  free(haz_e);
#ifdef CDD_BUILD_TESTS
  if (g_simple_json_fail_step > 0 && --g_simple_json_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  return CDD_C_SUCCESS;
}

/**
 * @brief Allocates a default HazE instance.
 */
cdd_c_error_t HazE_default(struct HazE **haz_e) {
  if (haz_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *haz_e = malloc(sizeof(**haz_e));
  if (*haz_e == NULL)
    return CDD_C_ERROR_MEMORY;
  (*haz_e)->tank = Tank_BIG;
  (*haz_e)->bzr = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Deep-copies a HazE instance.
 */
cdd_c_error_t HazE_deepcopy(const struct HazE *haz_e_original,
                            struct HazE **haz_e_dest) {
  if (haz_e_dest == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (haz_e_original == NULL) {
    *haz_e_dest = NULL;
    return CDD_C_SUCCESS;
  }
  *haz_e_dest = malloc(sizeof(**haz_e_dest));
  if (*haz_e_dest == NULL)
    return CDD_C_ERROR_MEMORY;

  if (haz_e_original->bzr == NULL) {
    (*haz_e_dest)->bzr = NULL;
  } else {
    (*haz_e_dest)->bzr = strdup(haz_e_original->bzr);
    if ((*haz_e_dest)->bzr == NULL) {
      free(*haz_e_dest);
      *haz_e_dest = NULL;
      return CDD_C_ERROR_MEMORY;
    }
  }
  (*haz_e_dest)->tank = haz_e_original->tank;
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes JSON representation of HazE to a stream.
 */
cdd_c_error_t HazE_display(const struct HazE *haz_e, FILE *fh) {
  char *s = NULL;
  int io_rc;
  cdd_c_error_t rc;
  if (fh == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = HazE_to_json(haz_e, &s);
  if (rc != CDD_C_SUCCESS) {
    free(s);
    return rc;
  }
  io_rc = fprintf(fh, "%s\n", s);
  free(s);
  return (io_rc < 0) ? CDD_C_ERROR_IO : CDD_C_SUCCESS;
}

/**
 * @brief Writes debug representation of HazE to a stream.
 */
cdd_c_error_t HazE_debug(const struct HazE *haz_e, FILE *fh) {
  char *quoted = NULL;
  int io_rc;
  cdd_c_error_t rc;
  if (fh == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (haz_e == NULL)
    return (fputs("<null HazE>\n", fh) < 0) ? CDD_C_ERROR_IO : CDD_C_SUCCESS;
  rc = quote_or_null(haz_e->bzr, &quoted);
  if (rc != CDD_C_SUCCESS)
    return rc;
  io_rc = fprintf(fh,
                  "struct HazE dbg = {\n"
                  "  /* const char * */ bzr = %s,\n"
                  "  /* enum Tank */ tank = %d\n"
                  "};\n",
                  quoted, (int)haz_e->tank);
  free(quoted);
  return (io_rc < 0) ? CDD_C_ERROR_IO : CDD_C_SUCCESS;
}

/**
 * @brief Tests structural equality of two HazE instances.
 */
cdd_c_error_t HazE_eq(const struct HazE *haz_e0, const struct HazE *haz_e1) {
  if (haz_e0 == NULL || haz_e1 == NULL)
    return haz_e0 == haz_e1 ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;

  if (haz_e0->tank != haz_e1->tank)
    return CDD_C_ERROR_UNKNOWN;
#ifdef CDD_BUILD_TESTS
  if (g_simple_json_fail_step > 0 && --g_simple_json_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  return c_str_eq(haz_e0->bzr, haz_e1->bzr);
}

/**
 * @brief Serializes a HazE instance to JSON.
 */
cdd_c_error_t HazE_to_json(const struct HazE *haz_e, char **json) {
  char *tank_str = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int jrc;

  if (json == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (haz_e == NULL) {
    jrc = c89stringutils_jasprintf(json, "null");
    return (jrc < 0) ? CDD_C_ERROR_MEMORY : CDD_C_SUCCESS;
  }

  jrc = c89stringutils_jasprintf(json, "{");
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  if (haz_e->bzr) {
    jrc = c89stringutils_jasprintf(json, "\"bzr\": \"%s\"", haz_e->bzr);
  } else {
    jrc = c89stringutils_jasprintf(json, "\"bzr\": null");
  }
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, ",");
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  rc = Tank_to_str(haz_e->tank, &tank_str);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, "\"tank\": \"%s\"", tank_str);
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, "}");
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
  }

cleanup:
  if (rc != CDD_C_SUCCESS && *json != NULL) {
    free(*json);
    *json = NULL;
  }
  free(tank_str);
  return rc;
}

/**
 * @brief Deserializes a HazE instance from a JSON_Object.
 */
cdd_c_error_t HazE_from_jsonObject(const JSON_Object *jsonObject,
                                   struct HazE **haz_e) {
  const char *bzr_str = NULL;
  const char *tank_str = NULL;
  enum Tank tank_val = Tank_UNKNOWN;
  struct HazE *new_haz;
  cdd_c_error_t rc;
  cdd_c_error_t opt_rc;

  if (jsonObject == NULL || haz_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_object_get_string(jsonObject, "tank", &tank_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  }
  rc = Tank_from_str(tank_str, &tank_val);
  if (rc != CDD_C_SUCCESS)
    return rc;

  new_haz = malloc(sizeof(*new_haz));
  if (new_haz == NULL)
    return CDD_C_ERROR_MEMORY;

  opt_rc = cdd_json_object_get_string(jsonObject, "bzr", &bzr_str);
  if (opt_rc == CDD_C_SUCCESS) {
    new_haz->bzr = strdup(bzr_str);
    if (new_haz->bzr == NULL) {
      free(new_haz);
      return CDD_C_ERROR_MEMORY;
    }
    new_haz->tank = tank_val;
    *haz_e = new_haz;
    return opt_rc;
  }
  new_haz->bzr = NULL;
  new_haz->tank = tank_val;
  *haz_e = new_haz;
  return CDD_C_SUCCESS;
}

/**
 * @brief Deserializes a HazE instance from a JSON string.
 */
cdd_c_error_t HazE_from_json(const char *json, struct HazE **haz_e) {
  JSON_Value *root = NULL;
  JSON_Object *jsonObject = NULL;
  cdd_c_error_t rc;

  if (json == NULL || haz_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_parse_string(json, &root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  }

  rc = cdd_json_value_get_object(root, &jsonObject);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }

  rc = HazE_from_jsonObject(jsonObject, haz_e);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  return cdd_json_value_free(root);
}

/**
 * @brief Frees a FooE struct and its owned members.
 */
cdd_c_error_t FooE_cleanup(struct FooE *foo_e) {
  struct HazE *haz;
  if (foo_e == NULL)
    return CDD_C_SUCCESS;
  haz = foo_e->haz;
  free(foo_e->bar);
  free(foo_e);
  return HazE_cleanup(haz);
}

/**
 * @brief Allocates a default FooE instance.
 */
cdd_c_error_t FooE_default(struct FooE **foo_e) {
  cdd_c_error_t rc;
  if (foo_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  *foo_e = malloc(sizeof(**foo_e));
  if (*foo_e == NULL)
    return CDD_C_ERROR_MEMORY;

  memset(*foo_e, 0, sizeof(**foo_e));

  rc = HazE_default(&(*foo_e)->haz);
  if (rc != CDD_C_SUCCESS) {
    free(*foo_e);
    *foo_e = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Deep-copies a FooE instance.
 */
cdd_c_error_t FooE_deepcopy(const struct FooE *foo_e_original,
                            struct FooE **foo_e_dest) {
  struct FooE *new_foo;
  if (foo_e_dest == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (foo_e_original == NULL) {
    *foo_e_dest = NULL;
    return CDD_C_SUCCESS;
  }

  new_foo = calloc(1, sizeof(*new_foo));
  if (new_foo == NULL)
    return CDD_C_ERROR_MEMORY;

  if (foo_e_original->bar != NULL) {
    new_foo->bar = strdup(foo_e_original->bar);
    if (new_foo->bar == NULL) {
      free(new_foo);
      return CDD_C_ERROR_MEMORY;
    }
  }

  new_foo->can = foo_e_original->can;

  if (foo_e_original->haz) {
    cdd_c_error_t deep_rc = HazE_deepcopy(foo_e_original->haz, &new_foo->haz);
    if (deep_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(deep_rc, FooE_cleanup(new_foo));
    }
  }

  *foo_e_dest = new_foo;
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes JSON representation of FooE to a stream.
 */
cdd_c_error_t FooE_display(const struct FooE *foo_e, FILE *fh) {
  char *s = NULL;
  int io_rc;
  cdd_c_error_t rc;
  if (fh == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = FooE_to_json(foo_e, &s);
  if (rc != CDD_C_SUCCESS) {
    free(s);
    return rc;
  }
  io_rc = fprintf(fh, "%s\n", s);
  free(s);
  return (io_rc < 0) ? CDD_C_ERROR_IO : CDD_C_SUCCESS;
}

/**
 * @brief Writes debug representation of FooE to a stream.
 */
cdd_c_error_t FooE_debug(const struct FooE *foo_e, FILE *fh) {
  char *quoted = NULL;
  int io_rc;
  cdd_c_error_t rc;
  if (fh == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (foo_e == NULL)
    return (fputs("<null FooE>\n", fh) < 0) ? CDD_C_ERROR_IO : CDD_C_SUCCESS;
  rc = quote_or_null(foo_e->bar, &quoted);
  if (rc != CDD_C_SUCCESS)
    return rc;
  io_rc = fprintf(fh,
                  "struct FooE dbg = {\n"
                  "  /* const char * */ bar = %s,\n"
                  "  /* int can */ can = %d,\n"
                  "  /* struct HazE * */ haz = ",
                  quoted, foo_e->can);
  free(quoted);
  if (io_rc < 0)
    return CDD_C_ERROR_IO;

  rc = HazE_debug(foo_e->haz, fh);
  if (rc != CDD_C_SUCCESS)
    return rc;

  fputs("};\n", fh);
  return CDD_C_SUCCESS;
}

/**
 * @brief Tests structural equality of two FooE instances.
 */
cdd_c_error_t FooE_eq(const struct FooE *foo_e0, const struct FooE *foo_e1) {
  if (foo_e0 == NULL || foo_e1 == NULL)
    return foo_e0 == foo_e1 ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;

  return (foo_e0->can == foo_e1->can &&
#ifdef CDD_BUILD_TESTS
          !(g_simple_json_fail_step > 0 && --g_simple_json_fail_step == 0) &&
#endif
          c_str_eq(foo_e0->bar, foo_e1->bar) == CDD_C_SUCCESS &&
          HazE_eq(foo_e0->haz, foo_e1->haz) == CDD_C_SUCCESS)
             ? CDD_C_SUCCESS
             : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Serializes a FooE instance to JSON.
 */
cdd_c_error_t FooE_to_json(const struct FooE *foo_e, char **json) {
  char *haz_e_json = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int jrc;

  if (json == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (foo_e == NULL) {
    jrc = c89stringutils_jasprintf(json, "null");
    return (jrc < 0) ? CDD_C_ERROR_MEMORY : CDD_C_SUCCESS;
  }

  jrc = c89stringutils_jasprintf(json, "{");
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  if (foo_e->bar) {
    jrc = c89stringutils_jasprintf(json, "\"bar\": \"%s\",", foo_e->bar);
  } else {
    jrc = c89stringutils_jasprintf(json, "\"bar\": null,");
  }
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, "\"can\": %d,", foo_e->can);
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  rc = HazE_to_json(foo_e->haz, &haz_e_json);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, "\"haz\":%s", haz_e_json);
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  jrc = c89stringutils_jasprintf(json, "}");
  if (jrc < 0) {
    rc = CDD_C_ERROR_MEMORY;
  }

cleanup:
  if (rc != CDD_C_SUCCESS && *json != NULL) {
    free(*json);
    *json = NULL;
  }
  free(haz_e_json);
  return rc;
}

/**
 * @brief Optionally copies string field `"bar"` from `jsonObject` into
 * `new_foo`.
 *
 * @param[in] jsonObject Source JSON object.
 * @param[in,out] new_foo Target `FooE` instance.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t FooE_load_bar_opt(const JSON_Object *jsonObject,
                                       struct FooE *new_foo) {
  const char *bar_str = NULL;
  cdd_c_error_t rc = cdd_json_object_get_string(jsonObject, "bar", &bar_str);
  if (rc == CDD_C_SUCCESS) {
    new_foo->bar = strdup(bar_str);
    if (new_foo->bar == NULL) {
      return CDD_C_ERROR_MEMORY;
    }
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Optionally copies numeric field `"can"` from `jsonObject` into
 * `new_foo`.
 *
 * @param[in] jsonObject Source JSON object.
 * @param[in,out] new_foo Target `FooE` instance.
 * @return `CDD_C_SUCCESS`.
 */
static cdd_c_error_t FooE_load_can_opt(const JSON_Object *jsonObject,
                                       struct FooE *new_foo) {
  double can_num = 0.0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_simple_json_fail_step > 0 && --g_simple_json_fail_step == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = cdd_json_object_get_number(jsonObject, "can", &can_num);
  if (rc == CDD_C_SUCCESS) {
    new_foo->can = (int)can_num;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Deserializes a FooE instance from a JSON_Object.
 */
cdd_c_error_t FooE_from_jsonObject(const JSON_Object *jsonObject,
                                   struct FooE **foo_e) {
  cdd_c_error_t rc;
  cdd_c_error_t opt_rc;
  JSON_Object *haz_obj = NULL;
  struct FooE *new_foo;

  if (jsonObject == NULL || foo_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  new_foo = (struct FooE *)calloc(1, sizeof(*new_foo));
  if (new_foo == NULL)
    return CDD_C_ERROR_MEMORY;

  rc = FooE_load_bar_opt(jsonObject, new_foo);
  if (rc != CDD_C_SUCCESS) {
    free(new_foo);
    return rc;
  }

  rc = FooE_load_can_opt(jsonObject, new_foo);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, FooE_cleanup(new_foo));
  }

  opt_rc = cdd_json_object_get_object(jsonObject, "haz", &haz_obj);
  if (opt_rc == CDD_C_SUCCESS) {
    rc = HazE_from_jsonObject(haz_obj, &new_foo->haz);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, FooE_cleanup(new_foo));
    }
    *foo_e = new_foo;
    return opt_rc;
  }

  *foo_e = new_foo;
  return CDD_C_SUCCESS;
}

/**
 * @brief Deserializes a FooE instance from a JSON string.
 */
cdd_c_error_t FooE_from_json(const char *json, struct FooE **foo_e) {
  JSON_Value *root = NULL;
  JSON_Object *jsonObject = NULL;
  cdd_c_error_t rc;

  if (json == NULL || foo_e == NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_parse_string(json, &root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  }

  rc = cdd_json_value_get_object(root, &jsonObject);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }

  rc = FooE_from_jsonObject(jsonObject, foo_e);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  return cdd_json_value_free(root);
}

/**
 * @brief Helper function run_mocks_test.
 */
cdd_c_error_t run_mocks_test(void) {
  const enum Tank t = Tank_BIG;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  char *tank_as_str = NULL;
  struct HazE haz_e;
  struct FooE foo_e;
  char *haz_e_json = NULL;
  char *foo_e_json = NULL;
  struct HazE *haz_e0 = NULL;
  struct FooE *foo_e0 = NULL;

  char bzr_buf[] = "some_bzr";
  char bar_buf[] = "some_bar";

  static const char *const haz_e_mock0 =
      "{\"bzr\": \"some_bzr\",\"tank\": \"SMALL\"}";
  static const char *const foo_e_mock0 =
      "{\"bar\": \"some_bar\",\"can\": 5,\"haz\":{\"bzr\": "
      "\"some_bzr\",\"tank\": \"SMALL\"}}";

  haz_e.bzr = bzr_buf;
  haz_e.tank = Tank_SMALL;

  foo_e.bar = bar_buf;
  foo_e.can = 5;
  foo_e.haz = &haz_e;

  rc = Tank_to_str(t, &tank_as_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  free(tank_as_str);

  rc = HazE_to_json(&haz_e, &haz_e_json);
  if (rc != CDD_C_SUCCESS)
    return rc;
  free(haz_e_json);

  rc = HazE_from_json(haz_e_mock0, &haz_e0);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = HazE_eq(haz_e0, &haz_e);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, HazE_cleanup(haz_e0));
  }
  rc = HazE_cleanup(haz_e0);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = FooE_to_json(&foo_e, &foo_e_json);
  if (rc != CDD_C_SUCCESS)
    return rc;
  free(foo_e_json);

  rc = FooE_from_json(foo_e_mock0, &foo_e0);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = FooE_eq(foo_e0, &foo_e);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, FooE_cleanup(foo_e0));
  }
  return FooE_cleanup(foo_e0);
}
