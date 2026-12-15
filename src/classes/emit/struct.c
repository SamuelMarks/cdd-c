/**
 * @file struct.c
 * @brief Implementation of struct lifecycle C code generation.
 *
 * Updates include:
 * - Integration of `numeric_parser` to handle binary literals.
 * - String comparison to handle `nullptr`.
 * - Bit-field width persistence in StructField.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "classes/emit/struct.h"
#include "c_cdd/code_writer.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_cdd_export.h"
#include "classes/parse/numeric.h"
#include "win_compat_sym.h"
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/* Select correct strdup function name for generated code */
#if defined(_MSC_VER)
/** @brief Platform-specific strdup function name for emitted code */
static const char *kStrDupFunc = "_strdup";
#else
/** @brief Platform-specific strdup function name for emitted code */
static const char *kStrDupFunc = "strdup";
#endif

/* Terser error checking */
/** @brief CHECK_IO macro */
#define CHECK_IO(x)                                                            \
  for (; (x) < 0;)                                                             \
  return CDD_C_ERROR_IO

/* --- Generation Implementing --- */

/*
 * @brief Emits C source code for struct cleanup func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_cleanup_func(FILE *fp, const char *struct_name,
                          const struct StructFields *sf,
                          const struct CodegenStructConfig *config) {
  size_t i;
  int iter_needed = 0;

  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < sf->size; ++i) {
    if (strcmp(sf->fields[i].type, "array") == 0) {
      if (sf->fields[i].fixed_array_len == 0 ||
          strcmp(sf->fields[i].ref, "string") == 0 ||
          (strcmp(sf->fields[i].ref, "integer") != 0 &&
           strcmp(sf->fields[i].ref, "boolean") != 0 &&
           strcmp(sf->fields[i].ref, "number") != 0)) {
        iter_needed = 1;
      }
    }
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(fp,
                        "cdd_c_error_t %s_cleanup(struct %s *obj) {\n"
                        "  cdd_c_error_t rc = CDD_C_SUCCESS;\n"
                        "  if (!obj) return CDD_C_SUCCESS;\n",
                        struct_name, struct_name));

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  { size_t i;\n"));

  for (i = 0; i < sf->size; ++i) {
    const char *n = sf->fields[i].name;
    const char *t = sf->fields[i].type;
    char *r = sf->fields[i].ref;

    if (strcmp(t, "string") == 0) {
      if (sf->fields[i].fixed_array_len == 0 &&
          !sf->fields[i].is_flexible_array) {
        CHECK_IO(
            FPRINTF_HOOK(fp, "  if (obj->%s) free((void*)obj->%s);\n", n, n));
      }
    } else if (strcmp(t, "object") == 0) {
      {
        const char *tn = NULL;
        cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (obj->%s) { cdd_c_error_t _rc = %s_cleanup(obj->%s); if (_rc "
            "!= CDD_C_SUCCESS && rc == CDD_C_SUCCESS) rc = _rc; }\n",
            n, tn, n));
      }
    } else if (strcmp(t, "array") == 0) {
      if (sf->fields[i].fixed_array_len > 0) {
        unsigned long flen = (unsigned long)sf->fields[i].fixed_array_len;
        if (strcmp(r, "string") == 0) {
          CHECK_IO(FPRINTF_HOOK(fp,
                                "  for (i = 0; i < %lu; ++i) {\n"
                                "    if (obj->%s[i]) free(obj->%s[i]);\n"
                                "  }\n",
                                flen, n, n));
        } else if (strcmp(r, "object") == 0 ||
                   (strcmp(r, "integer") != 0 && strcmp(r, "boolean") != 0 &&
                    strcmp(r, "number") != 0 && strcmp(r, "enum") != 0)) {
          const char *tn = NULL;
          cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  for (i = 0; i < %lu; ++i) {\n"
              "    if (obj->%s[i]) { cdd_c_error_t _rc = "
              "%s_cleanup(obj->%s[i]); if (_rc != CDD_C_SUCCESS && rc == "
              "CDD_C_SUCCESS) rc = _rc; }\n"
              "  }\n",
              flen, n, tn, n));
        }
        continue;
      }
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  if (obj->%s) {\n"
                            "    for (i = 0; i < obj->n_%s; ++i) {\n",
                            n, n));
      if (strcmp(r, "string") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "      free(obj->%s[i]);\n", n));
      } else if (strcmp(r, "object") == 0 ||
                 (strcmp(r, "integer") != 0 && strcmp(r, "boolean") != 0 &&
                  strcmp(r, "number") != 0 && strcmp(r, "enum") != 0)) {
        {
          const char *tn = NULL;
          int io_rc;
          cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          io_rc = FPRINTF_HOOK(
              fp,
              "      if (obj->%s[i]) { cdd_c_error_t _rc = "
              "%s_cleanup(obj->%s[i]); if (_rc != CDD_C_SUCCESS && rc == "
              "CDD_C_SUCCESS) rc = _rc; }\n",
              n, tn, n);
          CHECK_IO(io_rc);
        }
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    }\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    free(obj->%s);\n  }\n", n));
    }
  }

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));

  CHECK_IO(FPRINTF_HOOK(fp, "  free(obj);\n  return rc;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct deepcopy func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_deepcopy_func(FILE *fp, const char *struct_name,
                           const struct StructFields *sf,
                           const struct CodegenStructConfig *config) {
  size_t i;
  int has_ptr_fields = 0;
  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < sf->size; ++i) {
    const char *t = sf->fields[i].type;
    const char *r = sf->fields[i].ref;
    if ((strcmp(t, "string") == 0 && sf->fields[i].fixed_array_len == 0 &&
         !sf->fields[i].is_flexible_array) ||
        strcmp(t, "object") == 0 ||
        (strcmp(t, "array") == 0 && !sf->fields[i].is_flexible_array &&
         (sf->fields[i].fixed_array_len == 0 || strcmp(r, "string") == 0 ||
          (strcmp(r, "integer") != 0 && strcmp(r, "boolean") != 0 &&
           strcmp(r, "number") != 0 && strcmp(r, "enum") != 0 &&
           strcmp(r, "object") != 0 && strcmp(r, "unknown") != 0 &&
           r[0] != '\0')))) {
      has_ptr_fields = 1;
      break;
    }
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(fp,
                        "cdd_c_error_t %s_deepcopy(const struct %s *src, "
                        "struct %s **dest) {\n",
                        struct_name, struct_name, struct_name));
  CHECK_IO(FPRINTF_HOOK(fp,
                        "  if (!dest) return CDD_C_ERROR_INVALID_ARGUMENT;\n"
                        "  if (!src) { *dest = NULL; return CDD_C_SUCCESS; }\n"
                        "  *dest = malloc(sizeof(struct %s));\n"
                        "  if (!*dest) return CDD_C_ERROR_MEMORY;\n"
                        "  memcpy(*dest, src, sizeof(struct %s));\n\n",
                        struct_name, struct_name));

  if (has_ptr_fields) {
    /* Zero pointer fields first so early cleanup on OOM never frees src's
     * pointers */
    for (i = 0; i < sf->size; ++i) {
      const char *n = sf->fields[i].name;
      const char *t = sf->fields[i].type;
      const char *r = sf->fields[i].ref;
      if ((strcmp(t, "string") == 0 && sf->fields[i].fixed_array_len == 0 &&
           !sf->fields[i].is_flexible_array) ||
          strcmp(t, "object") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "  (*dest)->%s = NULL;\n", n));
      } else if (strcmp(t, "array") == 0 && !sf->fields[i].is_flexible_array) {
        if (sf->fields[i].fixed_array_len > 0) {
          if (strcmp(r, "string") == 0 ||
              (strcmp(r, "integer") != 0 && strcmp(r, "boolean") != 0 &&
               strcmp(r, "number") != 0 && strcmp(r, "enum") != 0 &&
               strcmp(r, "unknown") != 0 && r[0] != '\0')) {
            CHECK_IO(FPRINTF_HOOK(
                fp, "  memset((*dest)->%s, 0, sizeof((*dest)->%s));\n", n, n));
          }
        } else {
          CHECK_IO(FPRINTF_HOOK(
              fp, "  (*dest)->%s = NULL; (*dest)->n_%s = 0;\n", n, n));
        }
      }
    }

    for (i = 0; i < sf->size; ++i) {
      const char *n = sf->fields[i].name;
      const char *t = sf->fields[i].type;
      const char *r = sf->fields[i].ref;

      if (strcmp(t, "string") == 0 && sf->fields[i].fixed_array_len == 0 &&
          !sf->fields[i].is_flexible_array) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "  if (src->%s) {\n"
                              "    (*dest)->%s = %s(src->%s);\n"
                              "    if (!(*dest)->%s) { %s_cleanup(*dest); "
                              "*dest=NULL; return CDD_C_ERROR_MEMORY; }\n"
                              "  }\n",
                              n, n, kStrDupFunc, n, n, struct_name));
      } else if (strcmp(t, "object") == 0) {
        const char *tn = NULL;
        cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (src->%s) {\n"
            "    if (%s_deepcopy(src->%s, &(*dest)->%s) != 0) { "
            "%s_cleanup(*dest); *dest=NULL; return CDD_C_ERROR_MEMORY; }\n"
            "  }\n",
            n, tn, n, n, struct_name));
      } else if (strcmp(t, "array") == 0 && !sf->fields[i].is_flexible_array) {
        if (sf->fields[i].fixed_array_len > 0) {
          unsigned long flen = (unsigned long)sf->fields[i].fixed_array_len;
          if (strcmp(r, "string") == 0) {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "  {\n"
                "    size_t _i;\n"
                "    for (_i = 0; _i < %lu; ++_i) {\n"
                "      if (src->%s[_i]) {\n"
                "        (*dest)->%s[_i] = %s(src->%s[_i]);\n"
                "        if (!(*dest)->%s[_i]) { %s_cleanup(*dest); "
                "*dest=NULL; return CDD_C_ERROR_MEMORY; }\n"
                "      }\n"
                "    }\n"
                "  }\n",
                flen, n, n, kStrDupFunc, n, n, struct_name));
          } else if (strcmp(r, "integer") != 0 && strcmp(r, "boolean") != 0 &&
                     strcmp(r, "number") != 0 && strcmp(r, "enum") != 0 &&
                     strcmp(r, "object") != 0 && strcmp(r, "unknown") != 0 &&
                     r[0] != '\0') {
            const char *tn = NULL;
            cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
            if (rc_ref != CDD_C_SUCCESS) {
              return rc_ref;
            }
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "  {\n"
                "    size_t _i;\n"
                "    for (_i = 0; _i < %lu; ++_i) {\n"
                "      if (src->%s[_i]) {\n"
                "        if (%s_deepcopy(src->%s[_i], &(*dest)->%s[_i]) != "
                "0) { %s_cleanup(*dest); *dest=NULL; return "
                "CDD_C_ERROR_MEMORY; }\n"
                "      }\n"
                "    }\n"
                "  }\n",
                flen, n, tn, n, n, struct_name));
          }
          continue;
        }
        if (strcmp(r, "integer") == 0 || strcmp(r, "boolean") == 0 ||
            strcmp(r, "enum") == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  if (src->%s && src->n_%s > 0) {\n"
              "    (*dest)->%s = malloc(src->n_%s * sizeof(int));\n"
              "    if (!(*dest)->%s) { %s_cleanup(*dest); *dest=NULL; return "
              "CDD_C_ERROR_MEMORY; }\n"
              "    memcpy((*dest)->%s, src->%s, src->n_%s * sizeof(int));\n"
              "    (*dest)->n_%s = src->n_%s;\n"
              "  }\n",
              n, n, n, n, n, struct_name, n, n, n, n, n));
        } else if (strcmp(r, "number") == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  if (src->%s && src->n_%s > 0) {\n"
              "    (*dest)->%s = malloc(src->n_%s * sizeof(double));\n"
              "    if (!(*dest)->%s) { %s_cleanup(*dest); *dest=NULL; return "
              "CDD_C_ERROR_MEMORY; }\n"
              "    memcpy((*dest)->%s, src->%s, src->n_%s * sizeof(double));\n"
              "    (*dest)->n_%s = src->n_%s;\n"
              "  }\n",
              n, n, n, n, n, struct_name, n, n, n, n, n));
        } else if (strcmp(r, "string") == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  if (src->%s && src->n_%s > 0) {\n"
              "    size_t _i;\n"
              "    (*dest)->%s = calloc(src->n_%s, sizeof(char *));\n"
              "    if (!(*dest)->%s) { %s_cleanup(*dest); *dest=NULL; return "
              "CDD_C_ERROR_MEMORY; }\n"
              "    (*dest)->n_%s = src->n_%s;\n"
              "    for (_i = 0; _i < src->n_%s; ++_i) {\n"
              "      if (src->%s[_i]) {\n"
              "        (*dest)->%s[_i] = %s(src->%s[_i]);\n"
              "        if (!(*dest)->%s[_i]) { %s_cleanup(*dest); *dest=NULL; "
              "return CDD_C_ERROR_MEMORY; }\n"
              "      }\n"
              "    }\n"
              "  }\n",
              n, n, n, n, n, struct_name, n, n, n, n, n, kStrDupFunc, n, n,
              struct_name));
        } else if (strcmp(r, "object") != 0 && strcmp(r, "unknown") != 0 &&
                   r[0] != '\0') {
          const char *tn = NULL;
          cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  if (src->%s && src->n_%s > 0) {\n"
              "    size_t _i;\n"
              "    (*dest)->%s = calloc(src->n_%s, sizeof(struct %s *));\n"
              "    if (!(*dest)->%s) { %s_cleanup(*dest); *dest=NULL; return "
              "CDD_C_ERROR_MEMORY; }\n"
              "    (*dest)->n_%s = src->n_%s;\n"
              "    for (_i = 0; _i < src->n_%s; ++_i) {\n"
              "      if (src->%s[_i]) {\n"
              "        if (%s_deepcopy(src->%s[_i], &(*dest)->%s[_i]) != 0) "
              "{ %s_cleanup(*dest); *dest=NULL; return CDD_C_ERROR_MEMORY; "
              "}\n"
              "      }\n"
              "    }\n"
              "  }\n",
              n, n, n, n, tn, n, struct_name, n, n, n, n, tn, n, n,
              struct_name));
        }
      }
    }
  }

  CHECK_IO(FPRINTF_HOOK(fp, "  return CDD_C_SUCCESS;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct eq func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t write_struct_eq_func(FILE *fp, const char *struct_name,
                                   const struct StructFields *sf,
                                   const struct CodegenStructConfig *config) {
  size_t i;
  int iter_needed = 0;
  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < sf->size; ++i) {
    if (strcmp(sf->fields[i].type, "array") == 0)
      iter_needed = 1;
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(fp,
                        "cdd_c_error_t %s_eq(const struct %s *a, const "
                        "struct %s *b, int *out_eq) {\n",
                        struct_name, struct_name, struct_name));
  CHECK_IO(FPRINTF_HOOK(
      fp, "  if (a == b) { *out_eq = 1; return CDD_C_SUCCESS; }\n"
          "  if (!a || !b) { *out_eq = 0; return CDD_C_SUCCESS; }\n"));

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  { size_t i;\n"));

  for (i = 0; i < sf->size; ++i) {
    const char *n = sf->fields[i].name;
    const char *t = sf->fields[i].type;
    const char *r = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(sf->fields[i].ref, &r);
    if (rc_ref != CDD_C_SUCCESS) {
      return rc_ref;
    }

    if (strcmp(t, "string") == 0) {
      if (sf->fields[i].fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (strncmp(a->%s, b->%s, %lu) != 0) { *out_eq = 0; return "
            "CDD_C_SUCCESS; }\n",
            n, n, (unsigned long)sf->fields[i].fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "  if (a->%s != b->%s && (!a->%s || !b->%s || "
                              "strcmp(a->%s, b->%s) != 0)) { *out_eq = 0; "
                              "return CDD_C_SUCCESS; }\n",
                              n, n, n, n, n, n));
      }
    } else if (strcmp(t, "object") == 0) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "  { int _t = 0; cdd_c_error_t _rc = %s_eq(a->%s, "
                       "b->%s, &_t); if (_rc != CDD_C_SUCCESS) return _rc; if "
                       "(!_t) { *out_eq = 0; return CDD_C_SUCCESS; } }\n",
                       r, n, n));
    } else if (strcmp(t, "array") == 0) {
      if (sf->fields[i].fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i = 0; i < %lu; ++i) {\n",
                              (unsigned long)sf->fields[i].fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (a->n_%s != b->n_%s) { *out_eq = 0; return CDD_C_SUCCESS; "
            "}\n",
            n, n));
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i = 0; i < a->n_%s; ++i) {\n", n));
      }
      if (strcmp(r, "integer") == 0 || strcmp(r, "boolean") == 0 ||
          strcmp(r, "number") == 0 || strcmp(r, "enum") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "    if (a->%s[i] != b->%s[i]) { *out_eq = 0; "
                              "return CDD_C_SUCCESS; }\n",
                              n, n));
      } else if (strcmp(r, "string") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (a->%s[i] != b->%s[i] && (!a->%s[i] || !b->%s[i] || "
            "strcmp(a->%s[i], b->%s[i]) != 0)) { "
            "*out_eq = 0; return CDD_C_SUCCESS; }\n",
            n, n, n, n, n, n));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    { int _t = 0; cdd_c_error_t _rc = %s_eq(a->%s[i], "
            "b->%s[i], &_t); if (_rc != CDD_C_SUCCESS) return _rc; if (!_t) { "
            "*out_eq = 0; return CDD_C_SUCCESS; } }\n",
            r, n, n));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
    } else {
      CHECK_IO(FPRINTF_HOOK(
          fp, "  if (a->%s != b->%s) { *out_eq = 0; return CDD_C_SUCCESS; }\n",
          n, n));
    }
  }

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));

  CHECK_IO(FPRINTF_HOOK(fp, "  *out_eq = 1; return CDD_C_SUCCESS;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct default func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_default_func(FILE *fp, const char *struct_name,
                          const struct StructFields *sf,
                          const struct CodegenStructConfig *config) {
  size_t i;
  int rc_needed = 0;
  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  /* Check if we need 'rc' variable */
  for (i = 0; i < sf->size; ++i) {
    if ((sf->fields[i].default_val[0] != '\0' &&
         strcmp(sf->fields[i].type, "enum") == 0) ||
        sf->fields[i].serde_default_fn[0] != '\0') {
      rc_needed = 1;
      break;
    }
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(fp, "cdd_c_error_t %s_default(struct %s **out) {\n",
                        struct_name, struct_name));
  if (rc_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  int rc;\n"));

  CHECK_IO(
      FPRINTF_HOOK(fp, "  if (!out) return CDD_C_ERROR_INVALID_ARGUMENT;\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  *out = calloc(1, sizeof(**out));\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (!*out) return CDD_C_ERROR_MEMORY;\n"));

  for (i = 0; i < sf->size; ++i) {
    const char *def = sf->fields[i].default_val;
    if (sf->fields[i].serde_default_fn[0] != '\0') {
      if (sf->fields[i].bit_width[0] != '\0') {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _bf_tmp = 0; rc = %s(&_bf_tmp);\n"
            "    if (rc != CDD_C_SUCCESS) { %s_cleanup(*out); *out=NULL; "
            "return rc; }\n"
            "    (*out)->%s = _bf_tmp; }\n",
            sf->fields[i].serde_default_fn, struct_name, sf->fields[i].name));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp, "  rc = %s(&(*out)->%s);\n",
                              sf->fields[i].serde_default_fn,
                              sf->fields[i].name));
        CHECK_IO(FPRINTF_HOOK(fp,
                              "  if (rc != CDD_C_SUCCESS) { %s_cleanup(*out); "
                              "*out=NULL; return rc; }\n",
                              struct_name));
      }
    } else if (def[0] != '\0') {
      const char *n = sf->fields[i].name;
      const char *t = sf->fields[i].type;
      const char *r = NULL;
      cdd_c_error_t rc_ref = get_type_from_ref(sf->fields[i].ref, &r);
      if (rc_ref != CDD_C_SUCCESS) {
        return rc_ref;
      }

      if (strcmp(t, "string") == 0) {
        if (sf->fields[i].fixed_array_len > 0) {
          unsigned long cap = (unsigned long)sf->fields[i].fixed_array_len;
          if (strcmp(def, "nullptr") != 0) {
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  strncpy((*out)->%s, %s, %lu);\n"
                                  "  (*out)->%s[%lu] = '\\0';\n",
                                  n, def, cap - 1, n, cap - 1));
          }
        } else if (strcmp(def, "nullptr") == 0) {
          CHECK_IO(FPRINTF_HOOK(fp, "  (*out)->%s = NULL;\n", n));
        } else {
          CHECK_IO(FPRINTF_HOOK(fp, "  (*out)->%s = %s(%s);\n", n, kStrDupFunc,
                                def));
          CHECK_IO(
              FPRINTF_HOOK(fp,
                           "  if (!(*out)->%s) { %s_cleanup(*out); *out=NULL; "
                           "return CDD_C_ERROR_MEMORY; }\n",
                           n, struct_name));
        }
      } else if (strcmp(t, "enum") == 0) {
        if (sf->fields[i].bit_width[0] != '\0') {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "  { enum %s _bf_tmp; rc = %s_from_str(%s, &_bf_tmp);\n"
              "    if (rc != CDD_C_SUCCESS) { %s_cleanup(*out); *out=NULL; "
              "return rc; }\n"
              "    (*out)->%s = _bf_tmp; }\n",
              r, r, def, struct_name, n));
        } else {
          CHECK_IO(FPRINTF_HOOK(fp, "  rc = %s_from_str(%s, &(*out)->%s);\n", r,
                                def, n));
          CHECK_IO(FPRINTF_HOOK(fp,
                                "  if (rc != CDD_C_SUCCESS) { "
                                "%s_cleanup(*out); *out=NULL; return rc; }\n",
                                struct_name));
        }
      } else {
        /* Primitives (integer/boolean/number) */
        /* Check for C23 nullptr -> NULL pointer mapping */
        if (strcmp(def, "nullptr") == 0) {
          CHECK_IO(FPRINTF_HOOK(fp, "  (*out)->%s = NULL;\n", n));
        }
        /* Check for C23 Binary Literal -> Decimal Conversion */
        else if (strlen(def) > 2 && def[0] == '0' &&
                 (def[1] == 'b' || def[1] == 'B')) {
          struct NumericValue nv;
          cdd_c_error_t rc_num = parse_numeric_literal(def, &nv);
          /* If using C89 target, we must emit decimal. */
          /* Attempt to parse binary literal */
          if (rc_num == CDD_C_SUCCESS) {
            /* Emit as hex to avoid C89 %llu warning on GCC */
            if (FPRINTF_HOOK(
                    fp, "  (*out)->%s = 0x%08lx%08lxULL;\n", n,
                    (unsigned long)((uint64_t)nv.data.integer.value >> 32),
                    (unsigned long)((uint64_t)nv.data.integer.value &
                                    0xFFFFFFFF)) < 0) {
              return cdd_c_keep_err(CDD_C_ERROR_IO, rc_num);
            }
          } else {
            /* Fallback: print as is (if parse failed or invalid) */
            CHECK_IO(FPRINTF_HOOK(fp, "  (*out)->%s = %s;\n", n, def));
          }
        } else {
          CHECK_IO(FPRINTF_HOOK(fp, "  (*out)->%s = %s;\n", n, def));
        }
      }
    }
  }

  CHECK_IO(FPRINTF_HOOK(fp, "  return CDD_C_SUCCESS;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct debug func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_debug_func(FILE *fp, const char *struct_name,
                        const struct StructFields *sf,
                        const struct CodegenStructConfig *config) {
  size_t i;
  int iter_needed = 0;
  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < sf->size; ++i) {
    if (strcmp(sf->fields[i].type, "array") == 0)
      iter_needed = 1;
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp, "cdd_c_error_t %s_debug(const struct %s *obj, FILE *fp) {\n",
      struct_name, struct_name));
  CHECK_IO(FPRINTF_HOOK(
      fp, "  int fprintf_rc = 0;\n  cdd_c_error_t rc = CDD_C_SUCCESS;\n"));
  CHECK_IO(
      FPRINTF_HOOK(fp, "  if (!fp) return CDD_C_ERROR_INVALID_ARGUMENT;\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (!obj) { return fprintf(fp, "
                            "\"(null)\\n\") < 0 ? -1 : 0; }\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  fprintf_rc = fprintf(fp, \"struct %s {\\n\");\n",
                        struct_name));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  { size_t i;\n"));

  for (i = 0; i < sf->size; ++i) {
    const char *n = sf->fields[i].name;
    const char *t = sf->fields[i].type;
    const char *r = NULL;
    cdd_c_error_t rc_ref;
    if (sf->fields[i].serde_skip)
      continue;
    rc_ref = get_type_from_ref(sf->fields[i].ref, &r);
    if (rc_ref != CDD_C_SUCCESS) {
      return rc_ref;
    }

    if (strcmp(t, "string") == 0) {
      if (sf->fields[i].fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  fprintf_rc = fprintf(fp, \"  %s: \\\"%%s\\\"\\n\", obj->%s);\n",
            n, n));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  fprintf_rc = fprintf(fp, \"  %s: \\\"%%s\\\"\\n\", obj->%s ? "
            "obj->%s : \"(null)\");\n",
            n, n, n));
      }
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    } else if (strcmp(t, "object") == 0) {
      CHECK_IO(
          FPRINTF_HOOK(fp, "  fprintf_rc = fprintf(fp, \"  %s: \");\n", n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "  rc = %s_debug(obj->%s, fp);\n", r, n));
      CHECK_IO(FPRINTF_HOOK(fp, "  if (rc != CDD_C_SUCCESS) return rc;\n"));
    } else if (strcmp(t, "array") == 0) {
      CHECK_IO(
          FPRINTF_HOOK(fp, "  fprintf_rc = fprintf(fp, \"  %s: [\\n\");\n", n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
      if (sf->fields[i].fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i = 0; i < %lu; ++i) {\n",
                              (unsigned long)sf->fields[i].fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i = 0; i < obj->n_%s; ++i) {\n", n));
      }
      if (strcmp(r, "integer") == 0 || strcmp(r, "boolean") == 0 ||
          strcmp(r, "enum") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    fprintf_rc = fprintf(fp, \"    %%d\\n\", (int)obj->%s[i]);\n",
            n));
      } else if (strcmp(r, "number") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "    fprintf_rc = fprintf(fp, \"    %%f\\n\", "
                              "(double)obj->%s[i]);\n",
                              n));
      } else if (strcmp(r, "string") == 0) {
        CHECK_IO(
            FPRINTF_HOOK(fp,
                         "    fprintf_rc = fprintf(fp, \"    \\\"%%s\\\"\\n\", "
                         "obj->%s[i] ? obj->%s[i] : \"(null)\");\n",
                         n, n));
      } else {
        CHECK_IO(
            FPRINTF_HOOK(fp, "    rc = %s_debug(obj->%s[i], fp);\n", r, n));
        CHECK_IO(FPRINTF_HOOK(fp, "    if (rc != CDD_C_SUCCESS) return rc;\n"));
      }
      CHECK_IO(
          FPRINTF_HOOK(fp, "    if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "  fprintf_rc = fprintf(fp, \"  ]\\n\");\n"));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    } else if (strcmp(t, "enum") == 0 && r[0] != '\0') {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { char *_es = NULL; if (%s_to_str(obj->%s, &_es) == "
          "CDD_C_SUCCESS && _es) fprintf_rc = fprintf(fp, \"  %s: %%s\\n\", "
          "_es); else fprintf_rc = fprintf(fp, \"  %s: %%d\\n\", "
          "(int)obj->%s); free(_es); }\n",
          r, n, n, n, n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    } else if (strcmp(t, "integer") == 0 || strcmp(t, "boolean") == 0 ||
               strcmp(t, "enum") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp, "  fprintf_rc = fprintf(fp, \"  %s: %%d\\n\", (int)obj->%s);\n",
          n, n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    } else if (strcmp(t, "number") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  fprintf_rc = fprintf(fp, \"  %s: %%f\\n\", (double)obj->%s);\n", n,
          n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    } else {
      CHECK_IO(FPRINTF_HOOK(
          fp, "  fprintf_rc = fprintf(fp, \"  %s: (unknown)\\n\");\n", n));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (fprintf_rc < 0) return CDD_C_ERROR_IO;\n"));
    }
  }

  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));

  CHECK_IO(FPRINTF_HOOK(fp, "  fprintf_rc = fprintf(fp, \"}\\n\");\n"));
  CHECK_IO(FPRINTF_HOOK(
      fp, "  return fprintf_rc < 0 ? CDD_C_ERROR_IO : CDD_C_SUCCESS;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct display func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_display_func(FILE *fp, const char *struct_name,
                          const struct StructFields *sf,
                          const struct CodegenStructConfig *config) {
  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp, "cdd_c_error_t %s_display(const struct %s *obj, FILE *fp) {\n",
      struct_name, struct_name));
  CHECK_IO(FPRINTF_HOOK(fp, "  return %s_debug(obj, fp);\n}\n", struct_name));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}
