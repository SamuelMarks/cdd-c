/**
 * @file cmake_parser.c
 * @brief Implementation of basic CMakeLists.txt structure manipulation.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "c_cdd_export.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "functions/parse/cmake_parser.h"
/* clang-format on */

/**
 * @brief Duplicates a null-terminated string with test OOM injection support.
 *
 * @param[in] s Source string to duplicate.
 * @param[out] out_val Output pointer receiving the newly allocated copy.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t my_strdup(const char *s, char **out_val) {
  size_t len;
  char *d;
  *out_val = NULL;
  len = strlen(s) + 1;
#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      d = NULL;
    else
      d = (char *)C_CDD_MALLOC(len);
  }
#else
  d = (char *)C_CDD_MALLOC(len);
#endif
  if (!d)
    return CDD_C_ERROR_MEMORY;
  memcpy(d, s, len);
  *out_val = d;
  return CDD_C_SUCCESS;
}

/*
 * @brief Initializes a CMakeLists.txt modification context.
 *
 * @param[out] mod Pointer to the CMakeModifier structure to initialize.
 * @param[in] filepath Path to the target `CMakeLists.txt` file.
 * @param[in] target_name Optional CMake target name (may be NULL).
 * @return 0 on success, ENOMEM on failure.
 */
cdd_c_error_t cmake_modifier_init(struct CMakeModifier *mod,
                                  const char *filepath,
                                  const char *target_name) {
  cdd_c_error_t rc;
  if (!mod || !filepath)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  mod->filepath = NULL;
  mod->target_name = NULL;
  rc = my_strdup(filepath, &mod->filepath);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (target_name) {
    rc = my_strdup(target_name, &mod->target_name);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(mod->filepath);
      mod->filepath = NULL;
      return rc;
    }
  }
  mod->compile_opts = NULL;
  mod->compile_opts_n = 0;
  mod->link_libs = NULL;
  mod->link_libs_n = 0;

  return CDD_C_SUCCESS;
}

/*
 * @brief Registers a compiler option to inject into a CMake target.
 *
 * @param[in,out] mod CMakeModifier context to update.
 * @param[in] opt Compiler option string to append.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t cmake_modifier_add_compile_opt(struct CMakeModifier *mod,
                                             const char *opt) {
  char **new_opts;
  cdd_c_error_t rc_cm;
  if (!mod || !opt)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      new_opts = NULL;
    else
      new_opts = (char **)C_CDD_REALLOC(
          mod->compile_opts, (mod->compile_opts_n + 1) * sizeof(char *));
  }
#else
  new_opts = (char **)C_CDD_REALLOC(mod->compile_opts,
                                    (mod->compile_opts_n + 1) * sizeof(char *));
#endif
  if (!new_opts) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
    return CDD_C_ERROR_MEMORY;
  }
  mod->compile_opts = new_opts;

  rc_cm = my_strdup(opt, &mod->compile_opts[mod->compile_opts_n]);
  if (rc_cm != CDD_C_SUCCESS)
    return rc_cm;

  mod->compile_opts_n++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Registers a link library to inject into a CMake target.
 *
 * @param[in,out] mod CMakeModifier context to update.
 * @param[in] lib Library name string to append.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t cmake_modifier_add_link_lib(struct CMakeModifier *mod,
                                          const char *lib) {
  char **new_libs;
  cdd_c_error_t rc_cm;
  if (!mod || !lib)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      new_libs = NULL;
    else
      new_libs = (char **)C_CDD_REALLOC(mod->link_libs, (mod->link_libs_n + 1) *
                                                            sizeof(char *));
  }
#else
  new_libs = (char **)C_CDD_REALLOC(mod->link_libs,
                                    (mod->link_libs_n + 1) * sizeof(char *));
#endif
  if (!new_libs) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
    return CDD_C_ERROR_MEMORY;
  }
  mod->link_libs = new_libs;

  rc_cm = my_strdup(lib, &mod->link_libs[mod->link_libs_n]);
  if (rc_cm != CDD_C_SUCCESS)
    return rc_cm;

  mod->link_libs_n++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Releases memory held by a CMake modifier context.
 *
 * @param[in,out] mod Pointer to the CMakeModifier context to free.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t cmake_modifier_free(struct CMakeModifier *mod) {
  size_t i;
  if (!mod)
    return CDD_C_SUCCESS;

  C_CDD_FREE(mod->filepath);
  if (mod->target_name)
    C_CDD_FREE(mod->target_name);

  if (mod->compile_opts) {
    for (i = 0; i < mod->compile_opts_n; i++) {
      C_CDD_FREE(mod->compile_opts[i]);
    }
    C_CDD_FREE(mod->compile_opts);
  }

  if (mod->link_libs) {
    for (i = 0; i < mod->link_libs_n; i++) {
      C_CDD_FREE(mod->link_libs[i]);
    }
    C_CDD_FREE(mod->link_libs);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Reads the entire contents of a file into a null-terminated string.
 *
 * @param[in] filename Path to the file to read.
 * @param[out] out_len Output pointer receiving the number of bytes read.
 * @param[out] out_val Output pointer receiving the allocated file contents.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t read_file_to_string(const char *filename, size_t *out_len,
                                         char **out_val) {
  FILE *f;
  char *buf = NULL;
  long size;

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  if (fopen_s(&f, filename, "rb") != 0) {
    *out_val = NULL;
    return CDD_C_SUCCESS;
  }
#else
#if defined(_MSC_VER)
  fopen_s(&f, filename, "rb");
#else
#if defined(_MSC_VER)
  fopen_s(&f, filename, "rb");
#else
#if defined(_MSC_VER)
  if (fopen_s(&f, filename, "rb") != 0)
    f = NULL;
#else
  f = fopen(filename, "rb");
#endif
#endif
#endif
  if (!f) {
    *out_val = NULL;
    return CDD_C_SUCCESS;
  }
#endif

  fseek(f, 0, SEEK_END);
  size = ftell(f);
  fseek(f, 0, SEEK_SET);

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      buf = NULL;
    else
      buf = (char *)C_CDD_MALLOC((size_t)size + 1);
  }
#else
  buf = (char *)C_CDD_MALLOC((size_t)size + 1);
#endif
  if (!buf) {
    fclose(f);
    *out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }

  {
    size_t bytes = fread(buf, 1, (size_t)size, f);
    buf[bytes] = '\0';
    *out_len = bytes;
  }
  fclose(f);
  {
    *out_val = buf;
    return CDD_C_SUCCESS;
  }
}

/* Simple append implementation ignoring sophisticated replacement for now */
/*
 * @brief Applies registered compile options and libraries to a CMakeLists.txt
 * file.
 *
 * @param[in] mod Configured CMakeModifier context.
 * @param[out] out_diff Output pointer receiving the newly allocated unified
 * diff string.
 * @return 0 on success.
 */
cdd_c_error_t cmake_modifier_apply_diff(const struct CMakeModifier *mod,
                                        char **out_diff) {
  size_t len = 0;
  char *src = NULL;
  char *diff;
  size_t diff_cap = 2048;
  size_t diff_len = 0;
  size_t i;
  int lines_count = 0;
  char *str_buf;
  size_t str_buf_len = 0;
  {
    cdd_c_error_t rc_cm = read_file_to_string(mod->filepath, &len, &src);
    if (rc_cm != CDD_C_SUCCESS)
      return rc_cm;
  }

  if (!src) {
    /* If file doesn't exist, we just simulate appending to empty */
    {
      cdd_c_error_t rc_cm = my_strdup("", &src);
      if (rc_cm != CDD_C_SUCCESS)
        return rc_cm;
    }
    len = 0;
  }

  for (i = 0; i < len; i++) {
    if (src[i] == '\n')
      lines_count++;
  }
  if (len > 0 && src[len - 1] != '\n')
    lines_count++;
  if (lines_count == 0)
    lines_count = 1; /* For empty files */

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      diff = NULL;
    else
      diff = (char *)C_CDD_MALLOC(diff_cap);
  }
#else
  diff = (char *)C_CDD_MALLOC(diff_cap);
#endif
  if (!diff) {
    C_CDD_FREE(src);
    return CDD_C_ERROR_MEMORY;
  }

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  diff_len += _snprintf_s(diff + diff_len, diff_cap - diff_len, _TRUNCATE,
                          "--- %s\n+++ %s\n", mod->filepath, mod->filepath);
#else
  diff_len +=
      (size_t)CDD_SNPRINTF(diff + diff_len, diff_cap - diff_len,
                           "--- %s\n+++ %s\n", mod->filepath, mod->filepath);
#endif

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_alloc;
    if (g_cdd_fail_alloc && --g_cdd_fail_alloc == 0)
      str_buf = NULL;
    else
      str_buf = (char *)C_CDD_MALLOC(1024);
  }
#else
  str_buf = (char *)C_CDD_MALLOC(1024);
#endif
  if (!str_buf) {
    C_CDD_FREE(src);
    C_CDD_FREE(diff);
    return CDD_C_ERROR_MEMORY;
  }
  str_buf[0] = '\0';

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                             _TRUNCATE, "if(MSVC)\n");
#else
  str_buf_len += (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len,
                                      "if(MSVC)\n");
#endif

  if (mod->compile_opts_n > 0) {
    if (mod->target_name) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len += _snprintf_s(
          str_buf + str_buf_len, 1024 - str_buf_len, _TRUNCATE,
          "    target_compile_options(%s PRIVATE", mod->target_name);
#else
      str_buf_len += (size_t)CDD_SNPRINTF(
          str_buf + str_buf_len, 1024 - str_buf_len,
          "    target_compile_options(%s PRIVATE", mod->target_name);
#endif
    } else {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                                 _TRUNCATE, "    add_compile_options(");
#else
      str_buf_len +=
          (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len,
                               "    add_compile_options(");
#endif
    }
    for (i = 0; i < mod->compile_opts_n; i++) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                                 _TRUNCATE, " %s", mod->compile_opts[i]);
#else
      str_buf_len +=
          (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len, " %s",
                               mod->compile_opts[i]);
#endif
    }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                               _TRUNCATE, ")\n");
#else
    str_buf_len +=
        (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len, ")\n");
#endif
  }

  if (mod->link_libs_n > 0) {
    if (mod->target_name) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len +=
          _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len, _TRUNCATE,
                      "    target_link_libraries(%s PRIVATE", mod->target_name);
#else
      str_buf_len += (size_t)CDD_SNPRINTF(
          str_buf + str_buf_len, 1024 - str_buf_len,
          "    target_link_libraries(%s PRIVATE", mod->target_name);
#endif
    } else {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                                 _TRUNCATE, "    link_libraries(");
#else
      str_buf_len += (size_t)CDD_SNPRINTF(
          str_buf + str_buf_len, 1024 - str_buf_len, "    link_libraries(");
#endif
    }
    for (i = 0; i < mod->link_libs_n; i++) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                                 _TRUNCATE, " %s", mod->link_libs[i]);
#else
      str_buf_len += (size_t)CDD_SNPRINTF(
          str_buf + str_buf_len, 1024 - str_buf_len, " %s", mod->link_libs[i]);
#endif
    }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                               _TRUNCATE, ")\n");
#else
    str_buf_len +=
        (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len, ")\n");
#endif
  }

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  str_buf_len += _snprintf_s(str_buf + str_buf_len, 1024 - str_buf_len,
                             _TRUNCATE, "endif()\n");
#else
  str_buf_len += (size_t)CDD_SNPRINTF(str_buf + str_buf_len, 1024 - str_buf_len,
                                      "endif()\n");
#endif

  {
    /* Hunk appended at EOF */
    int new_lines = 0;
    for (i = 0; i < str_buf_len; i++) {
      if (str_buf[i] == '\n')
        new_lines++;
    }

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    diff_len += _snprintf_s(diff + diff_len, diff_cap - diff_len, _TRUNCATE,
                            "@@ -%d,0 +%d,%d @@\n", lines_count, lines_count,
                            new_lines);
#else
    diff_len += (size_t)CDD_SNPRINTF(diff + diff_len, diff_cap - diff_len,
                                     "@@ -%d,0 +%d,%d @@\n", lines_count,
                                     lines_count, new_lines);
#endif

    /* Append lines */
    {
      char *line_start = str_buf;
      while (*line_start) {
        char *nl = strchr(line_start, '\n');
        int l_len = (int)(nl - line_start);
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
        diff_len += _snprintf_s(diff + diff_len, diff_cap - diff_len, _TRUNCATE,
                                "+%.*s\n", l_len, line_start);
#else
        diff_len += (size_t)CDD_SNPRINTF(diff + diff_len, diff_cap - diff_len,
                                         "+%.*s\n", l_len, line_start);
#endif
        line_start = nl + 1;
      }
    }
  }

  *out_diff = diff;
  C_CDD_FREE(str_buf);
  C_CDD_FREE(src);

  return CDD_C_SUCCESS;
}
