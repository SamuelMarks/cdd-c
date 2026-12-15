/**
 * @file client_gen_mocks.c
 * @brief Test and mock generation for OpenAPI client generator.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "routes/emit/client_gen_internal.h"
#include "c_cdd/log.h"
#include "c_cdd/safe_crt.h"
#include "functions/parse/fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Emit test_sdk.c mocks for testing client.
 *
 * @param[in] dir_name Output directory path.
 * @param[in] spec Parsed OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t client_gen_emit_mocks(const char *dir_name,
                                    const struct OpenAPI_Spec *spec) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  size_t i, j;
  FILE *tfp = NULL;
  char tdir[512], tfile[640];
  CDD_SNPRINTF(tdir, sizeof(tdir), "%s/src/test", dir_name);
  rc = makedirs(tdir);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  CDD_SNPRINTF(tfile, sizeof(tfile), "%s/test_sdk.c", tdir);
  rc = cdd_vfs_fopen(tfile, "w", &tfp);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  {
    int p_rc = 0;
    p_rc |= (int)fprintf(
        tfp, "#include <stdio.h>\n#include <stdlib.h>\n#include "
             "<string.h>\n#include <c_abstract_http/http_types.h>\n#include "
             "\"generated_client_models.h\"\n#if defined(_MSC_VER)\n#define "
             "CDD_SNPRINTF _snprintf\n#else\n#define CDD_SNPRINTF "
             "snprintf\n#endif\n");
    p_rc |= (int)fprintf(
        tfp, "#if defined(__APPLE__)\n#include "
             "<c_abstract_http/http_apple.h>\n#define "
             "C_ABSTRACT_HTTP_INIT http_apple_context_init\n#define "
             "C_ABSTRACT_HTTP_SEND http_apple_send\n#define "
             "C_ABSTRACT_HTTP_FREE http_apple_context_free\n#else\n#include "
             "<c_abstract_http/http_curl.h>\n#define "
             "C_ABSTRACT_HTTP_INIT http_curl_context_init\n#define "
             "C_ABSTRACT_HTTP_SEND http_curl_send\n#define "
             "C_ABSTRACT_HTTP_FREE http_curl_context_free\n#endif\n");
    p_rc |= (int)fprintf(
        tfp, "int main(void) {\n  int failures = 0;\n  struct HttpClient "
             "client;\n  memset(&client, 0, sizeof(client));\n  "
             "if (http_client_init(&client) != 0) failures++;\n  "
             "if (C_ABSTRACT_HTTP_INIT(&client.transport) != 0) failures++;\n  "
             "client.send = "
             "C_ABSTRACT_HTTP_SEND;\n");

    for (i = 0; i < spec->n_paths; ++i) {
      for (j = 0; j < spec->paths[i].n_operations; ++j) {
        const struct OpenAPI_Operation *op = &spec->paths[i].operations[j];
        const char *method = "";
        const char *parsed_base_path = "";
        char formatted_path[512];
        const char *in;
        char *out;
        int first_query;
        size_t p, r;
        if (op->verb == OA_VERB_GET)
          method = "GET";
        else if (op->verb == OA_VERB_POST)
          method = "POST";
        else if (op->verb == OA_VERB_PUT)
          method = "PUT";
        else if (op->verb == OA_VERB_DELETE)
          method = "DELETE";
        else
          method = "GET";

        p_rc |= (int)fprintf(
            tfp, "  {\n    struct HttpRequest req;\n    struct HttpHeader "
                 "*hdrs = NULL;\n"
                 "    const char *base_url = NULL;\n    char url_buf[1024];\n"
                 "    struct HttpResponse *res = NULL;\n"
                 "    int allowed = 0;\n    "
                 "if (http_request_init(&req) != 0) failures++;\n");
        p_rc |= (int)fprintf(tfp, "    req.method = HTTP_%s;\n", method);
        if (op->verb == OA_VERB_POST || op->verb == OA_VERB_PUT ||
            op->verb == OA_VERB_PATCH) {
          const char *body_str =
              op->req_body.is_array
                  ? "[]"
                  : "{\\\"name\\\":\\\"doggie\\\",\\\"photoUrls\\\":["
                    "\\\"http://"
                    "a.com\\\"],\\\"id\\\":1,\\\"petId\\\":1,"
                    "\\\"quantity\\\":1,\\\"username\\\":\\\"testuser\\\","
                    "\\\"password\\\":\\\"123\\\",\\\"status\\\":"
                    "\\\"available\\\"}";
          p_rc |= (int)fprintf(
              tfp,
              "    req.body = (uint8_t*)\"%s\";\n    req.body_len = "
              "strlen(\"%s\");\n",
              body_str, body_str);
          p_rc |= (int)fprintf(tfp,
                               "    hdrs = malloc(sizeof(struct "
                               "HttpHeader) * 4);\n"
                               "    hdrs[0].key = \"Content-Type\";\n"
                               "    hdrs[0].value = \"%s\";\n"
                               "    hdrs[1].key = \"api_key\";\n"
                               "    hdrs[1].value = \"special-key\";\n"
                               "    hdrs[2].key = \"Authorization\";\n"
                               "    hdrs[2].value = \"Bearer special-key\";\n"
                               "    hdrs[3].key = \"Accept\";\n"
                               "    hdrs[3].value = \"application/json\";\n"
                               "    req.headers.headers = hdrs;\n"
                               "    req.headers.count = 4;\n",
                               op->n_req_body_media_types > 0
                                   ? op->req_body_media_types[0].name
                                   : "application/json");
        } else {
          p_rc |= (int)fprintf(
              tfp, "    hdrs = malloc(sizeof(struct "
                   "HttpHeader) * 3);\n    hdrs[0].key = \"api_key\";\n    "
                   "hdrs[0].value = \"special-key\";\n    hdrs[1].key = "
                   "\"Authorization\";\n"
                   "    hdrs[1].value = \"Bearer special-key\";\n"
                   "    hdrs[2].key = \"Accept\";\n"
                   "    hdrs[2].value = \"application/json\";\n"
                   "    req.headers.headers = hdrs;\n    req.headers.count = "
                   "3;\n");
        }

        in = spec->paths[i].route;
        out = formatted_path;
        while (*in) {
          if (*in == '{') {
            *out++ = '1';
            in = strchr(in, '}') + 1;
          } else {
            *out++ = *in++;
          }
        }
        *out = '\0';
        first_query = 1;
        for (p = 0; p < op->n_parameters; p++) {
          if (op->parameters[p].in == OA_PARAM_IN_QUERY ||
              op->parameters[p].in == OA_PARAM_IN_QUERYSTRING) {
            if (first_query) {
              CDD_STRNCAT(formatted_path, sizeof(formatted_path), "?",
                          sizeof(formatted_path) - strlen(formatted_path) - 1);
              first_query = 0;
            } else {
              CDD_STRNCAT(formatted_path, sizeof(formatted_path), "&",
                          sizeof(formatted_path) - strlen(formatted_path) - 1);
            }
            CDD_STRNCAT(formatted_path, sizeof(formatted_path),
                        op->parameters[p].name,
                        sizeof(formatted_path) - strlen(formatted_path) - 1);
            CDD_STRNCAT(formatted_path, sizeof(formatted_path), "=1",
                        sizeof(formatted_path) - strlen(formatted_path) - 1);
          }
        }
        parsed_base_path = "";
        if (spec->n_servers > 0 && spec->servers[0].url) {
          const char *ptr = strstr(spec->servers[0].url, "://");
          if (ptr) {
            ptr = strchr(ptr + 3, '/');
            if (ptr)
              parsed_base_path = ptr;
          } else {
            parsed_base_path = spec->servers[0].url;
          }
        } else if (spec->basePath) {
          parsed_base_path = spec->basePath;
        }
        if (strcmp(parsed_base_path, "/") == 0)
          parsed_base_path = "";

        p_rc |= (int)fprintf(tfp, "    base_url = getenv(\"BASE_URL\");\n");
        p_rc |= (int)fprintf(tfp, "    if (!base_url) {\n");
        p_rc |= (int)fprintf(tfp,
                             "        CDD_SNPRINTF(url_buf, sizeof(url_buf), "
                             "\"http://localhost:8080/v2%%s\", \"%s\");\n",
                             formatted_path);
        p_rc |= (int)fprintf(tfp, "    } else {\n");
        p_rc |= (int)fprintf(
            tfp,
            "        CDD_SNPRINTF(url_buf, sizeof(url_buf), \"%%s%%s%%s\", "
            "base_url, \"%s\", \"%s\");\n",
            parsed_base_path, formatted_path);
        p_rc |= (int)fprintf(tfp, "    }\n");
        p_rc |= (int)fprintf(tfp, "    req.url = url_buf;\n");
        p_rc |= (int)fprintf(
            tfp,
            "    if (client.send(client.transport, &req, &res) != 0) {}\n");

        p_rc |= (int)fprintf(tfp, "    if (res && res->status_code >= 200 && "
                                  "res->status_code < 300) allowed = 1;\n");
        for (r = 0; r < op->n_responses; ++r) {
          if (op->responses[r].code &&
              strcmp(op->responses[r].code, "default") != 0) {
            p_rc |= (int)fprintf(
                tfp, "    if (res && res->status_code == %d) allowed = 1;\n",
                atoi(op->responses[r].code));
          }
        }
        p_rc |= (int)fprintf(
            tfp, "    if (!res || res->status_code >= 400) allowed = 0;\n");
        p_rc |= (int)fprintf(tfp, "    if (allowed) {\n");

        if (op->n_responses > 0 && op->responses[0].schema.ref_name &&
            !op->responses[0].schema.is_array) {
          p_rc |= (int)fprintf(tfp, "        struct %s *out = NULL;\n",
                               op->responses[0].schema.ref_name);
          p_rc |= (int)fprintf(
              tfp, "        if (res->body && res->status_code >= 200 && "
                   "res->status_code < 300) {\n");
          p_rc |= (int)fprintf(
              tfp, "            char *body_str = malloc(res->body_len + 1);\n"
                   "            int rc;\n");
          p_rc |= (int)fprintf(
              tfp, "            memcpy(body_str, res->body, res->body_len);\n");
          p_rc |= (int)fprintf(
              tfp, "            body_str[res->body_len] = '\\0';\n");
          p_rc |= (int)fprintf(tfp,
                               "            rc = %s_from_json(body_str, "
                               "&out);\n",
                               op->responses[0].schema.ref_name);
          p_rc |= (int)fprintf(tfp, "            if (rc != CDD_C_SUCCESS) { "
                                    "fprintf(stderr, \"Parse "
                                    "failed\\n\"); failures++; }\n");
          p_rc |= (int)fprintf(tfp,
                               "            if (out) { %s_cleanup(out); out = "
                               "NULL; }\n",
                               op->responses[0].schema.ref_name);
          p_rc |= (int)fprintf(tfp, "            free(body_str);\n");
          p_rc |= (int)fprintf(tfp, "        }\n");
        }
        p_rc |= (int)fprintf(
            tfp, "    } else { fprintf(stderr, \"Status %%d on %%s\\n\", res ? "
                 "res->status_code : 0, req.url); failures++; }\n");
        p_rc |= (int)fprintf(
            tfp, "    if (res) { if (http_response_free(res) != 0) {} "
                 "free(res); res = NULL; }\n");
        p_rc |= (int)fprintf(tfp, "    req.headers.headers = NULL;\n"
                                  "    req.headers.count = 0;\n"
                                  "    req.body = NULL;\n"
                                  "    req.url = NULL;\n"
                                  "    if (http_request_free(&req) != 0) {}\n"
                                  "    free(hdrs);\n");
        p_rc |= (int)fprintf(tfp, "  }\n");
      }
    }

    p_rc |= (int)fprintf(
        tfp, "  if (C_ABSTRACT_HTTP_FREE(client.transport) != 0) {}\n"
             "  if (http_client_free(&client) != 0) {}\n"
             "  return failures > 0 ? 1 : 0;\n}\n");
    fclose(tfp);
    if (p_rc < 0) {
      return CDD_C_ERROR_IO;
    }
  }

  return CDD_C_SUCCESS;
}
