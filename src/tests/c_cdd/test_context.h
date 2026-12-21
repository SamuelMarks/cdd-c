/**
 * @file test_context.h
 * @brief Unit tests for `cdd_context_t` allocator, VFS, and socket VTables.
 *
 * @author Samuel Marks
 */

#ifndef TEST_CONTEXT_H
#define TEST_CONTEXT_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/** @brief Enable Parson JSON DOM OOM bridge helpers in `cdd_greatest_oom.h`. */
#define CDD_GREATEST_OOM_WITH_JSON 1
/** @brief Enable mock socket stream & spy helpers in `cdd_greatest_oom.h`. */
#define CDD_GREATEST_OOM_WITH_MOCK_SOCKET 1
#include "arazzo/emit/arazzo.h"
#include "arazzo/parse/arazzo.h"
#include "c_cdd/context.h"
#include "c_cdd/json_dom.h"
#include "c_cdd/memory.h"
#include "cdd_test_helpers/cdd_greatest_oom.h"
#include "cdd_test_helpers/cdd_helpers.h"
#include "functions/parse/fs.h"
/* clang-format on */

/**
 * @brief Tests `cdd_context_init_default`, `cdd_context_set_global`,
 * `cdd_context_get_global`, and VFS/allocator VTable callbacks.
 * @return Test or helper result.
 */
TEST test_cdd_context_lifecycle_and_vtables(void) {
  cdd_context_t ctx;
  const cdd_context_t *active = NULL;
  void *ptr = NULL;
  char *dup = NULL;
  FILE *fp = NULL;
  char buf[16];
  size_t n_io = 0;
  int is_dir = 0;
  void *dir_handle = NULL;
  const char *tmp_file = "test_build_dir/cdd_ctx_test.txt";

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_context_init_default(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_context_get_global(NULL));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_context_init_default(&ctx));
  ctx.user_data = &ctx;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_context_set_global(&ctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_context_get_global(&active));
  ASSERT_EQ(&ctx, active);
  ASSERT_EQ(&ctx, active->user_data);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_context_set_global(NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_context_get_global(&active));
  ASSERT(active != NULL);
  ASSERT_EQ(NULL, active->user_data);

  /* Allocator VTable */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->allocator.malloc_fn(16, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->allocator.calloc_fn(4, 4, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->allocator.realloc_fn(NULL, 16, NULL));

  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, active->allocator.malloc_fn(16, &ptr));
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, active->allocator.calloc_fn(4, 4, &ptr));
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, active->allocator.realloc_fn(NULL, 16, &ptr));
  g_cdd_alloc_fail = 0;

  ASSERT_EQ(CDD_C_SUCCESS, active->allocator.malloc_fn(16, &ptr));
  ASSERT(ptr != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, active->allocator.realloc_fn(ptr, 32, &ptr));
  ASSERT(ptr != NULL);
  g_cdd_last_alloc_err = active->allocator.free_fn(ptr);

  ptr = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, active->allocator.calloc_fn(4, 4, &ptr));
  ASSERT(ptr != NULL);
  g_cdd_last_alloc_err = active->allocator.free_fn(ptr);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->allocator.strdup_fn(NULL, &dup));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->allocator.strdup_fn("hello", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, active->allocator.strdup_fn("hello", &dup));
  ASSERT_STR_EQ("hello", dup);
  g_cdd_last_alloc_err = active->allocator.free_fn(dup);

  /* VFS VTable error and success paths */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.fopen_fn(NULL, "r", &fp));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.fopen_fn("a", NULL, &fp));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.fopen_fn("a", "r", NULL));
  ASSERT_EQ(CDD_C_ERROR_IO,
            active->vfs.fopen_fn("/nonexistent_dir_xyz/file.txt", "r", &fp));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fread_fn(NULL, 1, 1, fp, &n_io));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fwrite_fn(NULL, 1, 1, fp, &n_io));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.fclose_fn(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.stat_fn(NULL, &is_dir));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.stat_fn(".", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.opendir_fn(NULL, &dir_handle));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, active->vfs.opendir_fn(".", NULL));

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_build_dir"));

  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fopen_fn(tmp_file, "wb", &fp));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fread_fn(buf, 1, 1, NULL, &n_io));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fread_fn(buf, 1, 1, fp, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fwrite_fn("abc", 1, 3, NULL, &n_io));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            active->vfs.fwrite_fn("abc", 1, 3, fp, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fwrite_fn("abc", 1, 3, fp, &n_io));
  ASSERT_EQ(3, n_io);
  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fclose_fn(fp));

  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fopen_fn(tmp_file, "rb", &fp));
  /* Writing to a read-only stream fails */
  ASSERT_EQ(CDD_C_ERROR_IO, active->vfs.fwrite_fn("abc", 1, 3, fp, &n_io));
  clearerr(fp);
  memset(buf, 0, sizeof(buf));
  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fread_fn(buf, 1, 3, fp, &n_io));
  ASSERT_EQ(3, n_io);
  ASSERT_STR_EQ("abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.fclose_fn(fp));

  ASSERT_EQ(CDD_C_SUCCESS, active->vfs.stat_fn("test_build_dir", &is_dir));
  ASSERT_EQ(1, is_dir);
  ASSERT_EQ(CDD_C_SUCCESS,
            active->vfs.opendir_fn("test_build_dir", &dir_handle));
  ASSERT(dir_handle != NULL);
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
            active->vfs.opendir_fn(tmp_file, &dir_handle));
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
            active->vfs.opendir_fn("/nonexistent_dir_xyz", &dir_handle));

  remove(tmp_file);
  PASS();
}

/**
 * @brief Full-stack `greatest_oom_target_cb` sweeping both `cdd_context_t` and
 * `cdd_json_*` (Parson) across Arazzo v1.1.0 JSON parsing, round-trip emission,
 * and DOM cleanup.
 *
 * @param[in] udata Optional Arazzo JSON input string (`const char *`).
 * @return `GREATEST_ERR_SUCCESS` or `GREATEST_ERR_OUT_OF_MEMORY`.
 */
NO_DISCARD static greatest_err_t
test_sweep_arazzo_json_oom_target(void *udata) {
  static const char k_default_arazzo[] =
      "{\"arazzo\":\"1.1.0\","
      "\"info\":{\"title\":\"Flow\",\"version\":\"1.0.0\"},"
      "\"sourceDescriptions\":[{\"name\":\"api\",\"url\":\"./openapi.json\","
      "\"type\":\"openapi\"}],"
      "\"workflows\":[{\"workflowId\":\"login\","
      "\"steps\":[{\"stepId\":\"s1\",\"operationId\":\"postLogin\"}]}]}";
  const char *src_json = udata != NULL ? (const char *)udata : k_default_arazzo;
  cdd_context_t ctx;
  struct Arazzo_Spec spec;
  char *emitted_json = NULL;
  greatest_err_t b_rc = GREATEST_ERR_SUCCESS;
  greatest_err_t u_rc = GREATEST_ERR_SUCCESS;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t f_rc = CDD_C_SUCCESS;

  memset(&spec, 0, sizeof(spec));
  b_rc = cdd_greatest_oom_bind_full(&ctx);
  if (b_rc != GREATEST_ERR_SUCCESS) {
    return b_rc;
  }
  rc = arazzo_load_from_json(src_json, &spec);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc = arazzo_write_spec_to_json(&spec, &emitted_json);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup:
  if (emitted_json != NULL) {
    f_rc = c_cdd_do_free(emitted_json);
  }
  {
    cdd_c_error_t s_rc = arazzo_spec_free(&spec);
    if (f_rc == CDD_C_SUCCESS) {
      f_rc = s_rc;
    }
  }
  u_rc = cdd_greatest_oom_unbind_defer(NULL);
  if (u_rc != GREATEST_ERR_SUCCESS) {
    return u_rc;
  }
  if (f_rc != CDD_C_SUCCESS) {
    return cdd_to_greatest_oom_err(f_rc);
  }
  return cdd_to_greatest_oom_err(rc);
}

/**
 * @brief Verifies `greatest.h` OOM sweeps (`ASSERT_OOM_SWEEP`), 1-line targeted
 * OOM ceiling macros (`OOM_SET_MAX_SINGLE`, `OOM_FAIL_EVERY`), `DEFER`,
 * `MOCK_STREAM_*` partial-I/O + fault injection, `SPY_*` call-order assertions,
 * and `VCLOCK_*` virtual-clock timing on `cdd_context_t`.
 *
 * @return Greatest test result.
 */
TEST test_cdd_context_greatest_oom_and_mocks(void) {
  static const char wire_rx[] =
      "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"ok\":true}";
  static const char wire_tx[] = "POST /rpc HTTP/1.1\r\n\r\n";
  static cdd_context_t ctx;
  static cdd_greatest_mock_socket_env_t sock_env;
  const cdd_context_t *active = NULL;
  greatest_mock_stream_t stream;
  greatest_spy_t spy;
  greatest_vclock_t clk;
  char rx_accum[128];
  unsigned char tx_wire[64];
  size_t total_rx = 0U;
  size_t total_tx = 0U;
  size_t chunk_n = 0U;
  int listen_fd = 0;
  int client_fd = 0;
  unsigned long elapsed_ms = 0UL;
  JSON_Value *parsed_body = NULL;
  char *pretty_json = NULL;
  void *blk = NULL;
  cdd_c_error_t c_rc = CDD_C_SUCCESS;

  /* 1. Sticky & single-shot OOM sweeps across cdd_context_t + Parson JSON DOM
   */
  ASSERT_OOM_SWEEP(test_sweep_arazzo_json_oom_target, NULL, 1);
  ASSERT_OOM_SWEEP(test_sweep_arazzo_json_oom_target, NULL, 0);

  /* 2. Targeted max_single_alloc & fail_every rules + leak detection */
  OOM_RESET();
  CDD_GREATEST_OOM_BIND_FULL(&ctx);
  DEFER(cdd_greatest_oom_unbind_defer, &ctx);

  OOM_SET_MAX_SINGLE(24U);
  c_rc = c_cdd_do_malloc(64U, &blk);
  ASSERT_EQ_INT(CDD_C_ERROR_MEMORY, c_rc);
  ASSERT_NULL(blk);
  OOM_SET_MAX_SINGLE(0U);

  /* Exercise calloc, realloc, strdup, and free through tracked context */
  c_rc = c_cdd_do_calloc(4U, 4U, &blk);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(blk);
  c_rc = c_cdd_do_realloc(blk, 48U, &blk);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(blk);
  c_rc = c_cdd_do_free(blk);
  blk = NULL;
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);

  OOM_RESET();
  OOM_FAIL_EVERY(2UL);
  {
    void *first_ok = NULL;
    void *second_oom = NULL;
    c_rc = c_cdd_do_malloc(8U, &first_ok);
    ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
    c_rc = c_cdd_do_malloc(8U, &second_oom);
    ASSERT_EQ_INT(CDD_C_ERROR_MEMORY, c_rc);
    c_rc = c_cdd_do_free(first_ok);
    ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  }
  OOM_FAIL_EVERY(0UL);

  /* 3. Chunked TCP socket simulation via MOCK_STREAM_* + SPY_* */
  memset(rx_accum, 0, sizeof(rx_accum));
  memset(tx_wire, 0, sizeof(tx_wire));
  MOCK_STREAM_INIT(&stream, wire_rx, strlen(wire_rx), tx_wire, sizeof(tx_wire));
  MOCK_STREAM_SET_CHUNKING(&stream, 5U, 6U);
  SPY_INIT(&spy);
  CDD_GREATEST_BIND_MOCK_SOCKET(&ctx, &sock_env, &stream, &spy);

  c_rc = cdd_context_get_global(&active);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(active);

  c_rc = active->socket_vt.socket_fn(2, 1, 0, &listen_fd);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  c_rc = active->socket_vt.bind_fn(listen_fd, "127.0.0.1", 8080);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  c_rc = active->socket_vt.listen_fn(listen_fd, 8);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  c_rc = active->socket_vt.accept_fn(listen_fd, &client_fd);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);

  while (total_tx < strlen(wire_tx)) {
    c_rc = active->socket_vt.send_fn(client_fd, wire_tx + total_tx,
                                     strlen(wire_tx) - total_tx, &chunk_n);
    ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
    ASSERT_GT(chunk_n, 0U);
    ASSERT_LTE(chunk_n, 6U);
    total_tx += chunk_n;
  }
  ASSERT_STR_SPAN_EQ(wire_tx, (const char *)tx_wire, total_tx);

  for (;;) {
    c_rc =
        active->socket_vt.recv_fn(client_fd, rx_accum + total_rx,
                                  sizeof(rx_accum) - 1U - total_rx, &chunk_n);
    ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
    if (chunk_n == 0U) {
      break;
    }
    ASSERT_LTE(chunk_n, 5U);
    total_rx += chunk_n;
  }
  rx_accum[total_rx] = '\0';
  ASSERT_TEXT_EQ(wire_rx, rx_accum);
  EXPECT_SPAN_CASE_EQ("content-type", 12U, &rx_accum[17], 12U);

  /* Parse extracted JSON body under tracked Parson bridge */
  c_rc = cdd_json_parse_string(&rx_accum[51], &parsed_body);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(parsed_body);
  c_rc = cdd_json_serialize_to_string_pretty(parsed_body, &pretty_json);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  ASSERT_NOT_NULL(pretty_json);
  EXPECT_STR_CONTAINS(pretty_json, "\"ok\": true");
  c_rc = cdd_json_free_serialized_string(pretty_json);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  c_rc = cdd_json_value_free(parsed_body);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);

  /* Inject mid-stream EIO fault on next socket operation */
  MOCK_STREAM_INJECT_FAULT(&stream, stream.op_count + 1UL, GREATEST_ERR_IO);
  c_rc = active->socket_vt.send_fn(client_fd, "!", 1U, &chunk_n);
  ASSERT_EQ_INT(CDD_C_ERROR_IO, c_rc);

  c_rc = active->socket_vt.close_fn(client_fd);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);
  c_rc = active->socket_vt.close_fn(listen_fd);
  ASSERT_EQ_INT(CDD_C_SUCCESS, c_rc);

  /* Verify deterministic call sequence and virtual monotonic clock */
  ASSERT_STR_EQ("SOCKET", spy.events[0]);
  ASSERT_STR_EQ("BIND", spy.events[1]);
  ASSERT_STR_EQ("LISTEN", spy.events[2]);
  ASSERT_STR_EQ("ACCEPT", spy.events[3]);

  SPY_INIT(&spy);
  SPY_RECORD(&spy, "PARSE");
  SPY_RECORD(&spy, "TRANSFORM");
  SPY_RECORD(&spy, "EMIT");
  ASSERT_SPY_CSV(&spy, "PARSE,TRANSFORM,EMIT");

  VCLOCK_INIT(&clk, 0UL, 0UL);
  VCLOCK_ADVANCE_MS(&clk, 1250UL);
  VCLOCK_NOW_MS(&clk, &elapsed_ms);
  ASSERT_EQ_ULONG(1250UL, elapsed_ms);

  ASSERT_NO_LEAKS();
  PASS();
}

/**
 * @brief Executes the context_suite test suite.
 */
SUITE(context_suite) {
  RUN_TEST(test_cdd_context_lifecycle_and_vtables);
  RUN_TEST(test_cdd_context_greatest_oom_and_mocks);
  RUN_OOM_TEST(test_sweep_arazzo_json_oom_target, NULL, 1);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CONTEXT_H */
