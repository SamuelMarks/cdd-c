/**
 * @file types_array.c
 * @brief Code generation for root array types.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "classes/emit/types.h"
#include "c_cdd/code_writer.h"
#include "c_cdd/log.h"
#include "classes/emit/struct.h"
#include "functions/parse/str.h"
#include "win_compat_sym.h"
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief CHECK_IO macro */
#define CHECK_IO(x)                                                            \
  for (; (x) < 0;)                                                             \
  return CDD_C_ERROR_IO

/*
 * @brief Emits C source code for root array cleanup func.
 *
 * @param[in] fp Output file stream.
 * @param[in] name Root array schema name.
 * @param[in] item_type JSON Schema type of array items.
 * @param[in] item_ref Optional `$ref` target for array items.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_root_array_cleanup_func(FILE *fp, const char *name, const char *item_type,
                              const char *item_ref,
                              const struct CodegenTypesConfig *config) {
  if (!fp || !name || !item_type)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->utils_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->utils_guard));

  if (strcmp(item_type, "integer") == 0) {
    /* Simple flat array */
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_cleanup(int *in, size_t len) {\n"
                          "  if (len == 0 && !in) return CDD_C_SUCCESS;\n"
                          "  free(in); return CDD_C_SUCCESS;\n}\n",
                          name));
  } else if (strcmp(item_type, "string") == 0) {
    /* Array of pointers to strings */
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_cleanup(char **in, size_t len) {\n"
                          "  size_t i;\n"
                          "  if (!in) return CDD_C_SUCCESS;\n"
                          "  for(i=0; i<len; ++i) free(in[i]);\n"
                          "  free(in);\n"
                          "  return CDD_C_SUCCESS;\n"
                          "}\n",
                          name));
  } else if (strcmp(item_type, "object") == 0) {
    /* Array of pointers to structs */
    const char *tn = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
    if (rc_ref != CDD_C_SUCCESS)
      return rc_ref;
    CHECK_IO(FPRINTF_HOOK(
        fp,
        "cdd_c_error_t %s_cleanup(struct %s **in, size_t len) {\n"
        "  cdd_c_error_t rc = CDD_C_SUCCESS;\n"
        "  size_t i;\n"
        "  if (!in) return CDD_C_SUCCESS;\n"
        "  for(i=0; i<len; ++i) {\n"
        "    if (in[i]) { cdd_c_error_t _rc = %s_cleanup(in[i]); if (_rc != "
        "CDD_C_SUCCESS && rc == CDD_C_SUCCESS) rc = _rc; }\n"
        "  }\n"
        "  free(in);\n"
        "  return rc;\n"
        "}\n",
        name, tn, tn));
  } else {
    /* Fallback generic void* */
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_cleanup(void *in, size_t len) { "
                          "if (len == 0 && !in) return CDD_C_SUCCESS; "
                          "free(in); return CDD_C_SUCCESS; }\n",
                          name));
  }

  if (config && config->utils_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->utils_guard));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for root array to json func.
 *
 * @param[in] fp Output file stream.
 * @param[in] name Root array schema name.
 * @param[in] item_type JSON Schema type of array items.
 * @param[in] item_ref Optional `$ref` target for array items.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_root_array_to_json_func(FILE *fp, const char *name, const char *item_type,
                              const char *item_ref,
                              const struct CodegenTypesConfig *config) {
  if (!fp || !name || !item_type)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->json_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->json_guard));

  if (strcmp(item_type, "integer") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_to_json(const int *in, size_t "
                          "len, char **json_out) {\n",
                          name));
  } else if (strcmp(item_type, "string") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_to_json(char **const in, size_t "
                          "len, char **json_out) {\n",
                          name));
  } else if (strcmp(item_type, "object") == 0) {
    {
      const char *tn = NULL;
      cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
      if (rc_ref != CDD_C_SUCCESS)
        return rc_ref;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "cdd_c_error_t %s_to_json(struct %s **const in, size_t len, char "
          "**json_out) {\n",
          name, tn));
    }
  } else {
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_to_json(const void *in, size_t "
                          "len, char **json_out) {\n",
                          name));
  }

  CHECK_IO(FPRINTF_HOOK(
      fp, "  size_t i;\n"
          "  cdd_c_error_t rc = CDD_C_SUCCESS;\n"
          "  int jrc = 0;\n"
          "  if (!in && len > 0) return CDD_C_ERROR_INVALID_ARGUMENT;\n"
          "  if (!json_out) return CDD_C_ERROR_INVALID_ARGUMENT;\n"
          "  *json_out = NULL;\n"
          "  jrc = c89stringutils_jasprintf(json_out, \"[\");\n"
          "  if (jrc < 0 || !*json_out) return CDD_C_ERROR_MEMORY;\n"
          "  for (i = 0; i < len; ++i) {\n"
          "    if (i > 0) { jrc = c89stringutils_jasprintf(json_out, \",\"); "
          "if (jrc < 0 || !*json_out) { rc = CDD_C_ERROR_MEMORY; goto cleanup; "
          "} }\n"));

  if (strcmp(item_type, "integer") == 0) {
    CHECK_IO(FPRINTF_HOOK(
        fp, "    jrc = c89stringutils_jasprintf(json_out, \"%%d\", in[i]);\n"));
  } else if (strcmp(item_type, "string") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp, "    jrc = c89stringutils_jasprintf(json_out, "
                              "\"\\\"%%s\\\"\", in[i]);\n"));
  } else if (strcmp(item_type, "object") == 0) {
    const char *tn = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
    if (rc_ref != CDD_C_SUCCESS)
      return rc_ref;
    CHECK_IO(FPRINTF_HOOK(
        fp,
        "    {\n"
        "      char *tmp = NULL;\n"
        "      rc = %s_to_json(in[i], &tmp);\n"
        "      if (rc != CDD_C_SUCCESS) { free(tmp); goto cleanup; }\n"
        "      jrc = c89stringutils_jasprintf(json_out, \"%%s\", tmp);\n"
        "      free(tmp);\n"
        "    }\n",
        tn));
  }
  CHECK_IO(FPRINTF_HOOK(fp, "    if (jrc < 0 || !*json_out) { rc = "
                            "CDD_C_ERROR_MEMORY; goto cleanup; }\n  }\n"));
  CHECK_IO(FPRINTF_HOOK(
      fp,
      "  jrc = c89stringutils_jasprintf(json_out, \"]\");\n"
      "  if (jrc < 0 || !*json_out) { rc = CDD_C_ERROR_MEMORY; goto cleanup; "
      "}\n"
      "cleanup:\n"
      "  if (rc != CDD_C_SUCCESS && *json_out != NULL) { free(*json_out); "
      "*json_out = NULL; }\n"
      "  return rc;\n}\n"));

  if (config && config->json_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->json_guard));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for root array from json func.
 *
 * @param[in] fp Output file stream.
 * @param[in] name Root array schema name.
 * @param[in] item_type JSON Schema type of array items.
 * @param[in] item_ref Optional `$ref` target for array items.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_root_array_from_json_func(FILE *fp, const char *name,
                                const char *item_type, const char *item_ref,
                                const struct CodegenTypesConfig *config) {
  if (!fp || !name || !item_type)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->json_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->json_guard));

  /* Choose arg signature */
  if (strcmp(item_type, "integer") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_from_json(const char *json, int "
                          "**out, size_t *len) {\n",
                          name));
  } else if (strcmp(item_type, "string") == 0) {
    CHECK_IO(FPRINTF_HOOK(
        fp,
        "cdd_c_error_t %s_from_json(const char *json, char ***out, size_t "
        "*len) {\n",
        name));
  } else if (strcmp(item_type, "object") == 0) {
    const char *tn = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
    if (rc_ref != CDD_C_SUCCESS)
      return rc_ref;
    CHECK_IO(FPRINTF_HOOK(fp,
                          "cdd_c_error_t %s_from_json(const char *json, struct "
                          "%s ***out, size_t "
                          "*len) {\n",
                          name, tn));
  } else {
    /* Fallback */
    CHECK_IO(FPRINTF_HOOK(
        fp,
        "cdd_c_error_t %s_from_json(const char *json, void **out, size_t "
        "*len) {\n",
        name));
  }

  CHECK_IO(FPRINTF_HOOK(
      fp, "  JSON_Value *val;\n"
          "  JSON_Array *arr;\n"
          "  size_t i, count;\n"
          "  if (!json || !out || !len) return CDD_C_ERROR_INVALID_ARGUMENT;\n"
          "  val = json_parse_string(json);\n"
          "  if (!val) return CDD_C_ERROR_INVALID_ARGUMENT;\n"
          "  arr = json_value_get_array(val);\n"
          "  if (!arr) { json_value_free(val); return "
          "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
          "  count = json_array_get_count(arr);\n"
          "  *len = count;\n"
          "  if (count == 0) { *out = NULL; json_value_free(val); return "
          "CDD_C_SUCCESS; "
          "}\n"));

  /* Allocate array container */
  if (strcmp(item_type, "integer") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp, "  *out = malloc(count * sizeof(int));\n"));
  } else if (strcmp(item_type, "string") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp, "  *out = calloc(count, sizeof(char *));\n"));
  } else if (strcmp(item_type, "object") == 0) {
    const char *tn = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
    if (rc_ref != CDD_C_SUCCESS)
      return rc_ref;
    CHECK_IO(
        FPRINTF_HOOK(fp, "  *out = calloc(count, sizeof(struct %s*));\n", tn));
  }

  CHECK_IO(FPRINTF_HOOK(
      fp, "  if (!*out) { json_value_free(val); return CDD_C_ERROR_MEMORY; }\n"
          "  for (i = 0; i < count; ++i) {\n"));

  /* Parse Loop */
  if (strcmp(item_type, "integer") == 0) {
    CHECK_IO(FPRINTF_HOOK(
        fp, "    (*out)[i] = (int)json_array_get_number(arr, i);\n"));
  } else if (strcmp(item_type, "string") == 0) {
    CHECK_IO(FPRINTF_HOOK(fp,
                          "    const char *s = json_array_get_string(arr, i);\n"
                          "    if (s) (*out)[i] = strdup(s);\n"
                          "    if (!(*out)[i]) {\n"
                          "      /* cleanup */\n"
                          "      size_t j;\n"
                          "      for(j=0; j<i; j++) free((*out)[j]);\n"
                          "      free(*out); *out=NULL; json_value_free(val); "
                          "return CDD_C_ERROR_MEMORY;\n"
                          "    }\n"));
  } else if (strcmp(item_type, "object") == 0) {
    const char *tn = NULL;
    cdd_c_error_t rc_ref = get_type_from_ref(item_ref, &tn);
    if (rc_ref != CDD_C_SUCCESS)
      return rc_ref;
    CHECK_IO(FPRINTF_HOOK(
        fp,
        "    int rc = %s_from_jsonObject(json_array_get_object(arr, i), "
        "&(*out)[i]);\n"
        "    if (rc != CDD_C_SUCCESS) {\n"
        "      size_t j;\n"
        "      for(j=0; j<i; j++) if ((*out)[j]) %s_cleanup((*out)[j]);\n"
        "      free(*out); *out=NULL; json_value_free(val); return rc;\n"
        "    }\n",
        tn, tn));
  }

  CHECK_IO(FPRINTF_HOOK(
      fp, "  }\n  json_value_free(val);\n  return CDD_C_SUCCESS;\n}\n"));

  if (config && config->json_guard)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->json_guard));

  return CDD_C_SUCCESS;
}
