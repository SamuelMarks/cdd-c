/** @brief Enable rand_s support in MSVC CRT */
#define _CRT_RAND_S
/* clang-format off */
#include "c_cdd/memory.h"
#include <stdlib.h>
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#define _CRT_RAND_S
#endif

#include "c_cdd/safe_crt_msvc.h"

#include "functions/parse/str.h"
/**
 * @file fs.c
 * @brief Implementation of filesystem utilities.
 * Includes POSIX and Windows specific implementations for recursive directory
 * walking.
 * @author Samuel Marks
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "c_cdd/log.h"
#include "functions/parse/fs.h"
#include "functions/str_includes.h"

#ifdef CDD_BUILD_TESTS
extern int g_fail_io_after;
extern int g_io_calls;
#endif

/*
 * @brief Join directory and filename into a path.
 *
 * @param[in] dir Directory path prefix.
 * @param[in] name File or subdirectory name to append.
 * @param[out] out_path Output pointer receiving the newly allocated joined path string.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t fs_path_join(const char *dir, const char *name,
                           char **out_path) {
  size_t dir_len, name_len;
  char *res;

  if (!dir || !name || !out_path)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  dir_len = strlen(dir);
  name_len = strlen(name);
  res = (char *)C_CDD_MALLOC(dir_len + 1 + name_len + 1);
  if (!res)
    return CDD_C_ERROR_MEMORY;

#if defined(_MSC_VER)
  sprintf_s(res, dir_len + 1 + name_len + 1, "%s%c%s", dir, PATH_SEP_C, name);
#else
  CDD_SNPRINTF(res, dir_len + 1 + name_len + 1, "%s%c%s", dir, PATH_SEP_C, name);
#endif
  *out_path = res;
  return CDD_C_SUCCESS;
}

/*
 * @brief Format a temporary file path with prefix, number, and suffix.
 *
 * @param[in] dir Base temporary directory path.
 * @param[in] prefix Optional filename prefix (may be NULL).
 * @param[in] num Random numeric token to embed in the filename.
 * @param[in] suffix Optional filename suffix (may be NULL).
 * @param[out] out_path Output pointer receiving the newly allocated temporary file path.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t format_tmp_filename(const char *dir, const char *prefix,
                                  unsigned long num, const char *suffix,
                                  char **out_path) {
  size_t total_len;
  const char *pfx = prefix ? prefix : "";
  const char *sfx = suffix ? suffix : "";
  char num_buf[32];
  char *res;

  if (!dir || !out_path)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#if defined(_MSC_VER)
  sprintf_s(num_buf, sizeof(num_buf), "%lu", num);
#else
  CDD_SNPRINTF(num_buf, sizeof(num_buf), "%lu", num);
#endif

  total_len = strlen(dir) + 1 + strlen(pfx) + strlen(num_buf) + strlen(sfx) + 1;
  res = (char *)C_CDD_MALLOC(total_len);
  if (!res)
    return CDD_C_ERROR_MEMORY;

#if defined(_MSC_VER)
  sprintf_s(res, total_len, "%s%c%s%s%s", dir, PATH_SEP_C, pfx, num_buf, sfx);
#else
  CDD_SNPRINTF(res, total_len, "%s%c%s%s%s", dir, PATH_SEP_C, pfx, num_buf, sfx);
#endif
  *out_path = res;
  return CDD_C_SUCCESS;
}

/*
 * @brief Helper to convert internal standard library errno to cdd_c_error_t.
 *
 * @param[in] err Standard C `errno` integer value.
 * @return Mapped `cdd_c_error_t` value.
 */
cdd_c_error_t errno_to_cdd_error(int err) {
  if (err == 0) return CDD_C_SUCCESS;
  if (err == ENOENT) return CDD_C_ERROR_NOT_FOUND;
  if (err == ENOMEM) return CDD_C_ERROR_MEMORY;
  if (err == EINVAL) return CDD_C_ERROR_INVALID_ARGUMENT;
  return CDD_C_ERROR_IO;
}

#ifdef _WIN32
#include <process.h>
#ifndef WIN32_LEAN_AND_MEAN
/** @brief Exclude rarely-used stuff from Windows headers. */
#define WIN32_LEAN_AND_MEAN
#endif
#if defined(_MSC_VER)
#include <share.h>
#endif
#if !defined(_MSC_VER) || defined(__INTEL_COMPILER)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <fileapi.h>
#include <winnls.h>
#include <winsock2.h>
#endif
#endif
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#include "c_cddConfig.h"
/* windef.h must precede winbase.h to prevent DWORD redefinition errors */
#include "win_compat_sym.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>

#include <direct.h>
#if !defined(_MSC_VER) || _MSC_VER >= 1900
#include <fileapi.h>
#endif
#include <winerror.h>
/* strtok_s is defined as a macro for strtok_r in fs.h if needed, or by system
 * headers */

/* <windows_utils> */
#ifndef strdup
/** @brief Alias `strdup` to `_strdup` on MSVC. */
#define strdup _strdup
#endif

#ifdef PATHCCH_LIB
#include <pathcch.h>
#endif /* !PATHCCH_LIB */
#if defined(_MSC_VER) && _MSC_VER < 1900
/* #include <shlobj.h> */
#else
/* #include <shlobj_core.h> */
#endif
#elif defined(__WATCOMC__) || defined(__DOS__)
#include <direct.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
/* No dirent.h on DOS Watcom natively */
#else /* POSIX */
#include <dirent.h>
#include <fcntl.h>
#if !defined(_MSC_VER) || _MSC_VER >= 1800
#include <inttypes.h>
#endif
#include <libgen.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(_MSC_VER)
#include <io.h>
#else
#include "c_cdd/log.h"
#if defined(_MSC_VER)
#include <io.h>
#else
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif
#endif
/* clang-format on */
#endif
#endif /* defined(_MSC_VER) && !defined(__INTEL_COMPILER) */

#if defined(WIN32) || defined(_WIN32) || defined(__WIN32__) || defined(__NT__)
/* Windows specific logic or typedefs if needed */
#endif

/* <windows_utils> */

#if defined(_WIN32)
/**
 * @brief Converts a UTF-8/ASCII string to a Windows wide-character string.
 *
 * @param[in] s Source narrow string.
 * @param[out] ws Destination wide-character buffer.
 * @param[in] buf_cap Capacity of `ws` in `wchar_t` elements.
 * @param[out] out_len Output pointer receiving the number of wide characters
 * written (excluding null terminator).
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t ascii_to_wide(const char *s, wchar_t *ws, size_t buf_cap,
                            size_t *out_len) {
  int result;
  if (s == NULL || ws == NULL || buf_cap == 0 || out_len == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  result = MultiByteToWideChar(
      /* Code Page */ CP_ACP,
      /* dwFlags */ 0,
      /* lpMultiByteStr */ s,
      /* cbMultiByte */ -1,
      /* lpWideCharStr */ ws,
      /* cchWideChar */ (int)buf_cap);

  if (result == 0) {
    /* GetLastError() could be mapped, but for now generic failure */
    return CDD_C_ERROR_IO;
  }

  *out_len = (size_t)result - 1; /* Result includes null terminator count */
  return CDD_C_SUCCESS;
}

/**
 * @brief Converts a Windows wide-character string to a UTF-8/ASCII string.
 *
 * @param[in] ws Source wide-character string.
 * @param[out] s Destination narrow character buffer.
 * @param[in] buf_cap Capacity of `s` in bytes.
 * @param[out] out_len Output pointer receiving the number of bytes written
 * (excluding null terminator).
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t wide_to_ascii(const wchar_t *ws, char *s, size_t buf_cap,
                            size_t *out_len) {
  int result;
  if (ws == NULL || s == NULL || buf_cap == 0 || out_len == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  result = WideCharToMultiByte(
      /* Code Page */ CP_ACP,
      /* dwFlags */ 0,
      /* lpWideCharStr */ ws,
      /* cchWideChar */ -1,
      /* lpMultiByteStr */ s,
      /* cbMultiByte */ (int)buf_cap,
      /* lpDefaultChar */ NULL,
      /* lpUsedDefaultChar */ NULL);

  if (result == 0) {
    return CDD_C_ERROR_IO;
  }

  *out_len = (size_t)result - 1;
  return CDD_C_SUCCESS;
}
#endif /* defined(_WIN32) */
/* </windows_utils> */

/**
 * @brief Duplicate a string.
 * Helper for cross-platform compatibility to ensure ENOMEM is handled cleanly
 * if we were wrapping it, but here we just blindly use strdup.
 * Caller checks for NULL return.
 */

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
/** @brief Platform stat function alias */
#define c_stat_func _stat32
/** @brief Checks if stat mode corresponds to a directory */
#define IS_DIR(mode) (((mode) & _S_IFMT) == _S_IFDIR)
#else
/** @brief Platform stat function alias */
#define c_stat_func stat
/** @brief IS_DIR definition */
#define IS_DIR(mode) S_ISDIR(mode)
#endif

/*
 * @brief Checks whether a filesystem path refers to an existing directory.
 *
 * @param[in] path Filesystem path to inspect.
 * @param[out] out_is_dir Output pointer receiving 1 if existing directory, 0
 * otherwise.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT` if
 * NULL.
 */
cdd_c_error_t fs_is_directory(const char *path, int *out_is_dir) {
  c_stat st;
  if (!out_is_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_is_dir = 0;
  if (!path)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (c_stat_func(path, &st) != 0) {
    return CDD_C_SUCCESS; /* Not an error to not exist, just not a dir */
  }
  *out_is_dir = IS_DIR(st.st_mode);
  return CDD_C_SUCCESS;
}

/*
 * @brief Retrieves the basename component of a filesystem path.
 *
 * @param[in] path Input filesystem path string.
 * @param[out] out Output pointer receiving the newly allocated basename string.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t get_basename(const char *path, char **out) {
  const char *start_p, *p;
  size_t len;
  char *ret;

  if (!out || !path)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (*path == '\0') {
    return c_cdd_strdup(".", out);
  }

  p = path + strlen(path) - 1;
  /* Skip trailing separators */
  while (p > path && (*p == '/' || *p == '\\')) {
    p--;
  }

  /* Check if it was all separators (e.g. "///") -> returns "/" */
  if (p == path && (*p == '/' || *p == '\\')) {
    *out = (char *)C_CDD_MALLOC(2);
    if (!*out)
      return CDD_C_ERROR_MEMORY;
    (*out)[0] = '/';
    (*out)[1] = '\0';
    return CDD_C_SUCCESS;
  }

  start_p = p;
  /* Move back to start of filename */
  while (start_p > path && *(start_p - 1) != '/' && *(start_p - 1) != '\\') {
    start_p--;
  }

  len = (size_t)(p - start_p) + 1;
  ret = (char *)C_CDD_MALLOC(len + 1);
  if (!ret) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
    return CDD_C_ERROR_MEMORY;
  }

  memcpy(ret, start_p, len);
  ret[len] = '\0';

  *out = ret;
  return CDD_C_SUCCESS;
}

/*
 * @brief Retrieves the parent directory component of a filesystem path.
 *
 * @param[in] path Input filesystem path string.
 * @param[out] out Output pointer receiving the newly allocated dirname string.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t get_dirname(const char *path, char **out) {
  const char *p;
  size_t len;
  char *ret;

  if (!out || !path)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (*path == '\0') {
    return c_cdd_strdup(".", out);
  }

  p = path + strlen(path) - 1;
  /* Skip trailing separators */
  while (p > path && (*p == '/' || *p == '\\')) {
    p--;
  }

  /* Move back until separator found */
  while (p > path && *p != '/' && *p != '\\') {
    p--;
  }

  /* If path is like "/foo", p now points to '/'. We want to return "/" (or "\"
   * on win) */
  if (p == path) {
    if (*p == '/' || *p == '\\') {
      len = 1; /* Root */
      ret = (char *)C_CDD_MALLOC(2);
      if (!ret)
        return CDD_C_ERROR_MEMORY;
      ret[0] = '/';
      ret[1] = '\0';
      *out = ret;
      return CDD_C_SUCCESS;
    } else {
      /* No separator found, e.g. "foo" -> "." */
      return c_cdd_strdup(".", out);
    }
  } else {
    /* If we stopped at a separator, that's the end of dirname.
     * Unless it's like "C:\", but this logic treats leading slash as root
     * length 1. Strip trailing separators from the dirname, e.g. "a///" -> "a".
     */
    while (p > path && (*p == '/' || *p == '\\')) {
      p--;
    }
    len = (size_t)(p - path) + 1;
  }

  ret = (char *)C_CDD_MALLOC(len + 1);
  if (!ret) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
    return CDD_C_ERROR_MEMORY;
  }

  memcpy(ret, path, len);
  ret[len] = '\0';
  *out = ret;
  return CDD_C_SUCCESS;
}

/** @brief Chunk size in bytes for buffered file reading */
enum { READ_CHUNK_SIZE = 4096 };

/*
 * @brief Maps a C errno value from fopen into a `FopenError_t` code.
 *
 * @param[in] fopen_error Standard C `errno` integer value from `fopen`.
 * @param[out] _out_val Output pointer receiving the mapped `FopenError_t` enum
 * value.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT` if
 * NULL.
 */
cdd_c_error_t fopen_error_from(int fopen_error, FopenError_t *_out_val) {
  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (fopen_error) {
  case 0: {
    *_out_val = FOPEN_OK;
    return CDD_C_SUCCESS;
  }
  case EINVAL: {
    *_out_val = FOPEN_INVALID_PARAMETER;
    return CDD_C_SUCCESS;
  }
  case EMFILE: {
    *_out_val = FOPEN_TOO_MANY_OPEN_FILES;
    return CDD_C_SUCCESS;
  }
  case ENOMEM: {
    *_out_val = FOPEN_OUT_OF_MEMORY;
    return CDD_C_SUCCESS;
  }
  case ENOENT: {
    *_out_val = FOPEN_FILE_NOT_FOUND;
    return CDD_C_SUCCESS;
  }
  case EACCES: {
    *_out_val = FOPEN_PERMISSION_DENIED;
    return CDD_C_SUCCESS;
  }
  case ERANGE: {
    *_out_val = FOPEN_FILENAME_TOO_LONG;
    return CDD_C_SUCCESS;
  }
  default: {
    *_out_val = FOPEN_UNKNOWN_ERROR;
    return CDD_C_SUCCESS;
  }
  }
}

/*
 * @brief Writes a byte buffer to a file path, overwriting any existing file.
 *
 * @param[in] path Destination file path.
 * @param[in] content Null-terminated string content to write.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t fs_write_to_file(const char *path, const char *content) {
  FILE *f;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int close_rc;
  int fputs_res;

  if (!path || !content)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  if (fopen_s(&f, path, "w") != 0)
    f = NULL;
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, "w");
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, "w");
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, "w");
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, "w");
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, "w");
#else
  f = fopen(path, "w");
#endif
#endif
#endif
#endif
#endif
#endif

  if (!f) {
    return errno_to_cdd_error(errno);
  }

#ifdef CDD_BUILD_TESTS
  fputs_res = (g_fail_io_after == 88) ? -1 : fputs(content, f);
#else
  fputs_res = fputs(content, f);
#endif
  if (fputs_res < 0)
    rc = CDD_C_ERROR_IO;

  close_rc = fclose(f);
#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 89) {
    close_rc = -1;
    errno = EIO;
  }
  if (g_fail_io_after == 85) {
    rc = CDD_C_ERROR_IO;
    close_rc = -1;
    errno = EIO;
  }
#endif
  if (close_rc != 0 && rc == CDD_C_SUCCESS) {
    return errno_to_cdd_error(errno);
  }

  return rc;
}

/**
 * @brief Frees `*out_data` when `err_rc` indicates failure and propagates
 * `err_rc`.
 *
 * @param[in,out] out_data Output buffer pointer to clear on failure.
 * @param[in,out] out_size Output size pointer to clear on failure.
 * @param[in] err_rc Error code to propagate.
 * @return `err_rc` unaltered.
 */
static cdd_c_error_t cleanup_read_output(char **out_data, size_t *out_size,
                                         cdd_c_error_t err_rc) {
  if (err_rc != CDD_C_SUCCESS && *out_data != NULL) {
    C_CDD_FREE(*out_data);
    *out_data = NULL;
    *out_size = 0;
  }
  return err_rc;
}

/**
 * @brief Closes `f` after `read_from_fh` and reconciles read and close errors.
 *
 * @param[in,out] f Open file handle to close.
 * @param[in] internal_rc Result returned by `read_from_fh`.
 * @param[in,out] out_data Output buffer pointer.
 * @param[in,out] out_size Output size pointer.
 * @return `CDD_C_SUCCESS` on success, or the preserved read/close error code.
 */
static cdd_c_error_t finish_read_to_file(FILE *f, cdd_c_error_t internal_rc,
                                         char **out_data, size_t *out_size) {
  int close_rc = fclose(f);
#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 86) {
    close_rc = -1;
    errno = EIO;
  }
  if (g_fail_io_after == 87) {
    internal_rc = CDD_C_ERROR_IO;
    close_rc = -1;
    errno = EIO;
  }
#endif
  if (close_rc != 0) {
    if (internal_rc == CDD_C_SUCCESS) {
      return cleanup_read_output(out_data, out_size, errno_to_cdd_error(errno));
    }
  }
  return cleanup_read_output(out_data, out_size, internal_rc);
}

/*
 * @brief Reads the contents of a file path into a newly allocated buffer.
 *
 * @param[in] path Source file path to read.
 * @param[in] mode File open mode string (e.g., `"r"` or `"rb"`).
 * @param[out] out_data Output pointer receiving the newly allocated file
 * buffer.
 * @param[out] out_size Output pointer receiving the number of bytes read.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t read_to_file(const char *path, const char *mode, char **out_data,
                           size_t *out_size) {
  FILE *f = NULL;

  if (!path || !mode || !out_data || !out_size) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  *out_data = NULL;
  *out_size = 0;

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  {
    errno_t e = fopen_s(&f, path, mode);
    if (e != 0) {
      return errno_to_cdd_error((int)e);
    }
    if (f == NULL) {
      return CDD_C_ERROR_IO;
    }
  }
#else
#if defined(_MSC_VER)
  fopen_s(&f, path, mode);
#else
  f = fopen(path, mode);
#endif
  if (f == NULL) {
    return errno_to_cdd_error(errno);
  }
#endif

  return finish_read_to_file(f, read_from_fh(f, out_data, out_size), out_data,
                             out_size);
}

/*
 * @brief Reads all bytes from an open FILE stream into a newly allocated
 * buffer.
 *
 * @param[in,out] fh Open file handle to read from.
 * @param[out] out_data Output pointer receiving the newly allocated buffer.
 * @param[out] out_size Output pointer receiving the number of bytes read.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t read_from_fh(FILE *fh, char **out_data, size_t *out_size) {
  char *buffer = NULL;
  size_t total_read = 0;
  size_t capacity = 0;
  size_t read_now;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!fh || !out_data || !out_size)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  do {
    /* If buffer handles huge files, standard capacity doubling is fine */
    if (total_read + READ_CHUNK_SIZE + 1 > capacity) {
      size_t new_capacity = capacity == 0 ? READ_CHUNK_SIZE + 1 : capacity * 2;
      char *new_buffer = (char *)C_CDD_REALLOC(buffer, new_capacity);
      if (!new_buffer) {
        C_CDD_FREE(buffer);
        return CDD_C_ERROR_MEMORY;
      }
      buffer = new_buffer;
      capacity = new_capacity;
    }
    read_now = fread(buffer + total_read, 1, READ_CHUNK_SIZE, fh);
    total_read += read_now;
  } while (read_now == READ_CHUNK_SIZE);

#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 98 || g_fail_io_after == 99) {
    if (g_fail_io_after == 99)
      errno = 0;
    else
      errno = EIO;
  }
  if (ferror(fh) || g_fail_io_after == 98 || g_fail_io_after == 99) {
#else
  if (ferror(fh)) {
#endif
    rc = errno_to_cdd_error(errno);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(buffer);
      return rc;
    }
    C_CDD_FREE(buffer);
    return CDD_C_ERROR_IO;
  }

  /* Null terminate just in case text usage */
  buffer[total_read] = '\0';

  *out_data = buffer;
  *out_size = total_read;
  return CDD_C_SUCCESS;
}

/*
 * @brief Copies a file from a source path to a destination path.
 *
 * @param[in] dst Destination file path.
 * @param[in] src Source file path.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
cdd_c_error_t cp(const char *dst, const char *src) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  if (!dst || !src)
    return CDD_C_ERROR_INVALID_ARGUMENT;
#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 66 || g_fail_io_after == 77 || g_fail_io_after == 64)
    return CDD_C_ERROR_IO;
#endif
  if (!CopyFileA(src, dst, TRUE)) {
    return errno_to_cdd_error((int)GetLastError());
  }
  return CDD_C_SUCCESS;
#else
  int fd_to, fd_from;
  char buf[READ_CHUNK_SIZE];
  ssize_t nread;
  int saved_err = 0;
  char *out_ptr;
  ssize_t nwritten;
  int close_res;

  if (!dst || !src)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  fd_from = open(src, O_RDONLY);
  if (fd_from < 0) {
    return errno_to_cdd_error(errno);
  }

  /* O_EXCL to fail if dest exists */
  fd_to = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd_to < 0) {
    saved_err = errno;
    close(fd_from);
    return errno_to_cdd_error(saved_err);
  }

  while ((nread = read(fd_from, buf, sizeof(buf))) > 0) {
    out_ptr = buf;
    do {
      nwritten = write(fd_to, out_ptr, (unsigned int)nread);
#ifdef CDD_BUILD_TESTS
      if (g_fail_io_after == 66) {
        nwritten = -1;
        errno = EIO;
      }
      if (g_fail_io_after == 63) {
        nwritten = 1;
        g_fail_io_after = -1;
      }
      if (g_fail_io_after == 62) {
        nwritten = -1;
        errno = EINTR;
        g_fail_io_after = -1;
      }
#endif
      if (nwritten >= 0) {
        nread -= nwritten;
        out_ptr += nwritten;
      } else if (errno != EINTR) {
        saved_err = errno;
        goto out_error;
      }
    } while (nread > 0);
  }

#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 77) {
    nread = -1;
    errno = EIO;
  }
#endif

  if (nread < 0) {
    saved_err = errno;
  }

out_error:
  if (saved_err != 0) {
    close(fd_to);
    close(fd_from);
    return errno_to_cdd_error(saved_err);
  }

  close_res = close(fd_to);
#ifdef CDD_BUILD_TESTS
  if (g_fail_io_after == 64) {
    close_res = -1;
    errno = EIO;
  }
#endif
  if (close_res < 0) {
    saved_err = errno;
    close(fd_from);
    return errno_to_cdd_error(saved_err);
  }
  close(fd_from);
  return CDD_C_SUCCESS;
#endif
}

/**
 * @brief Lexically normalize a filesystem path, collapsing duplicate
 * separators, `.` segments, and `segment/..` components while preserving drive
 * prefixes and root slashes.
 *
 * @param[in] path Input filesystem path string.
 * @param[out] out_norm Pointer receiving newly allocated normalized path.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` if NULL,
 * or `CDD_C_ERROR_MEMORY` on allocation failure.
 */
cdd_c_error_t fs_path_normalize(const char *path, char **out_norm) {
  struct fs_seg_t {
    const char *s; /**< Segment start pointer */
    size_t len;    /**< Segment byte length */
  };
  struct fs_seg_t *segs = NULL;
  size_t num_segs = 0;
  size_t cap_segs = 0;
  const char *p;
  char drive[3];
  int is_abs = 0;
  int is_unc = 0;
  size_t out_cap = 4;
  size_t si;
  char *res = NULL;
  size_t w = 0;

  if (!path || !out_norm)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_norm = NULL;

  drive[0] = '\0';
  p = path;
  if (isalpha((unsigned char)p[0]) && p[1] == ':') {
    drive[0] = p[0];
    drive[1] = ':';
    drive[2] = '\0';
    p += 2;
  }

  if (drive[0] == '\0' && (p[0] == '/' || p[0] == '\\') &&
      (p[1] == '/' || p[1] == '\\') && p[2] != '/' && p[2] != '\\' &&
      p[2] != '\0') {
    is_unc = 1;
    is_abs = 1;
    p += 2;
  } else if (p[0] == '/' || p[0] == '\\') {
    is_abs = 1;
    while (*p == '/' || *p == '\\')
      p++;
  }

  while (*p != '\0') {
    const char *seg_s;
    size_t seg_l;
    while (*p == '/' || *p == '\\')
      p++;
    if (*p == '\0')
      break;
    seg_s = p;
    while (*p != '\0' && *p != '/' && *p != '\\')
      p++;
    seg_l = (size_t)(p - seg_s);
    if (seg_l == 1 && seg_s[0] == '.') {
      continue;
    }
    if (seg_l == 2 && memcmp(seg_s, "..", 2) == 0) {
      if (num_segs > 0 && !(segs[num_segs - 1].len == 2 &&
                            memcmp(segs[num_segs - 1].s, "..", 2) == 0)) {
        num_segs--;
        continue;
      }
      if (is_abs)
        continue;
    }
    if (num_segs >= cap_segs) {
      size_t new_cap = (cap_segs == 0) ? 8u : (cap_segs * 2u);
      struct fs_seg_t *nb = (struct fs_seg_t *)C_CDD_REALLOC(
          (void *)segs, new_cap * sizeof(struct fs_seg_t));
      if (!nb) {
        C_CDD_FREE((void *)segs);
        return CDD_C_ERROR_MEMORY;
      }
      segs = nb;
      cap_segs = new_cap;
    }
    segs[num_segs].s = seg_s;
    segs[num_segs].len = seg_l;
    num_segs++;
  }

  for (si = 0; si < num_segs; si++) {
    out_cap += segs[si].len + 1u;
  }
  res = (char *)C_CDD_MALLOC(out_cap + 4u);
  if (!res) {
    C_CDD_FREE((void *)segs);
    return CDD_C_ERROR_MEMORY;
  }

  if (drive[0] != '\0') {
    res[w++] = drive[0];
    res[w++] = ':';
  }
  if (is_unc) {
    res[w++] = '/';
    res[w++] = '/';
  } else if (is_abs) {
    res[w++] = '/';
  }

  for (si = 0; si < num_segs; si++) {
    if (si > 0)
      res[w++] = '/';
    memcpy(res + w, segs[si].s, segs[si].len);
    w += segs[si].len;
  }
  if (w == 0 || (drive[0] != '\0' && !is_abs && num_segs == 0)) {
    res[w++] = '.';
  }
  res[w] = '\0';
  C_CDD_FREE((void *)segs);
  *out_norm = res;
  return CDD_C_SUCCESS;
}

/**
 * @brief Atomically write string content to `dest_path`, short-circuiting when
 * existing file bytes match `content` (preserving mtimes) and publishing via a
 * sibling temporary file rename (`MoveFileExA` on Windows, `rename` on POSIX).
 *
 * @param[in] dest_path Target file path to write.
 * @param[in] content Null-terminated string content to write.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` if
 * `dest_path` is NULL or a directory, or `CDD_C_ERROR_IO` /
 * `CDD_C_ERROR_MEMORY` on failure.
 */
cdd_c_error_t fs_atomic_write_file(const char *dest_path, const char *content) {
  static unsigned long s_tmp_seq = 0;
  int dest_is_dir = 0;
  char *parent_dir = NULL;
  char *tmp_path = NULL;
  FILE *existing_f = NULL;
  FILE *tmp_f = NULL;
  size_t content_len;
  unsigned long seq;
  unsigned long pid_ul;
  size_t tmp_cap;
  cdd_c_error_t rc;

  if (!content)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = fs_is_directory(dest_path, &dest_is_dir);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (dest_is_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  content_len = strlen(content);

  /* 1. Compare-before-write short-circuit to preserve mtimes and avoid write
        locks when `dest_path` already contains identical bytes */
#if defined(_MSC_VER)
  existing_f = _fsopen(dest_path, "rb", _SH_DENYNO);
#else
  existing_f = fopen(dest_path, "rb");
#endif
  if (existing_f != NULL) {
    char cmp_buf[4096];
    size_t off = 0;
    int matches = 1;
    while (off < content_len) {
      size_t chunk = (content_len - off < sizeof(cmp_buf)) ? (content_len - off)
                                                           : sizeof(cmp_buf);
      size_t nrd = fread(cmp_buf, 1, chunk, existing_f);
      if (nrd != chunk || memcmp(cmp_buf, content + off, chunk) != 0) {
        matches = 0;
        break;
      }
      off += chunk;
    }
    if (matches && fgetc(existing_f) != EOF)
      matches = 0;
    fclose(existing_f);
    if (matches)
      return CDD_C_SUCCESS;
  }

  /* 2. Ensure parent directory exists */
  rc = get_dirname(dest_path, &parent_dir);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (strcmp(parent_dir, ".") != 0) {
    rc = makedirs(parent_dir);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(parent_dir);
      return rc;
    }
  }

  /* 3. Format unique sibling temporary path `<dest_path>.<pid>.<seq>.cddtmp` */
  seq = ++s_tmp_seq;
#if defined(_WIN32)
  pid_ul = (unsigned long)_getpid();
#elif defined(__DOS__) || defined(__WATCOMC__)
  pid_ul = 0UL;
#else
  pid_ul = (unsigned long)getpid();
#endif

#if defined(__DOS__)
  tmp_cap = strlen(parent_dir) + 32u;
  tmp_path = (char *)C_CDD_MALLOC(tmp_cap);
  if (!tmp_path) {
    C_CDD_FREE(parent_dir);
    return CDD_C_ERROR_MEMORY;
  }
  CDD_SNPRINTF(tmp_path, tmp_cap, "%s%c$CD%05lu.TMP", parent_dir, PATH_SEP_C,
               seq % 100000UL);
#else
  tmp_cap = strlen(dest_path) + 64u;
  tmp_path = (char *)C_CDD_MALLOC(tmp_cap);
  if (!tmp_path) {
    C_CDD_FREE(parent_dir);
    return CDD_C_ERROR_MEMORY;
  }
#if defined(_MSC_VER)
  sprintf_s(tmp_path, tmp_cap, "%s.%lu.%lu.cddtmp", dest_path, pid_ul, seq);
#else
  CDD_SNPRINTF(tmp_path, tmp_cap, "%s.%lu.%lu.cddtmp", dest_path, pid_ul, seq);
#endif
#endif
  C_CDD_FREE(parent_dir);

#if defined(_MSC_VER)
  if (fopen_s(&tmp_f, tmp_path, "wb") != 0)
    tmp_f = NULL;
#else
  tmp_f = fopen(tmp_path, "wb");
#endif
  if (!tmp_f) {
    C_CDD_FREE(tmp_path);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  {
    size_t written = fwrite(content, 1, content_len, tmp_f);
    int fl_rc = fflush(tmp_f);
    int cl_rc = fclose(tmp_f);
#ifdef CDD_BUILD_TESTS
    if (g_fail_io_after == 88) {
      written = content_len + 1u;
    }
#endif
    if ((written != content_len) | (fl_rc != 0) | (cl_rc != 0)) {
      delete_file(tmp_path);
      C_CDD_FREE(tmp_path);
      return CDD_C_ERROR_IO;
    }
  }

  /* 4. Atomically publish `tmp_path` -> `dest_path` */
#if defined(_WIN32)
  {
    int attempt;
    int moved = 0;
    for (attempt = 0; attempt < 16; attempt++) {
      if (MoveFileExA(tmp_path, dest_path, 0x1UL | 0x8UL) != 0) {
        moved = 1;
        break;
      }
      {
        unsigned long werr = GetLastError();
        if (werr != 5UL && werr != 32UL)
          break;
        Sleep(2UL);
      }
    }
    if (!moved) {
      delete_file(tmp_path);
      C_CDD_FREE(tmp_path);
      return CDD_C_ERROR_IO;
    }
  }
#elif defined(__DOS__) || defined(__WATCOMC__)
  if (access(dest_path, F_OK) == 0) {
    delete_file(dest_path);
  }
  if (rename(tmp_path, dest_path) != 0) {
    delete_file(tmp_path);
    C_CDD_FREE(tmp_path);
    return CDD_C_ERROR_IO;
  }
#else
  {
    int ren_rc = rename(tmp_path, dest_path);
#ifdef CDD_BUILD_TESTS
    if (g_fail_io_after == 89) {
      ren_rc = -1;
    }
#endif
    if (ren_rc != 0) {
      delete_file(tmp_path);
      C_CDD_FREE(tmp_path);
      return CDD_C_ERROR_IO;
    }
  }
#endif

  C_CDD_FREE(tmp_path);
  return CDD_C_SUCCESS;
}
