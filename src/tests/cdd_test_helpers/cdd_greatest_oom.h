/**
 * @file cdd_greatest_oom.h
 * @brief Reusable C89 bridges connecting `cdd_context_t` and JSON DOM
 * allocators to `greatest.h` OOM tracking, LIFO `DEFER`,
 * `greatest_mock_stream`, and `greatest_spy`.
 */

#ifndef C_CDD_TESTS_CDD_GREATEST_OOM_H
/** @brief Header guard for cdd_greatest_oom.h. */
#define C_CDD_TESTS_CDD_GREATEST_OOM_H

/* clang-format off */
#include <string.h>
#include <greatest.h>
#include "c_cdd/context.h"
#include "cdd_c_error.h"
#ifdef CDD_GREATEST_OOM_WITH_JSON
#include "c_cdd/json_dom.h"
#endif
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Maps a `cdd_c_error_t` status code to `greatest_err_t` for
 * `greatest_run_oom_sweep` / `ASSERT_OOM_SWEEP` / `RUN_OOM_TEST` callbacks.
 *
 * @param[in] rc Library error code returned by the operation under test.
 * @return `GREATEST_ERR_SUCCESS` for `CDD_C_SUCCESS`,
 * `GREATEST_ERR_OUT_OF_MEMORY` for `CDD_C_ERROR_MEMORY`, or
 * `GREATEST_ERR_FAILURE` for any unexpected error code.
 */
NO_DISCARD static greatest_err_t cdd_to_greatest_oom_err(cdd_c_error_t rc) {
  if (rc == CDD_C_SUCCESS) {
    return GREATEST_ERR_SUCCESS;
  }
  if (rc == CDD_C_ERROR_MEMORY) {
    return GREATEST_ERR_OUT_OF_MEMORY;
  }
  return GREATEST_ERR_FAILURE;
}

/**
 * @brief `cdd_allocator_vtable_t.malloc_fn` adapter backed by
 * `greatest_oom_get_allocator`.
 *
 * @param[in] size Number of bytes requested.
 * @param[out] out_ptr Output pointer receiving allocated block.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` if
 * `out_ptr` is `NULL`, or `CDD_C_ERROR_MEMORY` on injected/OS OOM.
 */
NO_DISCARD static cdd_c_error_t cdd_greatest_oom_malloc(size_t size,
                                                        void **out_ptr) {
  greatest_allocator_t al;
  greatest_err_t rc = GREATEST_ERR_SUCCESS;

  if (out_ptr == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_ptr = NULL;
  rc = greatest_oom_get_allocator(&al);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  rc = al.alloc_fn(size, al.udata, out_ptr);
  return rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief `cdd_allocator_vtable_t.calloc_fn` adapter backed by
 * `greatest_oom_get_allocator`.
 *
 * @param[in] count Element count.
 * @param[in] size Byte size of each element.
 * @param[out] out_ptr Output pointer receiving zero-initialized block.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` if
 * `out_ptr` is `NULL`, or `CDD_C_ERROR_MEMORY` on injected/OS OOM.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_oom_calloc(size_t count, size_t size, void **out_ptr) {
  greatest_allocator_t al;
  greatest_err_t rc = GREATEST_ERR_SUCCESS;

  if (out_ptr == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_ptr = NULL;
  rc = greatest_oom_get_allocator(&al);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  rc = al.calloc_fn(count, size, al.udata, out_ptr);
  return rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief `cdd_allocator_vtable_t.realloc_fn` adapter backed by
 * `greatest_oom_get_allocator`.
 *
 * @param[in,out] ptr Existing tracked block pointer (or `NULL`).
 * @param[in] new_size New byte size requested.
 * @param[out] out_ptr Output pointer receiving resized block.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` if
 * `out_ptr` is `NULL`, or `CDD_C_ERROR_MEMORY` on injected/OS OOM.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_oom_realloc(void *ptr, size_t new_size, void **out_ptr) {
  greatest_allocator_t al;
  greatest_err_t rc = GREATEST_ERR_SUCCESS;

  if (out_ptr == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_ptr = NULL;
  rc = greatest_oom_get_allocator(&al);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  rc = al.realloc_fn(ptr, new_size, al.udata, out_ptr);
  return rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief `cdd_allocator_vtable_t.strdup_fn` adapter backed by
 * `greatest_oom_get_allocator` and `GREATEST_MEMCPY`.
 *
 * @param[in] str Null-terminated input string.
 * @param[out] out_str Output pointer receiving duplicated string.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` on `NULL`
 * inputs, or `CDD_C_ERROR_MEMORY` on injected/OS OOM.
 */
NO_DISCARD static cdd_c_error_t cdd_greatest_oom_strdup(const char *str,
                                                        char **out_str) {
  greatest_allocator_t al;
  void *raw = NULL;
  size_t len = 0U;
  greatest_err_t rc = GREATEST_ERR_SUCCESS;

  if (str == NULL || out_str == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_str = NULL;
  rc = greatest_oom_get_allocator(&al);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  len = strlen(str) + 1U;
  rc = al.alloc_fn(len, al.udata, &raw);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  rc = GREATEST_MEMCPY(raw, len, str, len);
  if (rc != GREATEST_ERR_SUCCESS) {
    greatest_err_t free_rc = al.free_fn(raw, al.udata);
    return free_rc != GREATEST_ERR_SUCCESS ? CDD_C_ERROR_MEMORY
                                           : CDD_C_ERROR_MEMORY;
  }
  *out_str = (char *)raw;
  return CDD_C_SUCCESS;
}

/**
 * @brief `cdd_allocator_vtable_t.free_fn` adapter backed by
 * `greatest_oom_get_allocator` (records double/invalid frees automatically).
 *
 * @param[in,out] ptr Pointer to free (or `NULL`).
 * @return `CDD_C_SUCCESS` on clean release, or `CDD_C_ERROR_MEMORY` on
 * double/untracked free.
 */
NO_DISCARD static cdd_c_error_t cdd_greatest_oom_free(void *ptr) {
  greatest_allocator_t al;
  greatest_err_t rc = greatest_oom_get_allocator(&al);
  if (rc != GREATEST_ERR_SUCCESS) {
    return CDD_C_ERROR_MEMORY;
  }
  rc = al.free_fn(ptr, al.udata);
  return rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/**
 * @brief Initializes `ctx` with the `greatest.h` OOM-tracked allocator vtable
 * and installs it as the active global `cdd_context_t`.
 *
 * @param[out] ctx Context instance whose lifetime spans the active test/sweep.
 * @return `GREATEST_ERR_SUCCESS` on success, or `GREATEST_ERR_NULL_ARG` if
 * `ctx` is `NULL`.
 */
NO_DISCARD static greatest_err_t
cdd_greatest_oom_bind_context(cdd_context_t *ctx) {
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (ctx == NULL) {
    return GREATEST_ERR_NULL_ARG;
  }
  rc = cdd_context_init_default(ctx);
  if (rc != CDD_C_SUCCESS) {
    return GREATEST_ERR_FAILURE;
  }
  ctx->allocator.malloc_fn = cdd_greatest_oom_malloc;
  ctx->allocator.calloc_fn = cdd_greatest_oom_calloc;
  ctx->allocator.realloc_fn = cdd_greatest_oom_realloc;
  ctx->allocator.strdup_fn = cdd_greatest_oom_strdup;
  ctx->allocator.free_fn = cdd_greatest_oom_free;
  rc = cdd_context_set_global(ctx);
  return rc == CDD_C_SUCCESS ? GREATEST_ERR_SUCCESS : GREATEST_ERR_FAILURE;
}

/**
 * @brief One-line `TRY`-wrapped helper installing `ctx` with the `greatest.h`
 * OOM-tracked allocator inside a `TEST`.
 *
 * @param[out] CTX_PTR Pointer to `cdd_context_t` instance.
 */
#define CDD_GREATEST_OOM_BIND_CONTEXT(CTX_PTR)                                 \
  TRY(cdd_greatest_oom_bind_context(CTX_PTR))

/**
 * @brief LIFO `DEFER`-compatible cleanup callback restoring the default global
 * `cdd_context_t` (and default JSON DOM allocator when enabled).
 *
 * @param[in,out] udata Optional `cdd_context_t *` closure whose `user_data`
 * slot is cleared before unbinding.
 * @return `GREATEST_ERR_SUCCESS` on clean restoration, or
 * `GREATEST_ERR_FAILURE`.
 */
NO_DISCARD static greatest_err_t cdd_greatest_oom_unbind_defer(void *udata) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
#ifdef CDD_GREATEST_OOM_WITH_JSON
  cdd_c_error_t json_rc = cdd_json_set_allocation_functions(NULL, NULL);
  if (json_rc != CDD_C_SUCCESS) {
    return GREATEST_ERR_FAILURE;
  }
#endif
  if (udata != NULL) {
    ((cdd_context_t *)udata)->user_data = NULL;
  }
  rc = cdd_context_set_global(NULL);
  return rc == CDD_C_SUCCESS ? GREATEST_ERR_SUCCESS : GREATEST_ERR_FAILURE;
}

#ifdef CDD_GREATEST_OOM_WITH_JSON
/**
 * @brief Macro-hooked `malloc` bridge routing `cdd_json_*` / Parson allocations
 * into `TRACK_ALLOC`.
 *
 * @param[in] sz Number of bytes requested.
 * @return Allocated pointer on success, or `NULL` on injected/OS OOM.
 */
static void *cdd_greatest_bridge_malloc(size_t sz) {
  void *p = NULL;
  greatest_err_t rc = TRACK_ALLOC(sz, &p);
  return rc == GREATEST_ERR_SUCCESS ? p : NULL;
}

/**
 * @brief Macro-hooked `free` bridge routing `cdd_json_*` / Parson deallocations
 * into `TRACK_FREE` (recording invalid/double frees into `greatest_info.oom`).
 *
 * @param[in,out] p Pointer to release.
 */
static void cdd_greatest_bridge_free(void *p) {
  greatest_err_t rc = TRACK_FREE(p);
  if (rc != GREATEST_ERR_SUCCESS) {
    return;
  }
}

/**
 * @brief Binds both `cdd_context_t` and `cdd_json_set_allocation_functions` to
 * the `greatest.h` OOM tracker for unified full-stack OOM sweeps.
 *
 * @param[out] ctx Context instance whose lifetime spans the active test/sweep.
 * @return `GREATEST_ERR_SUCCESS` on success, or error code on failure.
 */
NO_DISCARD static greatest_err_t
cdd_greatest_oom_bind_full(cdd_context_t *ctx) {
  greatest_err_t rc = cdd_greatest_oom_bind_context(ctx);
  cdd_c_error_t json_rc = CDD_C_SUCCESS;
  if (rc != GREATEST_ERR_SUCCESS) {
    return rc;
  }
  json_rc = cdd_json_set_allocation_functions(cdd_greatest_bridge_malloc,
                                              cdd_greatest_bridge_free);
  if (json_rc != CDD_C_SUCCESS) {
    greatest_err_t unbind_rc = cdd_greatest_oom_unbind_defer(NULL);
    return unbind_rc != GREATEST_ERR_SUCCESS ? unbind_rc : GREATEST_ERR_FAILURE;
  }
  return GREATEST_ERR_SUCCESS;
}

/**
 * @brief One-line `TRY`-wrapped helper installing both `cdd_context_t` and
 * Parson JSON DOM `greatest.h` OOM hooks inside a `TEST`.
 *
 * @param[out] CTX_PTR Pointer to `cdd_context_t` instance.
 */
#define CDD_GREATEST_OOM_BIND_FULL(CTX_PTR)                                    \
  TRY(cdd_greatest_oom_bind_full(CTX_PTR))
#endif /* CDD_GREATEST_OOM_WITH_JSON */

#ifdef CDD_GREATEST_OOM_WITH_MOCK_SOCKET
/**
 * @brief Mock socket & spy context attached to `cdd_context_t.user_data` for
 * deterministic wire-protocol and partial-I/O testing.
 */
typedef struct cdd_greatest_mock_socket_env {
  /** @brief Chunked and fault-injecting in-memory byte stream. */
  greatest_mock_stream_t *stream;
  /** @brief Zero-allocation call-sequence spy recorder. */
  greatest_spy_t *spy;
  /** @brief Synthetic socket file descriptor returned by `socket_fn`. */
  int next_fd;
  /** @brief Explicit alignment padding. */
  int pad_0;
} cdd_greatest_mock_socket_env_t;

/**
 * @brief Resolves the active `cdd_greatest_mock_socket_env_t` from global
 * `cdd_context_t.user_data`.
 *
 * @param[out] out_env Output pointer receiving active mock socket environment.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_INVALID_ARGUMENT`.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_get_mock_socket_env(cdd_greatest_mock_socket_env_t **out_env) {
  const cdd_context_t *active = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (out_env == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_env = NULL;
  rc = cdd_context_get_global(&active);
  if (rc != CDD_C_SUCCESS || active == NULL || active->user_data == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_env = (cdd_greatest_mock_socket_env_t *)active->user_data;
  return CDD_C_SUCCESS;
}

/**
 * @brief Mock `socket_fn` recording `"SOCKET"` into `greatest_spy_t`.
 *
 * @param[in] domain Address family.
 * @param[in] type Socket type.
 * @param[in] protocol Protocol number.
 * @param[out] out_fd Output synthetic descriptor.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_mock_socket_open(int domain, int type, int protocol, int *out_fd) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (out_fd == NULL || domain < 0 || type < 0 || protocol < 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "SOCKET");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  *out_fd = ++env->next_fd;
  return CDD_C_SUCCESS;
}

/**
 * @brief Mock `bind_fn` recording `"BIND"` into `greatest_spy_t`.
 *
 * @param[in] fd Synthetic socket descriptor.
 * @param[in] host Bind address string.
 * @param[in] port Bind TCP port.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_mock_socket_bind(int fd, const char *host, int port) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0 || host == NULL || port < 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "BIND");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Mock `listen_fn` recording `"LISTEN"` into `greatest_spy_t`.
 *
 * @param[in] fd Synthetic socket descriptor.
 * @param[in] backlog Pending connections backlog.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD static cdd_c_error_t cdd_greatest_mock_socket_listen(int fd,
                                                                int backlog) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0 || backlog < 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "LISTEN");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Mock `accept_fn` recording `"ACCEPT"` into `greatest_spy_t`.
 *
 * @param[in] fd Listening synthetic socket descriptor.
 * @param[out] out_client_fd Accepted client synthetic descriptor.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_mock_socket_accept(int fd, int *out_client_fd) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0 || out_client_fd == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "ACCEPT");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  *out_client_fd = ++env->next_fd;
  return CDD_C_SUCCESS;
}

/**
 * @brief Mock `recv_fn` backed by `greatest_mock_stream_read` (supporting
 * chunked partial reads and deterministic `EIO` fault injection).
 *
 * @param[in] fd Connected synthetic socket descriptor.
 * @param[out] buf Destination buffer.
 * @param[in] len Buffer capacity in bytes.
 * @param[out] out_received Number of bytes read in this chunk.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_IO` on injected fault.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_mock_socket_recv(int fd, void *buf, size_t len,
                              size_t *out_received) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  greatest_err_t m_rc = GREATEST_ERR_SUCCESS;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0 || buf == NULL || out_received == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS || env->stream == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "RECV");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  m_rc = greatest_mock_stream_read(env->stream, buf, len, out_received);
  return m_rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_IO;
}

/**
 * @brief Mock `send_fn` backed by `greatest_mock_stream_write` (supporting
 * chunked partial writes and deterministic `EIO` fault injection).
 *
 * @param[in] fd Connected synthetic socket descriptor.
 * @param[in] buf Source buffer.
 * @param[in] len Byte count requested to send.
 * @param[out] out_sent Number of bytes written in this chunk.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_IO` on injected fault.
 */
NO_DISCARD static cdd_c_error_t
cdd_greatest_mock_socket_send(int fd, const void *buf, size_t len,
                              size_t *out_sent) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  greatest_err_t m_rc = GREATEST_ERR_SUCCESS;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0 || buf == NULL || out_sent == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS || env->stream == NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "SEND");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  m_rc = greatest_mock_stream_write(env->stream, buf, len, out_sent);
  return m_rc == GREATEST_ERR_SUCCESS ? CDD_C_SUCCESS : CDD_C_ERROR_IO;
}

/**
 * @brief Mock `close_fn` recording `"CLOSE"` into `greatest_spy_t`.
 *
 * @param[in] fd Synthetic socket descriptor to close.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
NO_DISCARD static cdd_c_error_t cdd_greatest_mock_socket_close(int fd) {
  cdd_greatest_mock_socket_env_t *env = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (fd <= 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_greatest_get_mock_socket_env(&env);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (env->spy != NULL) {
    greatest_err_t s_rc = greatest_spy_record(env->spy, "CLOSE");
    if (s_rc != GREATEST_ERR_SUCCESS) {
      return CDD_C_ERROR_IO;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wires `ctx->socket_vt` and `ctx->user_data` to a
 * `greatest_mock_stream_t` and `greatest_spy_t`.
 *
 * @param[in,out] ctx Initialized `cdd_context_t` to populate.
 * @param[in,out] env Mock socket environment whose lifetime spans the test.
 * @param[in,out] stream Initialized `greatest_mock_stream_t`.
 * @param[in,out] spy Optional initialized `greatest_spy_t` (may be `NULL`).
 * @return `GREATEST_ERR_SUCCESS` on success, or `GREATEST_ERR_NULL_ARG`.
 */
NO_DISCARD static greatest_err_t cdd_greatest_bind_mock_socket(
    cdd_context_t *ctx, cdd_greatest_mock_socket_env_t *env,
    greatest_mock_stream_t *stream, greatest_spy_t *spy) {
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (ctx == NULL || env == NULL || stream == NULL) {
    return GREATEST_ERR_NULL_ARG;
  }
  env->stream = stream;
  env->spy = spy;
  env->next_fd = 100;
  env->pad_0 = 0;
  ctx->user_data = env;
  ctx->socket_vt.socket_fn = cdd_greatest_mock_socket_open;
  ctx->socket_vt.bind_fn = cdd_greatest_mock_socket_bind;
  ctx->socket_vt.listen_fn = cdd_greatest_mock_socket_listen;
  ctx->socket_vt.accept_fn = cdd_greatest_mock_socket_accept;
  ctx->socket_vt.recv_fn = cdd_greatest_mock_socket_recv;
  ctx->socket_vt.send_fn = cdd_greatest_mock_socket_send;
  ctx->socket_vt.close_fn = cdd_greatest_mock_socket_close;
  rc = cdd_context_set_global(ctx);
  return rc == CDD_C_SUCCESS ? GREATEST_ERR_SUCCESS : GREATEST_ERR_FAILURE;
}

/**
 * @brief One-line `TRY`-wrapped helper wiring `ctx->socket_vt` to a
 * `greatest_mock_stream_t` and `greatest_spy_t` inside a `TEST`.
 *
 * @param[in,out] CTX_PTR Pointer to initialized `cdd_context_t`.
 * @param[in,out] ENV_PTR Pointer to `cdd_greatest_mock_socket_env_t`.
 * @param[in,out] STREAM_PTR Pointer to initialized `greatest_mock_stream_t`.
 * @param[in,out] SPY_PTR Optional pointer to initialized `greatest_spy_t`.
 */
#define CDD_GREATEST_BIND_MOCK_SOCKET(CTX_PTR, ENV_PTR, STREAM_PTR, SPY_PTR)   \
  TRY(cdd_greatest_bind_mock_socket((CTX_PTR), (ENV_PTR), (STREAM_PTR),        \
                                    (SPY_PTR)))
#endif /* CDD_GREATEST_OOM_WITH_MOCK_SOCKET */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* !C_CDD_TESTS_CDD_GREATEST_OOM_H */
