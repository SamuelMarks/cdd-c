/**
 * @file fs.h
 * @brief Filesystem utility functions for safe I/O, path manipulation, and
 * directory management. Includes directory traversal.
 * @author Samuel Marks
 */

#ifndef FS_H
#define FS_H

/* clang-format off */
#include "c_cdd/no_discard.h"
#include <errno.h>
#include "cdd_c_error.h"
#include <stdio.h>
#include <c_cdd_export.h>
#if defined(_WIN32) || defined(_MSC_VER)
#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Windows compatibility macros and types */
#if defined(_WIN32) || defined(_MSC_VER)
/** @brief Platform path separator string */
#define PATH_SEP "\\"
/** @brief Platform path separator character */
#define PATH_SEP_C '\\'

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
/** @brief Platform stat structure typedef */
typedef struct _stat32 c_stat;
#else
/** @brief Platform stat structure typedef */
typedef struct stat c_stat;
#endif

/* Map POSIX constants/functions to MSVC equivalents */
#ifndef F_OK
/** @brief Existence test flag for `access()` */
#define F_OK 0
#endif /* !F_OK */

#ifndef W_OK
/** @brief Write permission test flag for `access()` */
#define W_OK 2
#endif /* !W_OK */

/** @brief Alias `rmdir` to `_rmdir` on Windows */
#define rmdir _rmdir

#ifndef PATH_MAX
/** @brief Maximum path length on Windows */
#define PATH_MAX _MAX_PATH
#endif /* !PATH_MAX */

/** @brief Alias `delete_file` to `remove` */
#define delete_file remove
/** @brief Alias `unlink` to `_unlink` on Windows */
#define unlink _unlink

/**
 * @brief Check if a path is a UNC path (Windows only).
 *
 * @param[in] path The path to check.
 * @param[out] out_is_unc Pointer to store 1 if UNC, 0 otherwise.
 * @return 0 on success, EINVAL on missing parameters.
 */
extern C_CDD_EXPORT cdd_c_error_t path_is_unc(const char *path,
                                              int *out_is_unc);

/**
 * @brief Convert ASCII string to Wide string (Windows only).
 *
 * @param[in] s Source ASCII string.
 * @param[out] ws Destination Wide string buffer.
 * @param[in] buf_cap Capacity of the destination buffer in wchar_t elements.
 * @param[out] out_len Pointer to store the number of characters written.
 * @return 0 on success, non-zero error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t ascii_to_wide(const char *s, wchar_t *ws,
                                                size_t buf_cap,
                                                size_t *out_len);

/**
 * @brief Convert Wide string to ASCII string (Windows only).
 *
 * @param[in] ws Source Wide string.
 * @param[out] s Destination ASCII string buffer.
 * @param[in] buf_cap Capacity of the destination buffer in bytes.
 * @param[out] out_len Pointer to store the number of bytes written.
 * @return 0 on success, non-zero error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t wide_to_ascii(const wchar_t *ws, char *s,
                                                size_t buf_cap,
                                                size_t *out_len);

#else
/* POSIX systems */

/** @brief c_stat definition */
typedef struct stat c_stat;

/** @brief PATH_SEP definition */
#define PATH_SEP "/"
/** @brief PATH_SEP_C definition */
#define PATH_SEP_C '/'
/** @brief delete_file definition */
#define delete_file unlink

#endif /* defined(_WIN32) */

/**
 * @brief Error codes mapping to standard errno values where applicable,
 * or custom codes for `fopen` specific failures.
 */
typedef enum FopenError {
  FOPEN_OK = 0,                       /**< No error */
  FOPEN_INVALID_PARAMETER = EINVAL,   /**< Invalid input parameters */
  FOPEN_TOO_MANY_OPEN_FILES = EMFILE, /**< Too many open files */
  FOPEN_OUT_OF_MEMORY = ENOMEM,       /**< Memory allocation failed */
  FOPEN_FILE_NOT_FOUND = ENOENT,      /**< File not found */
  FOPEN_PERMISSION_DENIED = EACCES,   /**< Permission denied */
  FOPEN_FILENAME_TOO_LONG = ERANGE,   /**< Filename too long */
  FOPEN_UNKNOWN_ERROR = -1            /**< Unknown error */
} FopenError_t;

/**
 * @brief Helper to convert internal standard library errno to cdd_c_error_t.
 *
 * @param[in] err The errno value.
 * @return The corresponding cdd_c_error_t enum value.
 */
extern C_CDD_EXPORT cdd_c_error_t errno_to_cdd_error(int err);

/**
 * @brief Join directory and filename into a path.
 *
 * @param[in] dir The directory path.
 * @param[in] name The filename or relative component.
 * @param[out] out_path Pointer to store allocated combined path.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
extern C_CDD_EXPORT cdd_c_error_t fs_path_join(const char *dir,
                                               const char *name,
                                               char **out_path);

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
extern C_CDD_EXPORT NO_DISCARD cdd_c_error_t fs_path_normalize(const char *path,
                                                               char **out_norm);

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
extern C_CDD_EXPORT NO_DISCARD cdd_c_error_t
fs_atomic_write_file(const char *dest_path, const char *content);

/**
 * @brief Format a temporary file path with prefix, number, and suffix.
 *
 * @param[in] dir The temporary directory path.
 * @param[in] prefix Optional prefix (can be NULL).
 * @param[in] num Numeric identifier.
 * @param[in] suffix Optional suffix (can be NULL).
 * @param[out] out_path Pointer to store allocated path string.
 * @return CDD_C_SUCCESS on success, error code otherwise.
 */
extern C_CDD_EXPORT cdd_c_error_t format_tmp_filename(const char *dir,
                                                      const char *prefix,
                                                      unsigned long num,
                                                      const char *suffix,
                                                      char **out_path);

/**
 * @param[out] _out_val Pointer to store the result
 * @brief Helper to convert internal standard library errno to FopenError.
 *
 * @param[in] fopen_error The errno value representing an error.
 * @return The corresponding FopenError enum value.
 */
extern C_CDD_EXPORT cdd_c_error_t fopen_error_from(int fopen_error,
                                                   FopenError_t *_out_val);

/**
 * @brief Struct to hold a file handle and its associated filename.
 * Used to avoid TOCTOU (Time-of-check to time-of-use) race conditions in
 * temporary file creation.
 */
struct FilenameAndPtr {
  FILE *fh;       /**< Open file handle */
  char *filename; /**< Path to the file (malloced) */
};

/**
 * @brief Check if the given path is a directory.
 *
 * @param[in] path The path to check.
 * @param[out] out_is_dir Pointer to store 1 if directory, 0 otherwise.
 * @return 0 on success, EINVAL on missing parameters.
 */
extern C_CDD_EXPORT cdd_c_error_t fs_is_directory(const char *path,
                                                  int *out_is_dir);

/**
 * @brief Extract the base name (filename component) from a path.
 * Allocates a new string which the caller must free.
 *
 * @param[in] path The full path.
 * @param[out] out Pointer to char* where the allocated string will be stored.
 * @return 0 on success, ENOMEM on allocation failure, EINVAL if args invalid.
 */
extern C_CDD_EXPORT cdd_c_error_t get_basename(const char *path, char **out);

/**
 * @brief Extract the directory component from a path.
 * Allocates a new string which the caller must free.
 *
 * @param[in] path The full path.
 * @param[out] out Pointer to char* where the allocated string will be stored.
 * @return 0 on success, ENOMEM on allocation failure, EINVAL if args invalid.
 */
extern C_CDD_EXPORT cdd_c_error_t get_dirname(const char *path, char **out);

/**
 * @brief Read entire file content into a buffer.
 * Allocates the buffer which the caller must free.
 *
 * @param[in] path Path to the file to open.
 * @param[in] mode Mode string for fopen (e.g. "r", "rb").
 * @param[out] out_data Pointer to char* where allocated data will be stored.
 * @param[out] out_size Pointer to size_t where data length will be stored.
 * @return 0 on success, or an error code (errno) on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t read_to_file(const char *path,
                                               const char *mode,
                                               char **out_data,
                                               size_t *out_size);

/**
 * @brief Write string content to a file.
 *
 * @param[in] path Path to the file to write.
 * @param[in] content The null-terminated string to write.
 * @return 0 on success, or error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t fs_write_to_file(const char *path,
                                                   const char *content);

/**
 * @brief Read entire content from an open file stream.
 * Allocates the buffer which the caller must free. Does not close the stream.
 *
 * @param[in] fh Open file handle.
 * @param[out] out_data Pointer to char* where allocated data will be stored.
 * @param[out] out_size Pointer to size_t where data length will be stored.
 * @return 0 on success, or an error code (errno) on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t read_from_fh(FILE *fh, char **out_data,
                                               size_t *out_size);

/**
 * @brief Copy a file from source to destination.
 * Fails if destination already exists.
 *
 * @param[in] dst Destination path.
 * @param[in] src Source path.
 * @return 0 on success, non-zero error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t cp(const char *dst, const char *src);

/**
 * @brief Create a directory.
 * Fails if the directory already exists (unless implementation specific,
 * generally wraps mkdir).
 *
 * @param[in] path Path of directory to create.
 * @return 0 on success, non-zero error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t makedir(const char *path);

/**
 * @brief Create a directory recursively (like `mkdir -p`).
 *
 * @param[in] path Path of directory tree to create.
 * @return 0 on success, non-zero error code from `mkdir` or `stat` on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t makedirs(const char *path);

/**
 * @brief Get a temporary directory path.
 * Allocates a new string which the caller must free.
 *
 * @param[out] out_path Pointer to char* where the path string will be stored.
 * @return 0 on success, ENOMEM or other error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t tempdir(char **out_path);

/**
 * @brief Cleanup FilenameAndPtr struct (close file and free filename).
 *
 * @param[in] file Pointer to struct to clean.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT` if
 * NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
FilenameAndPtr_cleanup(struct FilenameAndPtr *file);

/**
 * @brief Cleanup struct and delete the file from the filesystem.
 *
 * @param[in] file Pointer to struct.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT` if
 * NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
FilenameAndPtr_delete_and_cleanup(struct FilenameAndPtr *file);

/**
 * @brief Create a temporary file with a random name, open it, and return handle
 * + name.
 *
 * @param[in] prefix Optional prefix for the filename (can be NULL).
 * @param[in] suffix Optional suffix for the filename (can be NULL).
 * @param[in] mode Open mode (e.g. "w+", "wb").
 * @param[out] file Output struct containing FILE* and filename string.
 * @return 0 on success, error code on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t
mktmpfilegetnameandfile(const char *prefix, const char *suffix,
                        const char *mode, struct FilenameAndPtr *file);

/**
 * @brief Callback function type for directory walking.
 *
 * @param[in] path Full path of the current entry.
 * @param[in] user_data User data pointer passed to walker.
 * @return 0 to continue, non-zero to stop walking.
 */
typedef cdd_c_error_t (*fs_walk_cb)(const char *path, void *user_data);

/**
 * @brief Recursively walk a directory tree and call callback for each regular
 * file.
 *
 * @param[in] path Root directory path to start traversal.
 * @param[in] cb Callback function to invoke for each file.
 * @param[in] user_data Opaque pointer passed to callback.
 * @return 0 on success, error code (errno) on failure.
 */
extern C_CDD_EXPORT cdd_c_error_t walk_directory(const char *path,
                                                 fs_walk_cb cb,
                                                 void *user_data);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !FS_H */
