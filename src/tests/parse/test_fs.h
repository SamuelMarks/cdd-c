/**
 * @file test_fs.h
 * @brief Unit tests for filesystem utilities.
 */

#ifndef TEST_FS_H
#define TEST_FS_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_c_error.h"
#include "cdd_test_helpers_export.h"
#include "cdd_test_helpers/cdd_helpers.h"
#include "functions/parse/fs.h"
#include <errno.h>
#include <greatest.h>
#include <stdlib.h>

#ifdef _MSC_VER
#include <wchar.h>
#endif /* !_MSC_VER */

#ifndef _MSC_VER
#include <sys/stat.h>
#endif /* !_MSC_VER */
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/**
 * @brief Unit test test_get_basename.
 * @return Greatest test result.
 */
TEST test_get_basename(void) {
  char *res = NULL;
  int is_dir = 0;
  int rc = 0;

  rc = get_basename(PATH_SEP "foo" PATH_SEP "bar" PATH_SEP "baz.txt", &res);
  rc += 0;
  ASSERT_EQ(0, rc);
  ASSERT_STR_EQ("baz.txt", res);
  free(res);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_is_directory(NULL, &is_dir));
  ASSERT_EQ(
      0, fs_is_directory("/path/that/does/not/exist/ever/ever/ever", &is_dir));
  ASSERT_EQ(0, is_dir);

  rc = get_basename("file.txt", &res);
  ASSERT_EQ(0, rc);
  ASSERT_STR_EQ("file.txt", res);
  free(res);

  rc = get_basename(PATH_SEP "foo" PATH_SEP "bar" PATH_SEP, &res);
  ASSERT_EQ(0, rc);
  ASSERT_STR_EQ("bar", res);
  free(res);

  rc = get_basename(NULL, &res);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_read_to_file_error.
 * @return Greatest test result.
 */
TEST test_read_to_file_error(void) {
  int rc = 0;
  size_t size = 0;
  char *s = NULL;

  rc = read_to_file("file_that_does_not_exist.xyz", "r", &s, &size);
  rc += 0;
  ASSERT(rc != CDD_C_SUCCESS);
  ASSERT_EQ(NULL, s);

  rc = read_to_file(NULL, "r", &s, &size);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, rc);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Helper function mock_walk_cb.
 * @param[in] path Parameter path.
 * @param[in,out] user_data Parameter user_data.
 * @return Result status or value.
 */
static cdd_c_error_t mock_walk_cb(const char *path, void *user_data) {
  int *count = (int *)user_data;
  if (path)
    (*count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Unit test test_walk_directory.
 * @return Greatest test result.
 */
TEST test_walk_directory(void) {
  /* Setup structure:
     walk_test_root/
       a.txt
       sub/
         b.txt
  */
  char *sys_tmp = NULL;
  char *root = NULL;
  int count = 0;
  int rc = 0;

  /* tempdir returns system temp path usually */
  rc = tempdir(&sys_tmp);
  rc += 0;
  ASSERT_EQ(0, rc);

  /* Create a unique subdirectory to avoid counting other temp files */
  ASSERT_NEQ(-1,
             asprintf(&root, "%s%swalk_test_%d", sys_tmp, PATH_SEP, rand()));
  free(sys_tmp);

  rc = makedirs(root);
  ASSERT_EQ(0, rc);

  {
    char *sub = NULL;
    char *f1 = NULL;
    char *f2 = NULL;

    if (asprintf(&sub, "%s%ssub", root, PATH_SEP)) {
    }
    g_cdd_last_alloc_err = makedir(sub);

    if (asprintf(&f1, "%s%sa.txt", root, PATH_SEP)) {
    }
    g_cdd_last_alloc_err = write_to_file(f1, "a");

    if (asprintf(&f2, "%s%sb.txt", sub, PATH_SEP)) {
    }
    g_cdd_last_alloc_err = write_to_file(f2, "b");

    rc = walk_directory(root, mock_walk_cb, &count);
    ASSERT_EQ(0, rc);
    /* Expect 2 files */
    ASSERT_EQ(2, count);

    remove(f2);
    remove(f1);
    rmdir(sub);
    rmdir(root);

    free(sub);
    free(f1);
    free(f2);
  }
  free(root);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_makedir_check.
 * @return Greatest test result.
 */
TEST test_makedir_check(void) {
  char *t = NULL;
  char *p = NULL;
  g_cdd_last_alloc_err = tempdir(&t);
  if (asprintf(&p, "%s%snewdir", t, PATH_SEP)) {
  }
  ASSERT_EQ(0, makedir(p));
  rmdir(p);
  /* Don't try to remove system temp dir (t) */
  /* rmdir(t); */
  free(p);
  free(t);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_fs_fopen_error_from.
 * @return Greatest test result.
 */
TEST test_fs_fopen_error_from(void) {
  FopenError_t err;

  g_cdd_last_alloc_err = fopen_error_from(0, &err);
  ASSERT_EQ(FOPEN_OK, err);
  g_cdd_last_alloc_err = fopen_error_from(EINVAL, &err);
  ASSERT_EQ(FOPEN_INVALID_PARAMETER, err);
  g_cdd_last_alloc_err = fopen_error_from(EMFILE, &err);
  ASSERT_EQ(FOPEN_TOO_MANY_OPEN_FILES, err);
  g_cdd_last_alloc_err = fopen_error_from(ENOMEM, &err);
  ASSERT_EQ(FOPEN_OUT_OF_MEMORY, err);
  g_cdd_last_alloc_err = fopen_error_from(ENOENT, &err);
  ASSERT_EQ(FOPEN_FILE_NOT_FOUND, err);
  g_cdd_last_alloc_err = fopen_error_from(EACCES, &err);
  ASSERT_EQ(FOPEN_PERMISSION_DENIED, err);
  g_cdd_last_alloc_err = fopen_error_from(EIO, &err);
  ASSERT_EQ(FOPEN_UNKNOWN_ERROR, err);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_cp.
 * @return Greatest test result.
 */
TEST test_fs_cp(void) {
  FILE *f;
  int rc = 0;

#if defined(_MSC_VER)
  rc += 0;
  if (fopen_s(&f, "test_cp_src.txt", "w") != 0)
    f = NULL;
#else
  f = fopen("test_cp_src.txt", "w");
#endif
  fprintf(f, "test");
  if (f)
    fclose(f);

  rc = cp("test_cp_dst.txt", "test_cp_src.txt");
  ASSERT_EQ(0, rc);

  remove("test_cp_src.txt");
  remove("test_cp_dst.txt");

  /* Test error */
  rc = cp("invalid/dst/path", "invalid_src.txt");

  ASSERT(rc != 0);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_basename_dirname_edge_cases.
 * @return Greatest test result.
 */
TEST test_fs_basename_dirname_edge_cases(void) {
  char *out = NULL;

  /* get_basename edges */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, get_basename("foo", NULL));

  ASSERT_EQ(0, get_basename("///", &out));
  ASSERT_STR_EQ("/", out);
  free(out);
  out = NULL;

  /* get_dirname edges */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, get_dirname("foo", NULL));

  ASSERT_EQ(0, get_dirname("foo///", &out));
  ASSERT_STR_EQ(".", out);
  free(out);
  out = NULL;

  ASSERT_EQ(0, get_dirname("foo\\\\\\", &out));
  ASSERT_STR_EQ(".", out);
  free(out);
  out = NULL;

  ASSERT_EQ(0, get_dirname("///", &out));
  ASSERT_STR_EQ("/", out);
  free(out);
  out = NULL;
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_dirname_more_edge_cases.
 * @return Greatest test result.
 */
TEST test_fs_dirname_more_edge_cases(void) {
  char *out = NULL;

  ASSERT_EQ(0, get_dirname("", &out));
  ASSERT_STR_EQ(".", out);
  free(out);
  out = NULL;

  ASSERT_EQ(0, get_dirname("foo//bar", &out));
  ASSERT_STR_EQ("foo", out);
  free(out);
  out = NULL;

  ASSERT_EQ(0, get_dirname("foo/bar///", &out));
  ASSERT_STR_EQ("foo", out);
  free(out);
  out = NULL;
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_write_to_file.
 * @return Greatest test result.
 */
TEST test_fs_write_to_file(void) {
  char *tmp_dir = NULL;
  char *file_path = NULL;
  char *out_data = NULL;
  size_t sz = 0;

  g_cdd_last_alloc_err = tempdir(&tmp_dir);
  if (asprintf(&file_path, "%s%ctest_write.txt", tmp_dir, PATH_SEP_C)) {
  }

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_write_to_file(NULL, "data"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_write_to_file(file_path, NULL));

  ASSERT_EQ(0, fs_write_to_file(file_path, "hello world"));

  g_cdd_last_alloc_err = read_to_file(file_path, "r", &out_data, &sz);
  ASSERT_STR_EQ("hello world", out_data);

  free(out_data);
  remove(file_path);
  /* Don't try to remove system temp dir (tmp_dir) */
  free(file_path);
  free(tmp_dir);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_dirname_foo.
 * @return Greatest test result.
 */
TEST test_fs_dirname_foo(void) {
  char *out = NULL;

  ASSERT_EQ(0, get_dirname("foo", &out));
  ASSERT_STR_EQ(".", out);
  free(out);
  out = NULL;
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_fs_cdd_fopen_too_long.
 * @return Greatest test result.
 */
TEST test_fs_cdd_fopen_too_long(void) {
  FopenError_t err;

  ASSERT_EQ(0, fopen_error_from(ERANGE, &err));
  ASSERT_EQ(FOPEN_FILENAME_TOO_LONG, err);
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Unit test test_read_from_fh_errors.
 * @return Greatest test result.
 */
TEST test_read_from_fh_errors(void) {
  FILE *f;
#if defined(_MSC_VER)
  if (((f = cdd_test_tmpfile_global()) == NULL))
    f = NULL;
#else
  f = cdd_test_tmpfile_global();
#endif
  {
    char *data = NULL;
    size_t sz = 0;

    /* Test invalid args */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, read_from_fh(NULL, &data, &sz));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, read_from_fh(f, NULL, &sz));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, read_from_fh(f, &data, NULL));

    if (f)
      fclose(f);
    g_fail_io_after = -1;
    PASS();
  }
}

#ifdef _MSC_VER
TEST test_ascii_wide_conversion(void) {
  wchar_t wbuf[32];
  char abuf[32];
  size_t wlen = 0;
  size_t alen = 0;
  int rc = 0;

  /* ascii_to_wide */
  rc = ascii_to_wide("hello", wbuf, 32, &wlen);
  rc += 0;
  ASSERT_EQ(0, rc);
  ASSERT_EQ(5, wlen);

  /* wide_to_ascii */
  rc = wide_to_ascii(wbuf, abuf, 32, &alen);
  ASSERT_EQ(0, rc);
  ASSERT_EQ(5, alen);
  ASSERT_STR_EQ("hello", abuf);

  /* errors */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, ascii_to_wide(NULL, wbuf, 32, &wlen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ascii_to_wide("test", NULL, 32, &wlen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ascii_to_wide("test", wbuf, 0, &wlen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ascii_to_wide("test", wbuf, 32, NULL));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, wide_to_ascii(NULL, abuf, 32, &alen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, wide_to_ascii(wbuf, NULL, 32, &alen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, wide_to_ascii(wbuf, abuf, 0, &alen));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, wide_to_ascii(wbuf, abuf, 32, NULL));
  g_fail_io_after = -1;

  PASS();
}
#endif /* _MSC_VER */

/**
 * @brief Unit test test_fs_dirname_slash.
 * @return Greatest test result.
 */
TEST test_fs_dirname_slash(void) {
  char *out = NULL;

  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, get_dirname("/", &out));
  g_cdd_alloc_fail = 0;

  PASS();
}

/**
 * @brief Unit test test_fs_filename_and_ptr.
 * @return Greatest test result.
 */
TEST test_fs_filename_and_ptr(void) {
  struct FilenameAndPtr fap = {0};

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, FilenameAndPtr_cleanup(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            FilenameAndPtr_delete_and_cleanup(NULL));

  fap.filename = C_CDD_MALLOC(10);
#if defined(_MSC_VER)
  strcpy_s(fap.filename, 10, "foo.txt");
#else
  strcpy(fap.filename, "foo.txt");
#endif
  /* We don't want to actually delete it, so we mock or just let unlink fail
   * gracefully */
  ASSERT_EQ(CDD_C_SUCCESS, FilenameAndPtr_delete_and_cleanup(&fap));

  fap.filename = C_CDD_MALLOC(10);
#if defined(_MSC_VER)
  strcpy_s(fap.filename, 10, "foo.txt");
#else
  strcpy(fap.filename, "foo.txt");
#endif
  ASSERT_EQ(CDD_C_SUCCESS, FilenameAndPtr_cleanup(&fap));

  PASS();
}

/**
 * @brief Unit test test_fs_errors_untestable.
 * @return Greatest test result.
 */
TEST test_fs_errors_untestable(void) {
  struct FilenameAndPtr fap = {0};

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, FilenameAndPtr_cleanup(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            FilenameAndPtr_delete_and_cleanup(NULL));

  fap.filename = C_CDD_MALLOC(10);
#if defined(_MSC_VER)
  strcpy_s(fap.filename, 10, "foo.txt");
#else
  strcpy(fap.filename, "foo.txt");
#endif
  /* We don't want to actually delete it, so we mock or just let unlink fail
   * gracefully */
  ASSERT_EQ(CDD_C_SUCCESS, FilenameAndPtr_delete_and_cleanup(&fap));

  fap.filename = C_CDD_MALLOC(10);
#if defined(_MSC_VER)
  strcpy_s(fap.filename, 10, "foo.txt");
#else
  strcpy(fap.filename, "foo.txt");
#endif
  ASSERT_EQ(CDD_C_SUCCESS, FilenameAndPtr_cleanup(&fap));

  PASS();
}

/**
 * @brief Unit test for `fs_path_normalize` and `fs_atomic_write_file`,
 * including compare-before-write short-circuit and OOM / IO fault injection.
 * @return Greatest test result.
 */
TEST test_fs_path_normalize_and_atomic_write(void) {
  char *norm = NULL;
  char *read_back = NULL;
  size_t rsz = 0;
  char big_a[5000];
  char big_b[5000];

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_path_normalize(NULL, &norm));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_path_normalize("a/b", NULL));

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("", &norm));
  ASSERT_STR_EQ(".", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("././", &norm));
  ASSERT_STR_EQ(".", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS,
            fs_path_normalize("a/./b//c/../d/e/f/g/h/i/j/k/../m", &norm));
  ASSERT_STR_EQ("a/b/d/e/f/g/h/i/j/m", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("../a/../../b/./c", &norm));
  ASSERT_STR_EQ("../../b/c", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("/a/b/../../../c//d/", &norm));
  ASSERT_STR_EQ("/c/d", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("///", &norm));
  ASSERT_STR_EQ("/", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS,
            fs_path_normalize(
                "C:\\src\\gawk\\extension\\..\\missing_d\\strptime.c", &norm));
  ASSERT_STR_EQ("C:/src/gawk/missing_d/strptime.c", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("C:", &norm));
  ASSERT_STR_EQ("C:.", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize("C:\\", &norm));
  ASSERT_STR_EQ("C:/", norm);
  C_CDD_FREE(norm);

  ASSERT_EQ(CDD_C_SUCCESS,
            fs_path_normalize("\\\\srv\\share\\dir\\..\\hdr.h", &norm));
  ASSERT_STR_EQ("//srv/share/hdr.h", norm);
  C_CDD_FREE(norm);

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 10; fk++) {
      cdd_c_error_t orc;
      norm = NULL;
      g_cdd_alloc_fail = fk;
      orc = fs_path_normalize("a/b/c/d/e/f/g/h/i/j/k", &norm);
      g_cdd_alloc_fail = 0;
      C_CDD_FREE(norm);
      if (orc == CDD_C_SUCCESS)
        break;
    }
    g_cdd_cst_realloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY,
              fs_path_normalize("a/b/c/d/e/f/g/h/i/j", &norm));
    g_cdd_cst_realloc_fail = 0;
  }
#endif
  {
    static const char *const k_extra_paths[] = {"\\\\srv\\share\\dir\\..\\f.c",
                                                "/\\srv2/share/f.c",
                                                "\\//triple",
                                                "///triple/slash",
                                                "\\\\\\triple\\bslash",
                                                "//",
                                                ".x/../ab/..",
                                                "../.x/.."};
    size_t epi;
    char long_fn[320];
    for (epi = 0; epi < sizeof(k_extra_paths) / sizeof(k_extra_paths[0]);
         epi++) {
      ASSERT_EQ(CDD_C_SUCCESS, fs_path_normalize(k_extra_paths[epi], &norm));
      C_CDD_FREE(norm);
      norm = NULL;
    }
    memset(long_fn, 'x', sizeof(long_fn) - 1);
    long_fn[sizeof(long_fn) - 1] = '\0';
    ASSERT_NEQ(CDD_C_SUCCESS, fs_atomic_write_file(long_fn, "fail"));
  }

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, fs_atomic_write_file(NULL, "x"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            fs_atomic_write_file("test_at_null.c", NULL));

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_at_dir/sub"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            fs_atomic_write_file("test_at_dir", "x"));

  memset(big_a, 'A', sizeof(big_a) - 1);
  big_a[sizeof(big_a) - 1] = '\0';
  memcpy(big_b, big_a, sizeof(big_a));
  big_b[4500] = 'B';

  ASSERT_EQ(CDD_C_SUCCESS,
            fs_atomic_write_file("test_at_dir/sub/out.c", big_a));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_atomic_write_file("test_at_dir/sub/out.c", big_a));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_atomic_write_file("test_at_dir/sub/out.c", big_b));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_atomic_write_file("test_at_dir/sub/out.c", "AAA"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_atomic_write_file("test_at_dir/sub/out.c", big_a));
  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_at_dir/sub/out.c", "rb", &read_back, &rsz));
  ASSERT_EQ(sizeof(big_a) - 1, rsz);
  ASSERT_EQ(0, memcmp(read_back, big_a, rsz));
  C_CDD_FREE(read_back);

  ASSERT_EQ(CDD_C_SUCCESS, fs_atomic_write_file("test_at_cwd.c", "int x;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, fs_atomic_write_file("test_at_cwd.c", "int x;\n"));
  ASSERT_NEQ(CDD_C_SUCCESS,
             fs_atomic_write_file("test_at_cwd.c/sub/fail.c", "int x;\n"));

#ifdef CDD_BUILD_TESTS
  g_fail_io_after = 88;
  ASSERT_EQ(CDD_C_ERROR_IO,
            fs_atomic_write_file("test_at_cwd.c", "int changed_88;\n"));
  g_fail_io_after = -1;
#if !defined(_WIN32) && !defined(__DOS__) && !defined(__WATCOMC__)
  g_fail_io_after = 89;
  ASSERT_EQ(CDD_C_ERROR_IO,
            fs_atomic_write_file("test_at_cwd.c", "int changed_89;\n"));
  g_fail_io_after = -1;
#endif
  {
    int fk;
    for (fk = 1; fk <= 15; fk++) {
      cdd_c_error_t orc;
      g_cdd_alloc_fail = fk;
      orc = fs_atomic_write_file("test_at_dir/sub/oom.c", "int oom;\n");
      g_cdd_alloc_fail = 0;
      if (orc == CDD_C_SUCCESS)
        break;
    }
    remove("test_at_dir/sub/oom.c");
  }
#endif

  remove("test_at_cwd.c");
  remove("test_at_dir/sub/out.c");
#ifdef _WIN32
  _rmdir("test_at_dir/sub");
  _rmdir("test_at_dir");
#else
  rmdir("test_at_dir/sub");
  rmdir("test_at_dir");
#endif
  PASS();
}

/**
 * @brief Executes the fs_suite test suite.
 */
SUITE(fs_suite) {

  RUN_TEST(test_fs_fopen_error_from);
  RUN_TEST(test_fs_cp);
  RUN_TEST(test_get_basename);
  RUN_TEST(test_read_to_file_error);
  RUN_TEST(test_read_from_fh_errors);
  RUN_TEST(test_walk_directory);
  RUN_TEST(test_makedir_check);
  RUN_TEST(test_fs_basename_dirname_edge_cases);
  RUN_TEST(test_fs_dirname_more_edge_cases);
  RUN_TEST(test_fs_write_to_file);
  RUN_TEST(test_fs_dirname_slash);
  RUN_TEST(test_fs_dirname_foo);
  RUN_TEST(test_fs_cdd_fopen_too_long);
  RUN_TEST(test_fs_errors_untestable);
  RUN_TEST(test_fs_path_normalize_and_atomic_write);
  RUN_TEST(test_fs_filename_and_ptr);
#ifdef _MSC_VER
  RUN_TEST(test_ascii_wide_conversion);
#endif
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !TEST_FS_H */
