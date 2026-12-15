/**
 * @file json.c
 * @brief Implementation of JSON generation logic.
 *
 * Emits C code.
 * - Serialization: Manual string concatenation (using `jasprintf`).
 * - Deserialization: Uses `c_cdd/json_dom.h` API (`cdd_json_object_get_...`).
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "c_cdd_stdbool.h"
#include "classes/emit/json.h"
#include "classes/emit/struct.h" /* for get_type_from_ref */
#include "classes/parse/cdd_serde.h"
#include "functions/parse/str.h" /* for string helpers */
#include "win_compat_sym.h"
#include "c_cdd/code_writer.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <stdarg.h>
/* clang-format on */

/* Terser error checking */
/** @brief CHECK_IO macro */
#define CHECK_IO(x)                                                            \
  for (; (x) < 0;)                                                             \
  return CDD_C_ERROR_IO

cdd_c_error_t cdd_json_escape_str(const char *s, char **out) {
  size_t i;
  size_t len = 0;
  size_t pos = 0;
  char *res = NULL;
  if (!s || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; s[i] != '\0'; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '\"' || c == '\\' || c == '\b' || c == '\f' || c == '\n' ||
        c == '\r' || c == '\t')
      len += 2;
    else if (c < 0x20)
      len += 6;
    else
      len += 1;
  }
  res = (char *)C_CDD_MALLOC(len + 1);
  if (!res)
    return CDD_C_ERROR_MEMORY;
  for (i = 0; s[i] != '\0'; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '\"') {
      res[pos++] = '\\';
      res[pos++] = '\"';
    } else if (c == '\\') {
      res[pos++] = '\\';
      res[pos++] = '\\';
    } else if (c == '\b') {
      res[pos++] = '\\';
      res[pos++] = 'b';
    } else if (c == '\f') {
      res[pos++] = '\\';
      res[pos++] = 'f';
    } else if (c == '\n') {
      res[pos++] = '\\';
      res[pos++] = 'n';
    } else if (c == '\r') {
      res[pos++] = '\\';
      res[pos++] = 'r';
    } else if (c == '\t') {
      res[pos++] = '\\';
      res[pos++] = 't';
    } else if (c < 0x20) {
      static const char hex[] = "0123456789abcdef";
      res[pos++] = '\\';
      res[pos++] = 'u';
      res[pos++] = '0';
      res[pos++] = '0';
      res[pos++] = hex[(c >> 4) & 0x0F];
      res[pos++] = hex[c & 0x0F];
    } else {
      res[pos++] = (char)c;
    }
  }
  res[pos] = '\0';
  *out = res;
  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct to json func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_to_json_func(FILE *fp, const char *struct_name,
                          const struct StructFields *sf,
                          const struct CodegenJsonConfig *config) {
  size_t i;
  int iter_needed = 0;
  int need_comma_needed = 0;
  int scan_emitted = 0;
  int scan_guaranteed = 0;
  int emitted_any = 0;
  int guaranteed_emitted = 0;

  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  /* Pre-scan to determine variable needs */
  for (i = 0; i < sf->size; ++i) {
    int is_cond;
    if (sf->fields[i].write_only || sf->fields[i].serde_skip ||
        sf->fields[i].serde_skip_serializing)
      continue;
    is_cond = (sf->fields[i].serde_skip_if_kind != CDD_SERDE_SKIP_IF_NONE) ||
              (sf->fields[i].serde_flatten &&
               strcmp(sf->fields[i].type, "object") == 0);
    if (scan_emitted && !scan_guaranteed)
      need_comma_needed = 1;
    scan_emitted = 1;
    if (!is_cond)
      scan_guaranteed = 1;
    if (strcmp(sf->fields[i].type, "array") == 0)
      iter_needed = 1;
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "%s%s%s%scdd_c_error_t %s_to_json(const struct %s *obj, "
      "char **const json) {\n",
      "#ifndef CDD_JSON_ESCAPE_STR_DEFINED\n"
      "#define CDD_JSON_ESCAPE_STR_DEFINED\n"
      "static cdd_c_error_t _cdd_json_escape_str(const char *s, char **out) {\n"
      "  size_t i, len = 0, pos = 0;\n"
      "  char *res = NULL;\n"
      "  static const char hex[] = \"0123456789abcdef\";\n"
      "  if (!s || !out) return CDD_C_ERROR_INVALID_ARGUMENT;\n",
      "  for (i = 0; s[i] != '\\0'; ++i) {\n"
      "    unsigned char c = (unsigned char)s[i];\n"
      "    if (c == '\\\"' || c == '\\\\' || c == '\\b' || c == '\\f' || "
      "c == '\\n' || c == '\\r' || c == '\\t') len += 2;\n"
      "    else if (c < 0x20) len += 6;\n"
      "    else len += 1;\n"
      "  }\n"
      "  res = (char *)malloc(len + 1);\n"
      "  if (!res) return CDD_C_ERROR_MEMORY;\n",
      "  for (i = 0; s[i] != '\\0'; ++i) {\n"
      "    unsigned char c = (unsigned char)s[i];\n"
      "    if (c == '\\\"') { res[pos++] = '\\\\'; res[pos++] = '\\\"'; }\n"
      "    else if (c == '\\\\') { res[pos++] = '\\\\'; res[pos++] = '\\\\'; "
      "}\n"
      "    else if (c == '\\b') { res[pos++] = '\\\\'; res[pos++] = 'b'; }\n"
      "    else if (c == '\\f') { res[pos++] = '\\\\'; res[pos++] = 'f'; }\n",
      "    else if (c == '\\n') { res[pos++] = '\\\\'; res[pos++] = 'n'; }\n"
      "    else if (c == '\\r') { res[pos++] = '\\\\'; res[pos++] = 'r'; }\n"
      "    else if (c == '\\t') { res[pos++] = '\\\\'; res[pos++] = 't'; }\n"
      "    else if (c < 0x20) {\n"
      "      res[pos++] = '\\\\'; res[pos++] = 'u'; res[pos++] = '0'; "
      "res[pos++] = '0';\n"
      "      res[pos++] = hex[(c >> 4) & 0x0F]; res[pos++] = hex[c & 0x0F];\n"
      "    } else res[pos++] = (char)c;\n"
      "  }\n"
      "  res[pos] = '\\0';\n"
      "  *out = res;\n"
      "  return CDD_C_SUCCESS;\n"
      "}\n"
      "#endif /* CDD_JSON_ESCAPE_STR_DEFINED */\n\n",
      struct_name, struct_name));

  /* Variables decl */
  CHECK_IO(FPRINTF_HOOK(fp, "  cdd_c_error_t rc = CDD_C_SUCCESS;\n"
                            "  int jrc;\n"));
  if (need_comma_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  int need_comma = 0;\n"));
  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  size_t i;\n"));

  /* Initial Safety Checks */
  CHECK_IO(FPRINTF_HOOK(fp, "  if (obj == NULL || json == NULL) return "
                            "CDD_C_ERROR_INVALID_ARGUMENT;\n"
                            "  *json = NULL;\n"));
  CHECK_IO(
      FPRINTF_HOOK(fp, "  jrc = c89stringutils_jasprintf(json, \"{\");\n"));
  CHECK_IO(FPRINTF_HOOK(
      fp, "  if (jrc < 0 || *json == NULL) return CDD_C_ERROR_MEMORY;\n\n"));

  for (i = 0; i < sf->size; ++i) {
    const struct StructField *f = &sf->fields[i];
    const char *n = f->name;
    const char *t = f->type;
    const char *r = f->ref;
    char kn[128];
    int has_skip_if = 0;
    cdd_c_error_t rc_name;

    if (f->write_only || f->serde_skip || f->serde_skip_serializing)
      continue;

    rc_name = cdd_serde_resolve_field_names(sf, i, kn, sizeof(kn), NULL, 0);
    if (rc_name != CDD_C_SUCCESS)
      return rc_name;
    {
      char raw_kn[128];
      CDD_STRCPY(raw_kn, sizeof(raw_kn), kn);
      rc_name = cdd_escape_json_c_str(raw_kn, kn, sizeof(kn));
      if (rc_name != CDD_C_SUCCESS)
        return rc_name;
    }

    if (f->serde_skip_if_kind == CDD_SERDE_SKIP_IF_NULL) {
      CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s != NULL) {\n", n));
      has_skip_if = 1;
    } else if (f->serde_skip_if_kind == CDD_SERDE_SKIP_IF_EMPTY) {
      if (strcmp(t, "string") == 0) {
        if (f->fixed_array_len > 0) {
          CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s[0] != '\\0') {\n", n));
        } else {
          CHECK_IO(FPRINTF_HOOK(
              fp, "  if (obj->%s != NULL && obj->%s[0] != '\\0') {\n", n, n));
        }
        has_skip_if = 1;
      } else if (strcmp(t, "array") == 0) {
        if (f->fixed_array_len == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp, "  if (obj->%s != NULL && obj->n_%s > 0) {\n", n, n));
          has_skip_if = 1;
        }
      } else {
        CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s != NULL) {\n", n));
        has_skip_if = 1;
      }
    } else if (f->serde_skip_if_kind == CDD_SERDE_SKIP_IF_ZERO) {
      CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s != 0) {\n", n));
      has_skip_if = 1;
    } else if (f->serde_skip_if_kind == CDD_SERDE_SKIP_IF_FUNC) {
      CHECK_IO(
          FPRINTF_HOOK(fp, "  if (!%s(obj->%s)) {\n", f->serde_skip_if_fn, n));
      has_skip_if = 1;
    }

    if (f->serde_flatten && strcmp(t, "object") == 0) {
      const char *tn = NULL;
      cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
      if (rc_ref != CDD_C_SUCCESS)
        return rc_ref;
      CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s) {\n", n));
      CHECK_IO(FPRINTF_HOOK(fp, "    char *s = NULL;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    size_t slen;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    rc = %s_to_json(obj->%s, &s);\n", tn, n));
      CHECK_IO(FPRINTF_HOOK(fp, "    if (rc) { free(s); goto cleanup; }\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    slen = s ? strlen(s) : 0;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    if (slen > 2 && s[0] == '{' && "
                                "s[slen - 1] == '}') {\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "      s[slen - 1] = '\\0';\n"));
      if (guaranteed_emitted) {
        CHECK_IO(FPRINTF_HOOK(
            fp, "      jrc = c89stringutils_jasprintf(json, \",\"); "
                "if (jrc < 0 || *json==NULL) { free(s); rc = "
                "CDD_C_ERROR_MEMORY; goto cleanup; }\n"));
      } else if (emitted_any) {
        CHECK_IO(FPRINTF_HOOK(
            fp, "      if (need_comma) { jrc = c89stringutils_jasprintf(json, "
                "\",\"); if (jrc < 0 || *json==NULL) { free(s); rc = "
                "CDD_C_ERROR_MEMORY; goto cleanup; } }\n"));
      }
      CHECK_IO(FPRINTF_HOOK(
          fp, "      jrc = c89stringutils_jasprintf(json, \"%%s\", s + 1);\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "      if (jrc < 0 || *json == NULL) { "
                                "free(s); rc = CDD_C_ERROR_MEMORY; goto "
                                "cleanup; }\n"));
      if (need_comma_needed && !guaranteed_emitted)
        CHECK_IO(FPRINTF_HOOK(fp, "      need_comma = 1;\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    }\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "    free(s);\n"));
      CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      if (has_skip_if)
        CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      emitted_any = 1;
      continue;
    }

    if (guaranteed_emitted) {
      CHECK_IO(FPRINTF_HOOK(
          fp, "  jrc = c89stringutils_jasprintf(json, \",\"); "
              "if (jrc < 0 || *json==NULL) { rc = CDD_C_ERROR_MEMORY; goto "
              "cleanup; }\n"));
    } else if (emitted_any) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  if (need_comma) { jrc = c89stringutils_jasprintf(json, \",\"); "
          "if (jrc < 0 || *json==NULL) { rc = CDD_C_ERROR_MEMORY; goto "
          "cleanup; } }\n"));
    }

    if (f->serde_serialize_with[0] != '\0' || f->serde_with[0] != '\0') {
      char fn_buf[128];
      if (f->serde_serialize_with[0] != '\0') {
        CDD_STRCPY(fn_buf, sizeof(fn_buf), f->serde_serialize_with);
      } else {
        CDD_SNPRINTF(fn_buf, sizeof(fn_buf), "%s_to_json", f->serde_with);
      }
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { char *s = NULL; rc = %s(obj->%s, &s); if (rc) { free(s); "
          "goto cleanup; }\n"
          "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": %%s\", s); "
          "free(s); }\n",
          fn_buf, n, kn));
    } else if (strcmp(t, "int64") == 0 || strcmp(t, "int64_t") == 0 ||
               (strcmp(t, "integer") == 0 && strcmp(f->format, "int64") == 0)) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)\n"
                       "  jrc = c89stringutils_jasprintf(json, "
                       "\"\\\"%s\\\": %%I64d\", (__int64)obj->%s);\n"
                       "#else\n"
                       "  jrc = c89stringutils_jasprintf(json, "
                       "\"\\\"%s\\\": %%lld\", (long long)obj->%s);\n"
                       "#endif\n",
                       kn, n, kn, n));
    } else if (strcmp(t, "uint64") == 0 || strcmp(t, "uint64_t") == 0 ||
               (strcmp(t, "integer") == 0 &&
                strcmp(f->format, "uint64") == 0)) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)\n"
                       "  jrc = c89stringutils_jasprintf(json, "
                       "\"\\\"%s\\\": %%I64u\", (unsigned __int64)obj->%s);\n"
                       "#else\n"
                       "  jrc = c89stringutils_jasprintf(json, "
                       "\"\\\"%s\\\": %%llu\", (unsigned long long)obj->%s);\n"
                       "#endif\n",
                       kn, n, kn, n));
    } else if (strcmp(t, "integer") == 0) {
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  jrc = c89stringutils_jasprintf(json, "
                            "\"\\\"%s\\\": %%d\", obj->%s);\n",
                            kn, n));
    } else if (strcmp(t, "int128") == 0 || strcmp(t, "cdd_int128_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { JSON_Value *_v128 = NULL; char *_s128 = NULL; cdd_c_error_t "
          "_r;\n"
          "    if (cdd_json_value_init_int128(obj->%s, &_v128) != "
          "CDD_C_SUCCESS) { rc = CDD_C_ERROR_MEMORY; goto cleanup; }\n%s"
          "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": %%s\", "
          "_s128);\n"
          "    _r = cdd_json_free_serialized_string(_s128);\n"
          "    _r = cdd_json_value_free(_v128); if (_r) { rc = _r; goto "
          "cleanup; } }\n",
          n,
          "    if (cdd_json_serialize_to_string(_v128, &_s128) != "
          "CDD_C_SUCCESS) { _r = cdd_json_value_free(_v128); rc = _r ? _r : "
          "CDD_C_ERROR_MEMORY; goto cleanup; }\n",
          kn));
    } else if (strcmp(t, "uint128") == 0 || strcmp(t, "cdd_uint128_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { JSON_Value *_v128 = NULL; char *_s128 = NULL; cdd_c_error_t "
          "_r;\n"
          "    if (cdd_json_value_init_uint128(obj->%s, &_v128) != "
          "CDD_C_SUCCESS) { rc = CDD_C_ERROR_MEMORY; goto cleanup; }\n%s"
          "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": %%s\", "
          "_s128);\n"
          "    _r = cdd_json_free_serialized_string(_s128);\n"
          "    _r = cdd_json_value_free(_v128); if (_r) { rc = _r; goto "
          "cleanup; } }\n",
          n,
          "    if (cdd_json_serialize_to_string(_v128, &_s128) != "
          "CDD_C_SUCCESS) { _r = cdd_json_value_free(_v128); rc = _r ? _r : "
          "CDD_C_ERROR_MEMORY; goto cleanup; }\n",
          kn));
    } else if (strcmp(t, "number") == 0) {
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  jrc = c89stringutils_jasprintf(json, "
                            "\"\\\"%s\\\": %%f\", obj->%s);\n",
                            kn, n));
    } else if (strcmp(t, "boolean") == 0) {
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  jrc = c89stringutils_jasprintf(json, "
                            "\"\\\"%s\\\": %%s\", obj->%s ? "
                            "\"true\" : \"false\");\n",
                            kn, n));
    } else if (strcmp(t, "string") == 0) {
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { char *_esc = NULL; if (_cdd_json_escape_str(obj->%s, &_esc) "
            "!= CDD_C_SUCCESS) { rc = CDD_C_ERROR_MEMORY; goto cleanup; }\n"
            "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": "
            "\\\"%%s\\\"\", _esc); free(_esc); }\n",
            n, kn));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (obj->%s) { char *_esc = NULL; if "
            "(_cdd_json_escape_str(obj->%s, &_esc) != CDD_C_SUCCESS) { rc = "
            "CDD_C_ERROR_MEMORY; goto cleanup; }\n"
            "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": "
            "\\\"%%s\\\"\", _esc); free(_esc); }\n",
            n, n, kn));
        CHECK_IO(FPRINTF_HOOK(fp,
                              "  else jrc = c89stringutils_jasprintf(json, "
                              "\"\\\"%s\\\": null\");\n",
                              kn));
      }
    } else if (strcmp(t, "object") == 0) {
      /* Recursive call */
      CHECK_IO(FPRINTF_HOOK(fp, "  if (obj->%s) {\n", n));
      CHECK_IO(FPRINTF_HOOK(fp, "    char *s = NULL;\n"));
      {
        const char *tn = NULL;
        cdd_c_error_t rc_ref;
        int io_rc;
        rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        io_rc = FPRINTF_HOOK(fp, "    rc = %s_to_json(obj->%s, &s);\n", tn, n);
        CHECK_IO(io_rc);
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    if (rc) { free(s); goto cleanup; }\n"));
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "    jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": %%s\", s);\n",
          kn));
      CHECK_IO(FPRINTF_HOOK(fp, "    free(s);\n"));
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  } else jrc = c89stringutils_jasprintf(json, "
                            "\"\\\"%s\\\": null\");\n",
                            kn));
    } else if (strcmp(t, "enum") == 0) {
      {
        const char *tn = NULL;
        cdd_c_error_t rc_ref;
        int io_rc;
        rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        io_rc = FPRINTF_HOOK(fp,
                             "  { char *s=NULL; rc=%s_to_str(obj->%s, &s); if "
                             "(rc) { free(s); goto cleanup; }\n",
                             tn, n);
        CHECK_IO(io_rc);
      }
      CHECK_IO(FPRINTF_HOOK(fp,
                            "    jrc = c89stringutils_jasprintf(json, "
                            "\"\\\"%s\\\": \\\"%%s\\\"\", s); free(s); }\n",
                            kn));
    } else if (strcmp(t, "array") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp, "  jrc = c89stringutils_jasprintf(json, \"\\\"%s\\\": [\");\n",
          kn));
      CHECK_IO(FPRINTF_HOOK(
          fp, "  if (jrc < 0 || *json==NULL) { rc = CDD_C_ERROR_MEMORY; goto "
              "cleanup; }\n"));
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i=0; i < %lu; ++i) {\n",
                              (unsigned long)f->fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp, "  for (i=0; i < obj->n_%s; ++i) {\n", n));
      }
      /* Loop Body handling type */
      if (strcmp(r, "integer") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    jrc = c89stringutils_jasprintf(json, \"%%d\", obj->%s[i]);\n",
            n));
      } else if (strcmp(r, "number") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    jrc = c89stringutils_jasprintf(json, \"%%g\", obj->%s[i]);\n",
            n));
      } else if (strcmp(r, "boolean") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    jrc = c89stringutils_jasprintf(json, \"%%s\", obj->%s[i] ? "
            "\"true\" : \"false\");\n",
            n));
      } else if (strcmp(r, "string") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (obj->%s[i]) { char *_esc = NULL; if "
            "(_cdd_json_escape_str(obj->%s[i], &_esc) != CDD_C_SUCCESS) { rc = "
            "CDD_C_ERROR_MEMORY; goto cleanup; }\n"
            "      jrc = c89stringutils_jasprintf(json, \"\\\"%%s\\\"\", "
            "_esc); free(_esc); }\n"
            "    else jrc = c89stringutils_jasprintf(json, \"null\");\n",
            n, n));
      } else { /* Object array */
        {
          const char *tn = NULL;
          cdd_c_error_t rc_ref;
          int io_rc;
          rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          io_rc =
              FPRINTF_HOOK(fp,
                           "    { char *s=NULL; rc=%s_to_json(obj->%s[i], &s); "
                           "if (rc) { free(s); goto cleanup; }\n",
                           tn, n);
          CHECK_IO(io_rc);
        }
        CHECK_IO(FPRINTF_HOOK(fp, "      jrc = c89stringutils_jasprintf(json, "
                                  "\"%%s\", s); free(s); }\n"));
      }
      CHECK_IO(FPRINTF_HOOK(
          fp, "    if (jrc < 0 || *json==NULL) { rc = CDD_C_ERROR_MEMORY; goto "
              "cleanup; }\n"));
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "    if (i+1 < %lu) { "
                              "jrc = c89stringutils_jasprintf(json, \",\"); "
                              "if (jrc < 0 || *json==NULL) { rc = "
                              "CDD_C_ERROR_MEMORY; goto cleanup; } }\n",
                              (unsigned long)f->fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "    if (i+1 < obj->n_%s) { "
                              "jrc = c89stringutils_jasprintf(json, \",\"); "
                              "if (jrc < 0 || *json==NULL) { rc = "
                              "CDD_C_ERROR_MEMORY; goto cleanup; } }\n",
                              n));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      CHECK_IO(
          FPRINTF_HOOK(fp, "  jrc = c89stringutils_jasprintf(json, \"]\");\n"));
    }

    CHECK_IO(FPRINTF_HOOK(
        fp, "  if (jrc < 0 || *json == NULL) { rc = CDD_C_ERROR_MEMORY; goto "
            "cleanup; }\n"));
    emitted_any = 1;
    if (!has_skip_if)
      guaranteed_emitted = 1;
    if (need_comma_needed && !guaranteed_emitted)
      CHECK_IO(FPRINTF_HOOK(fp, "  need_comma = 1;\n"));
    if (has_skip_if)
      CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
  }

  CHECK_IO(
      FPRINTF_HOOK(fp, "  jrc = c89stringutils_jasprintf(json, \"}\");\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (jrc < 0 || *json == NULL) { rc = "
                            "CDD_C_ERROR_MEMORY; goto cleanup; }\n"));
  CHECK_IO(FPRINTF_HOOK(
      fp, "cleanup:\n"
          "  if (rc != CDD_C_SUCCESS && *json != NULL) { free(*json); *json = "
          "NULL; }\n"
          "  return rc;\n}\n"));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for `_to_jsonObject` using `c_cdd/json_dom.h` API.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_to_jsonObject_func(FILE *fp, const char *struct_name,
                                const struct StructFields *sf,
                                const struct CodegenJsonConfig *config) {
  size_t i;
  cdd_c_error_t rc_h = CDD_C_SUCCESS;

  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "cdd_c_error_t %s_to_jsonObject(const struct %s *obj, JSON_Object "
      "*jsonObject) {\n"
      "  cdd_c_error_t _rc = CDD_C_SUCCESS;\n"
      "  if (!obj || !jsonObject) return CDD_C_ERROR_INVALID_ARGUMENT;\n",
      struct_name, struct_name));

  for (i = 0; i < sf->size; ++i) {
    const struct StructField *f = &sf->fields[i];
    const char *n = f->name;
    const char *t = f->type;
    const char *r = f->ref;
    char kn[128];
    char raw_kn[128];

    if (f->write_only || f->serde_skip || f->serde_skip_serializing)
      continue;

    rc_h =
        cdd_serde_resolve_field_names(sf, i, raw_kn, sizeof(raw_kn), NULL, 0);
    if (rc_h != CDD_C_SUCCESS)
      return rc_h;
    rc_h = cdd_escape_json_c_str(raw_kn, kn, sizeof(kn));
    if (rc_h != CDD_C_SUCCESS)
      return rc_h;

    if (strcmp(t, "int64") == 0 ||
        (strcmp(t, "integer") == 0 && strcmp(f->format, "int64") == 0)) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "  _rc = cdd_json_object_set_int64(jsonObject, \"%s\", "
                       "(int64_t)obj->%s);\n"
                       "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
                       kn, n));
    } else if (strcmp(t, "uint64") == 0 || (strcmp(t, "integer") == 0 &&
                                            strcmp(f->format, "uint64") == 0)) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "  _rc = cdd_json_object_set_uint64(jsonObject, \"%s\", "
                       "(uint64_t)obj->%s);\n"
                       "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
                       kn, n));
    } else if (strcmp(t, "int128") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  _rc = cdd_json_object_set_int128(jsonObject, \"%s\", obj->%s);\n"
          "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
          kn, n));
    } else if (strcmp(t, "uint128") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  _rc = cdd_json_object_set_uint128(jsonObject, \"%s\", obj->%s);\n"
          "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
          kn, n));
    } else if (strcmp(t, "integer") == 0 || strcmp(t, "number") == 0) {
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "  _rc = cdd_json_object_set_number(jsonObject, \"%s\", "
                       "(double)obj->%s);\n"
                       "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
                       kn, n));
    } else if (strcmp(t, "boolean") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  _rc = cdd_json_object_set_boolean(jsonObject, \"%s\", "
          "obj->%s ? 1 : 0);\n"
          "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
          kn, n));
    } else if (strcmp(t, "string") == 0) {
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  _rc = cdd_json_object_set_string(jsonObject, \"%s\", obj->%s);\n"
            "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
            kn, n));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (obj->%s) _rc = cdd_json_object_set_string(jsonObject, "
            "\"%s\", obj->%s);\n"
            "  else _rc = cdd_json_object_set_null(jsonObject, \"%s\");\n"
            "  if (_rc != CDD_C_SUCCESS) return _rc;\n",
            n, kn, n, kn));
      }
    } else if (strcmp(t, "object") == 0) {
      const char *tn = NULL;
      rc_h = get_type_from_ref(r, &tn);
      if (rc_h != CDD_C_SUCCESS)
        return rc_h;
      CHECK_IO(
          FPRINTF_HOOK(fp,
                       "  if (obj->%s) {\n"
                       "    JSON_Value *_sub_v = NULL;\n"
                       "    JSON_Object *_sub_o = NULL;\n"
                       "    _rc = cdd_json_value_init_object(&_sub_v);\n"
                       "    if (_rc != CDD_C_SUCCESS) return _rc;\n"
                       "    _rc = cdd_json_value_get_object(_sub_v, &_sub_o);\n"
                       "    _rc = %s_to_jsonObject(obj->%s, _sub_o);\n",
                       n, tn, n));
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "    if (_rc != CDD_C_SUCCESS || "
          "cdd_json_object_set_value(jsonObject, \"%s\", _sub_v) != "
          "CDD_C_SUCCESS) {\n"
          "      _rc = cdd_json_value_free(_sub_v);\n"
          "      return CDD_C_ERROR_MEMORY;\n"
          "    }\n"
          "  } else {\n"
          "    _rc = cdd_json_object_set_null(jsonObject, \"%s\");\n"
          "    if (_rc != CDD_C_SUCCESS) return _rc;\n"
          "  }\n",
          kn, kn));
    } else if (strcmp(t, "enum") == 0) {
      const char *tn = NULL;
      rc_h = get_type_from_ref(r, &tn);
      if (rc_h != CDD_C_SUCCESS)
        return rc_h;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { char *_es = NULL;\n"
          "    _rc = %s_to_str(obj->%s, &_es);\n"
          "    if (_rc != CDD_C_SUCCESS) { free(_es); return _rc; }\n"
          "    _rc = cdd_json_object_set_string(jsonObject, \"%s\", _es);\n"
          "    free(_es);\n"
          "    if (_rc != CDD_C_SUCCESS) return _rc; }\n",
          tn, n, kn));
    } else if (strcmp(t, "array") == 0) {
      CHECK_IO(
          FPRINTF_HOOK(fp, "  {\n"
                           "    JSON_Value *_av = NULL;\n"
                           "    JSON_Array *_aa = NULL;\n"
                           "    size_t _ai;\n"
                           "    _rc = cdd_json_value_init_array(&_av);\n"
                           "    if (_rc != CDD_C_SUCCESS) return _rc;\n"
                           "    _rc = cdd_json_value_get_array(_av, &_aa);\n"));
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(fp, "    for (_ai = 0; _ai < %lu; ++_ai) {\n",
                              (unsigned long)f->fixed_array_len));
      } else {
        CHECK_IO(FPRINTF_HOOK(
            fp, "    for (_ai = 0; _ai < obj->n_%s; ++_ai) {\n", n));
      }
      if (strcmp(r, "integer") == 0 || strcmp(r, "number") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "      _rc = cdd_json_array_append_number(_aa, "
                              "(double)obj->%s[_ai]);\n",
                              n));
      } else if (strcmp(r, "boolean") == 0) {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "      _rc = cdd_json_array_append_boolean(_aa, "
                              "obj->%s[_ai] ? 1 : 0);\n",
                              n));
      } else if (strcmp(r, "string") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      if (obj->%s[_ai]) _rc = cdd_json_array_append_string(_aa, "
            "obj->%s[_ai]);\n"
            "      else _rc = cdd_json_array_append_null(_aa);\n",
            n, n));
      } else {
        const char *tn = NULL;
        rc_h = get_type_from_ref(r, &tn);
        if (rc_h != CDD_C_SUCCESS)
          return rc_h;
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      { JSON_Value *_ev = NULL; JSON_Object *_eo = NULL;\n"
            "        _rc = cdd_json_value_init_object(&_ev);\n"
            "        if (_rc == CDD_C_SUCCESS) _rc = "
            "cdd_json_value_get_object(_ev, &_eo);\n"
            "        if (_rc == CDD_C_SUCCESS) _rc = "
            "%s_to_jsonObject(obj->%s[_ai], _eo);\n"
            "        if (_rc != CDD_C_SUCCESS || "
            "cdd_json_array_append_value(_aa, _ev) != CDD_C_SUCCESS) {\n"
            "          _rc = cdd_json_value_free(_ev);\n"
            "          _rc = cdd_json_value_free(_av);\n"
            "          return CDD_C_ERROR_MEMORY;\n"
            "        } }\n",
            tn, n));
      }
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "      if (_rc != CDD_C_SUCCESS) { _rc = cdd_json_value_free(_av); "
          "return CDD_C_ERROR_MEMORY; }\n"
          "    }\n"
          "    if (cdd_json_object_set_value(jsonObject, \"%s\", _av) != "
          "CDD_C_SUCCESS) {\n"
          "      _rc = cdd_json_value_free(_av);\n"
          "      return CDD_C_ERROR_MEMORY;\n"
          "    }\n"
          "  }\n",
          kn));
    }
  }

  CHECK_IO(FPRINTF_HOOK(fp, "  return _rc;\n}\n"));

  if (config)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return rc_h;
}

/*
 * @brief Emits C source code for struct from json func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] config Optional code generation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t
write_struct_from_json_func(FILE *fp, const char *struct_name,
                            const struct CodegenJsonConfig *config) {
  if (!fp || !struct_name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "cdd_c_error_t %s_from_json(const char *json_str, struct %s **const "
      "out) {\n"
      "  JSON_Value *val = NULL;\n"
      "  JSON_Object *obj = NULL;\n"
      "  cdd_c_error_t rc = CDD_C_SUCCESS, _rc;\n"
      "  _rc = cdd_json_parse_string(json_str, &val);\n"
      "  if (_rc != CDD_C_SUCCESS || !val) "
      "return CDD_C_ERROR_INVALID_ARGUMENT;\n"
      "  _rc = cdd_json_value_get_object(val, &obj);\n"
      "  rc = %s_from_jsonObject(obj, out);\n"
      "  _rc = cdd_json_value_free(val);\n"
      "  return rc ? rc : _rc;\n"
      "}\n",
      struct_name, struct_name, struct_name));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits C source code for struct array from json func.
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] config Optional code generation configuration.
 * @return 0 on success, or an error code.
 */
cdd_c_error_t
write_struct_array_from_json_func(FILE *fp, const char *struct_name,
                                  const struct CodegenJsonConfig *config) {
  if (!fp || !struct_name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "cdd_c_error_t %s_array_from_json(const char *json_str, struct %s "
      "***out, size_t "
      "*out_len) {\n"
      "  JSON_Value *val = NULL;\n"
      "  JSON_Array *arr = NULL;\n"
      "  size_t i, count = 0;\n"
      "  struct %s **tmp = NULL;\n"
      "  cdd_c_error_t rc = CDD_C_SUCCESS, _rc;\n"
      "  _rc = cdd_json_parse_string(json_str, &val);\n"
      "  if (_rc != CDD_C_SUCCESS || !val) "
      "return CDD_C_ERROR_INVALID_ARGUMENT;\n"
      "  _rc = cdd_json_value_get_array(val, &arr);\n"
      "  if (!arr) { _rc = cdd_json_value_free(val); return "
      "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
      struct_name, struct_name, struct_name));

  CHECK_IO(
      FPRINTF_HOOK(fp,
                   "  _rc = cdd_json_array_get_count(arr, &count);\n"
                   "  if (count == 0) {\n"
                   "    *out = NULL;\n"
                   "    *out_len = 0;\n"
                   "    _rc = cdd_json_value_free(val);\n"
                   "    return _rc;\n"
                   "  }\n"
                   "  tmp = (struct %s **)calloc(count, sizeof(struct %s *));\n"
                   "  if (!tmp) { _rc = cdd_json_value_free(val); return "
                   "CDD_C_ERROR_MEMORY; }\n"
                   "  for (i = 0; i < count; ++i) {\n"
                   "    JSON_Object *_elem_obj = NULL;\n"
                   "    _rc = cdd_json_array_get_object(arr, i, &_elem_obj);\n"
                   "    rc = %s_from_jsonObject(_elem_obj, &tmp[i]);\n"
                   "    if (rc != CDD_C_SUCCESS) break;\n"
                   "  }\n",
                   struct_name, struct_name, struct_name));

  CHECK_IO(FPRINTF_HOOK(fp,
                        "  if (rc == CDD_C_SUCCESS) {\n"
                        "    *out = tmp;\n"
                        "    *out_len = count;\n"
                        "  } else {\n"
                        "    size_t k;\n"
                        "    for (k = 0; k < i; ++k) {\n"
                        "      if (tmp[k]) { %s_cleanup(tmp[k]); }\n"
                        "    }\n"
                        "    free(tmp);\n"
                        "  }\n"
                        "  _rc = cdd_json_value_free(val);\n"
                        "  if (_rc != CDD_C_SUCCESS && rc == CDD_C_SUCCESS) "
                        "rc = _rc;\n"
                        "  return rc;\n"
                        "}\n",
                        struct_name));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n", config->guard_macro));

  return CDD_C_SUCCESS;
}

/*
 * @brief Generate `_from_jsonObject` implementation (Core Logic).
 *
 * @param[in] fp Output file stream.
 * @param[in] struct_name Name of the C struct.
 * @param[in] sf Struct fields descriptor container.
 * @param[in] config Optional code generation configuration.
 * @return 0 on success.
 */
cdd_c_error_t
write_struct_from_jsonObject_func(FILE *fp, const char *struct_name,
                                  const struct StructFields *sf,
                                  const struct CodegenJsonConfig *config) {
  size_t i;
  int iter_needed = 0;
  int rc_needed = 0;
  int tmp_needed = 0;
  int len_needed = 0;
  cdd_c_error_t rc_h = CDD_C_SUCCESS;

  if (!fp || !struct_name || !sf)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < sf->size; ++i) {
    if (sf->fields[i].read_only || sf->fields[i].serde_skip ||
        sf->fields[i].serde_skip_deserializing) {
      if (sf->fields[i].serde_default_fn[0] != '\0')
        rc_needed = 1;
      continue;
    }
    if (strcmp(sf->fields[i].type, "array") == 0)
      iter_needed = 1;
    if (strcmp(sf->fields[i].type, "object") == 0 ||
        strcmp(sf->fields[i].type, "enum") == 0 ||
        strcmp(sf->fields[i].type, "array") == 0 ||
        sf->fields[i].serde_deserialize_with[0] != '\0' ||
        sf->fields[i].serde_with[0] != '\0' ||
        sf->fields[i].serde_default_fn[0] != '\0') {
      rc_needed = 1;
    }
    if (sf->fields[i].has_min || sf->fields[i].has_max ||
        sf->fields[i].exclusive_min || sf->fields[i].exclusive_max) {
      tmp_needed = 1;
    }
    if (sf->fields[i].has_min_len || sf->fields[i].has_max_len ||
        sf->fields[i].pattern[0] != '\0') {
      len_needed = 1;
    }
  }

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#ifdef %s\n", config->guard_macro));

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "cdd_c_error_t %s_from_jsonObject(const JSON_Object *jsonObject, "
      "struct %s **const out) {\n",
      struct_name, struct_name));

  if (rc_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  int rc;\n"));
  if (iter_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  size_t i;\n  JSON_Array *arr = NULL;\n"));
  if (tmp_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  double tmp;\n"));
  if (len_needed)
    CHECK_IO(FPRINTF_HOOK(fp, "  size_t len;\n"));

  CHECK_IO(FPRINTF_HOOK(fp,
                        "  struct %s *ret = calloc(1, sizeof(*ret));\n"
                        "  cdd_c_error_t _rc = CDD_C_SUCCESS;\n",
                        struct_name));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (!ret) return CDD_C_ERROR_MEMORY;\n"));
  CHECK_IO(FPRINTF_HOOK(fp, "  if (!jsonObject || !out) { free(ret); return "
                            "CDD_C_ERROR_INVALID_ARGUMENT; "
                            "}\n\n"));

  if (sf->serde_deny_unknown_fields && !sf->serde_untagged) {
    size_t j, a;
    CHECK_IO(FPRINTF_HOOK(
        fp, "  {\n    size_t _k, _cnt = 0;\n"
            "    _rc = cdd_json_object_get_count(jsonObject, &_cnt);\n"
            "    for (_k = 0; _k < _cnt; ++_k) {\n"
            "      const char *_jn = NULL;\n"
            "      _rc = cdd_json_object_get_name(jsonObject, _k, &_jn);\n"
            "      if (_jn"));
    for (j = 0; j < sf->size; ++j) {
      char dname[128];
      char esc_dname[256];
      const struct StructField *jf = &sf->fields[j];
      if (jf->read_only || jf->serde_skip || jf->serde_skip_deserializing)
        continue;
      if (!jf->serde_flatten) {
        rc_h =
            cdd_serde_resolve_field_names(sf, j, NULL, 0, dname, sizeof(dname));
        if (rc_h != CDD_C_SUCCESS)
          return rc_h;
        rc_h = cdd_escape_json_c_str(dname, esc_dname, sizeof(esc_dname));
        if (rc_h != CDD_C_SUCCESS)
          return rc_h;
        CHECK_IO(FPRINTF_HOOK(fp, " && strcmp(_jn, \"%s\") != 0", esc_dname));
      }
      for (a = 0; a < jf->n_serde_aliases; ++a) {
        char esc_al[256];
        rc_h =
            cdd_escape_json_c_str(jf->serde_aliases[a], esc_al, sizeof(esc_al));
        if (rc_h != CDD_C_SUCCESS)
          return rc_h;
        CHECK_IO(FPRINTF_HOOK(fp, " && strcmp(_jn, \"%s\") != 0", esc_al));
      }
    }
    CHECK_IO(FPRINTF_HOOK(fp, ") {\n        free(ret);\n        return "
                              "CDD_C_ERROR_INVALID_ARGUMENT;\n      }\n"
                              "    }\n  }\n"));
  }

  for (i = 0; i < sf->size; ++i) {
    const char *n = sf->fields[i].name;
    const char *t = sf->fields[i].type;
    const char *r = sf->fields[i].ref;
    struct StructField *f = &sf->fields[i];
    const int has_def = f->serde_has_default || sf->serde_default;
    char kn[256];
    cdd_c_error_t rc_name;

    if (f->read_only || f->serde_skip || f->serde_skip_deserializing) {
      if (f->serde_default_fn[0] != '\0') {
        if (f->bit_width[0] != '\0') {
          CHECK_IO(FPRINTF_HOOK(fp,
                                "  { int _bf_tmp = 0; rc = %s(&_bf_tmp);\n"
                                "    if (rc) { %s_cleanup(ret); return rc; }\n"
                                "    ret->%s = _bf_tmp; }\n",
                                f->serde_default_fn, struct_name, n));
        } else {
          CHECK_IO(FPRINTF_HOOK(fp,
                                "  rc = %s(&ret->%s);\n"
                                "  if (rc) { %s_cleanup(ret); return rc; }\n",
                                f->serde_default_fn, n, struct_name));
        }
      } else if (f->default_val[0] != '\0') {
        if (strcmp(t, "string") == 0) {
          if (f->fixed_array_len > 0) {
            unsigned long cap = (unsigned long)f->fixed_array_len;
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  strncpy(ret->%s, \"%s\", %lu);\n"
                                  "  ret->%s[%lu] = '\\0';\n",
                                  n, f->default_val, cap - 1, n, cap - 1));
          } else {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "  ret->%s = strdup(\"%s\");\n"
                "  if (!ret->%s) { %s_cleanup(ret); return CDD_C_ERROR_MEMORY; "
                "}\n",
                n, f->default_val, n, struct_name));
          }
        } else {
          CHECK_IO(FPRINTF_HOOK(fp, "  ret->%s = %s;\n", n, f->default_val));
        }
      }
      continue;
    }

    {
      char raw_kn[128];
      rc_name =
          cdd_serde_resolve_field_names(sf, i, NULL, 0, raw_kn, sizeof(raw_kn));
      if (rc_name != CDD_C_SUCCESS)
        return rc_name;
      rc_h = cdd_escape_json_c_str(raw_kn, kn, sizeof(kn));
      if (rc_h != CDD_C_SUCCESS)
        return rc_h;
    }

    if (f->serde_flatten && strcmp(t, "object") == 0) {
      const char *tn = NULL;
      cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
      if (rc_ref != CDD_C_SUCCESS)
        return rc_ref;
      CHECK_IO(FPRINTF_HOOK(fp,
                            "  rc = %s_from_jsonObject(jsonObject, &ret->%s);\n"
                            "  if (rc) { %s_cleanup(ret); return rc; }\n",
                            tn, n, struct_name));
      continue;
    }

    if (f->required && !has_def && f->serde_default_fn[0] == '\0') {
      size_t a;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { int _hv = 0;\n"
          "    _rc = cdd_json_object_has_value(jsonObject, \"%s\", &_hv);\n",
          kn));
      for (a = 0; a < f->n_serde_aliases; ++a) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (!_hv) _rc = cdd_json_object_has_value(jsonObject, \"%s\", "
            "&_hv);\n",
            f->serde_aliases[a]));
      }
      CHECK_IO(FPRINTF_HOOK(fp,
                            "    if (!_hv) { %s_cleanup(ret); return "
                            "CDD_C_ERROR_INVALID_ARGUMENT; } }\n",
                            struct_name));
    }

    if (f->serde_deserialize_with[0] != '\0' || f->serde_with[0] != '\0') {
      char fn_buf[128];
      if (f->serde_deserialize_with[0] != '\0') {
        CDD_STRCPY(fn_buf, sizeof(fn_buf), f->serde_deserialize_with);
      } else {
        CDD_SNPRINTF(fn_buf, sizeof(fn_buf), "%s_from_jsonObject",
                     f->serde_with);
      }
      if (f->bit_width[0] != '\0') {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _bf_tmp = 0; rc = %s(jsonObject, \"%s\", &_bf_tmp);\n"
            "    if (rc) { %s_cleanup(ret); return rc; }\n"
            "    ret->%s = _bf_tmp; }\n",
            fn_buf, kn, struct_name, n));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "  rc = %s(jsonObject, \"%s\", &ret->%s);\n"
                              "  if (rc) { %s_cleanup(ret); return rc; }\n",
                              fn_buf, kn, n, struct_name));
      }
      continue;
    }

    if (strcmp(t, "integer") == 0) {
      if (f->n_serde_aliases == 0 && !has_def &&
          f->serde_default_fn[0] == '\0') {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { double _num = 0.0; _rc = cdd_json_object_get_number("
            "jsonObject, \"%s\", &_num); ret->%s = (int)_num; }\n",
            kn, n));
      } else {
        size_t a;
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _hv = 0; double _num = 0.0;\n"
            "    _rc = cdd_json_object_has_value(jsonObject, \"%s\", &_hv);\n"
            "    if (_hv) { _rc = cdd_json_object_get_number(jsonObject, "
            "\"%s\", &_num); ret->%s = (int)_num; }\n",
            kn, kn, n));
        for (a = 0; a < f->n_serde_aliases; ++a) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "    else if ((_rc = cdd_json_object_has_value(jsonObject, "
              "\"%s\", &_hv), _hv)) { _rc = cdd_json_object_get_number("
              "jsonObject, \"%s\", &_num); ret->%s = (int)_num; }\n",
              f->serde_aliases[a], f->serde_aliases[a], n));
        }
        if (f->serde_default_fn[0] != '\0') {
          if (f->bit_width[0] != '\0') {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "    else { int _bf_tmp = 0; rc = %s(&_bf_tmp); if (rc) { "
                "%s_cleanup(ret); return rc; } ret->%s = _bf_tmp; }\n",
                f->serde_default_fn, struct_name, n));
          } else {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "    else { rc = %s(&ret->%s); if (rc) { %s_cleanup(ret); "
                "return rc; } }\n",
                f->serde_default_fn, n, struct_name));
          }
        } else if (f->default_val[0] != '\0') {
          CHECK_IO(
              FPRINTF_HOOK(fp, "    else ret->%s = %s;\n", n, f->default_val));
        }
        CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      }
      if (f->has_min || f->has_max || f->exclusive_min || f->exclusive_max) {
        CHECK_IO(FPRINTF_HOOK(fp, "  tmp = (double)ret->%s;\n", n));
        if (f->has_min) {
          if (f->exclusive_min)
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp <= %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->min_val, struct_name));
          else
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp < %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->min_val, struct_name));
        }
        if (f->has_max) {
          if (f->exclusive_max)
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp >= %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->max_val, struct_name));
          else
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp > %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->max_val, struct_name));
        }
      }
    } else if (strcmp(t, "int64") == 0 || strcmp(t, "int64_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { int _hv = 0; _rc = cdd_json_object_has_value(jsonObject, "
          "\"%s\", &_hv);\n"
          "    if (_hv) {\n"
          "      if (cdd_json_object_get_int64(jsonObject, \"%s\", &ret->%s) "
          "!= CDD_C_SUCCESS) { %s_cleanup(ret); return "
          "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
          "    } }\n",
          kn, kn, n, struct_name));
    } else if (strcmp(t, "uint64") == 0 || strcmp(t, "uint64_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { int _hv = 0; _rc = cdd_json_object_has_value(jsonObject, "
          "\"%s\", &_hv);\n"
          "    if (_hv) {\n"
          "      if (cdd_json_object_get_uint64(jsonObject, \"%s\", &ret->%s) "
          "!= CDD_C_SUCCESS) { %s_cleanup(ret); return "
          "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
          "    } }\n",
          kn, kn, n, struct_name));
    } else if (strcmp(t, "int128") == 0 || strcmp(t, "cdd_int128_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { int _hv = 0; _rc = cdd_json_object_has_value(jsonObject, "
          "\"%s\", &_hv);\n"
          "    if (_hv) {\n"
          "      if (cdd_json_object_get_int128(jsonObject, \"%s\", &ret->%s) "
          "!= CDD_C_SUCCESS) { %s_cleanup(ret); return "
          "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
          "    } }\n",
          kn, kn, n, struct_name));
    } else if (strcmp(t, "uint128") == 0 || strcmp(t, "cdd_uint128_t") == 0) {
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { int _hv = 0; _rc = cdd_json_object_has_value(jsonObject, "
          "\"%s\", &_hv);\n"
          "    if (_hv) {\n"
          "      if (cdd_json_object_get_uint128(jsonObject, \"%s\", &ret->%s) "
          "!= CDD_C_SUCCESS) { %s_cleanup(ret); return "
          "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
          "    } }\n",
          kn, kn, n, struct_name));
    } else if (strcmp(t, "number") == 0) {
      if (f->n_serde_aliases == 0 && !has_def &&
          f->serde_default_fn[0] == '\0') {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  _rc = cdd_json_object_get_number(jsonObject, \"%s\", "
            "&ret->%s);\n",
            kn, n));
      } else {
        size_t a;
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _hv = 0;\n"
            "    _rc = cdd_json_object_has_value(jsonObject, \"%s\", &_hv);\n"
            "    if (_hv) _rc = cdd_json_object_get_number(jsonObject, \"%s\", "
            "&ret->%s);\n",
            kn, kn, n));
        for (a = 0; a < f->n_serde_aliases; ++a) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "    else if ((_rc = cdd_json_object_has_value(jsonObject, "
              "\"%s\", &_hv), _hv)) _rc = cdd_json_object_get_number("
              "jsonObject, \"%s\", &ret->%s);\n",
              f->serde_aliases[a], f->serde_aliases[a], n));
        }
        if (f->serde_default_fn[0] != '\0') {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "    else { rc = %s(&ret->%s); if (rc) { %s_cleanup(ret); return "
              "rc; } }\n",
              f->serde_default_fn, n, struct_name));
        } else if (f->default_val[0] != '\0') {
          CHECK_IO(
              FPRINTF_HOOK(fp, "    else ret->%s = %s;\n", n, f->default_val));
        }
        CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      }
      if (f->has_min || f->has_max || f->exclusive_min || f->exclusive_max) {
        CHECK_IO(FPRINTF_HOOK(fp, "  tmp = ret->%s;\n", n));
        if (f->has_min) {
          if (f->exclusive_min)
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp <= %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->min_val, struct_name));
          else
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp < %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->min_val, struct_name));
        }
        if (f->has_max) {
          if (f->exclusive_max)
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp >= %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->max_val, struct_name));
          else
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "  if (tmp > %f) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  f->max_val, struct_name));
        }
      }
    } else if (strcmp(t, "boolean") == 0) {
      if (f->n_serde_aliases == 0 && !has_def &&
          f->serde_default_fn[0] == '\0' && f->bit_width[0] == '\0') {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _bv = 0; _rc = cdd_json_object_get_boolean(jsonObject, "
            "\"%s\", &_bv); ret->%s = _bv; }\n",
            kn, n));
      } else {
        size_t a;
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  { int _hv = 0, _bv = 0;\n"
            "    _rc = cdd_json_object_has_value(jsonObject, \"%s\", &_hv);\n"
            "    if (_hv) { _rc = cdd_json_object_get_boolean(jsonObject, "
            "\"%s\", &_bv); ret->%s = _bv; }\n",
            kn, kn, n));
        for (a = 0; a < f->n_serde_aliases; ++a) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "    else if ((_rc = cdd_json_object_has_value(jsonObject, "
              "\"%s\", &_hv), _hv)) { _rc = cdd_json_object_get_boolean("
              "jsonObject, \"%s\", &_bv); ret->%s = _bv; }\n",
              f->serde_aliases[a], f->serde_aliases[a], n));
        }
        if (f->serde_default_fn[0] != '\0') {
          if (f->bit_width[0] != '\0') {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "    else { int _bf_tmp = 0; rc = %s(&_bf_tmp); if (rc) { "
                "%s_cleanup(ret); return rc; } ret->%s = _bf_tmp; }\n",
                f->serde_default_fn, struct_name, n));
          } else {
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "    else { rc = %s(&ret->%s); if (rc) { %s_cleanup(ret); "
                "return rc; } }\n",
                f->serde_default_fn, n, struct_name));
          }
        } else if (f->default_val[0] != '\0') {
          CHECK_IO(
              FPRINTF_HOOK(fp, "    else ret->%s = %s;\n", n, f->default_val));
        }
        CHECK_IO(FPRINTF_HOOK(fp, "  }\n"));
      }
    } else if (strcmp(t, "string") == 0) {
      size_t a;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { const char *s = NULL;\n"
          "    _rc = cdd_json_object_get_string(jsonObject, \"%s\", &s);\n",
          kn));
      for (a = 0; a < f->n_serde_aliases; ++a) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (!s) _rc = cdd_json_object_get_string(jsonObject, \"%s\", "
            "&s);\n",
            f->serde_aliases[a]));
      }
      if (has_def && f->default_val[0] != '\0') {
        CHECK_IO(FPRINTF_HOOK(fp, "    if (!s) s = \"%s\";\n", f->default_val));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    if (s) {\n"));
      if (f->fixed_array_len > 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      if (strlen(s) >= %lu) { %s_cleanup(ret); return "
            "CDD_C_ERROR_INVALID_ARGUMENT; }\n"
            "      memcpy(ret->%s, s, strlen(s) + 1);\n",
            (unsigned long)f->fixed_array_len, struct_name, n));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "      ret->%s = strdup(s);\n"
                              "      if (!ret->%s) { %s_cleanup(ret); return "
                              "CDD_C_ERROR_MEMORY; }\n",
                              n, n, struct_name));
      }
      if (f->has_min_len || f->has_max_len || f->pattern[0]) {
        CHECK_IO(FPRINTF_HOOK(fp, "      len = strlen(ret->%s);\n", n));
        if (f->has_min_len)
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "      if (len < %lu"
              ") { %s_cleanup(ret); return CDD_C_ERROR_INVALID_ARGUMENT; }\n",
              (unsigned long)f->min_len, struct_name));
        if (f->has_max_len)
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "      if (len > %lu"
              ") { %s_cleanup(ret); return CDD_C_ERROR_INVALID_ARGUMENT; }\n",
              (unsigned long)f->max_len, struct_name));
        if (f->pattern[0]) {
          if (strncmp(f->pattern, "^", 1) == 0 &&
              f->pattern[(size_t)strlen(f->pattern) - 1] ==
                  '$') { /* exact mismatch */
            /* strip anchors */
            char pat[256];
            size_t pl = (size_t)strlen(f->pattern) - 2;
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
            strncpy_s(pat, sizeof(pat), f->pattern + 1, pl);
#else
            strncpy(pat, f->pattern + 1, pl);
#endif
            pat[pl] = 0;
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "      if (strcmp(ret->%s, \"%s\") != 0) { "
                "%s_cleanup(ret); return CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                n, pat, struct_name));
          } else if (strncmp(f->pattern, "^", 1) == 0) { /* prefix */
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "      if (strncmp(ret->%s, \"%s\", %lu) != 0) { "
                "%s_cleanup(ret); return CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                n, f->pattern + 1, (unsigned long)(strlen(f->pattern) - 1),
                struct_name));
          } else if (f->pattern[(size_t)strlen(f->pattern) - 1] ==
                     '$') { /* suffix */
            char pat[256];
            size_t pl = (size_t)strlen(f->pattern) - 1;
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
            strncpy_s(pat, sizeof(pat), f->pattern, pl);
#else
            memcpy(pat, f->pattern, pl);
#endif
            pat[pl] = 0;
            CHECK_IO(FPRINTF_HOOK(fp,
                                  "      if (len < %lu"
                                  " || strcmp(ret->%s + len - %lu, "
                                  "\"%s\") != 0) { %s_cleanup(ret); return "
                                  "CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                                  (unsigned long)pl, n, (unsigned long)pl, pat,
                                  struct_name));
          } else { /* contains */
            CHECK_IO(FPRINTF_HOOK(
                fp,
                "      if (strstr(ret->%s, \"%s\") == NULL) { "
                "%s_cleanup(ret); return CDD_C_ERROR_INVALID_ARGUMENT; }\n",
                n, f->pattern, struct_name));
          }
        }
      }
      if (f->serde_default_fn[0] != '\0') {
        CHECK_IO(FPRINTF_HOOK(fp,
                              "    } else {\n"
                              "      rc = %s(&ret->%s);\n"
                              "      if (rc) { %s_cleanup(ret); return rc; }\n"
                              "    }\n  }\n",
                              f->serde_default_fn, n, struct_name));
      } else {
        CHECK_IO(FPRINTF_HOOK(fp, "    }\n  }\n"));
      }
    } else if (strcmp(t, "object") == 0) {
      size_t a;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { JSON_Object *sub = NULL;\n"
          "    _rc = cdd_json_object_get_object(jsonObject, \"%s\", &sub);\n",
          kn));
      for (a = 0; a < f->n_serde_aliases; ++a) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (!sub) _rc = cdd_json_object_get_object(jsonObject, "
            "\"%s\", &sub);\n",
            f->serde_aliases[a]));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    if (sub) {\n"));
      {
        const char *tn = NULL;
        cdd_c_error_t rc_ref;
        int io_rc;
        rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        io_rc = FPRINTF_HOOK(
            fp, "      rc = %s_from_jsonObject(sub, &ret->%s);\n", tn, n);
        CHECK_IO(io_rc);
      }
      CHECK_IO(FPRINTF_HOOK(
          fp, "      if (rc) { %s_cleanup(ret); return rc; }\n", struct_name));
      CHECK_IO(FPRINTF_HOOK(fp, "    }\n  }\n"));
    } else if (strcmp(t, "enum") == 0) {
      size_t a;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  { const char *s = NULL;\n"
          "    _rc = cdd_json_object_get_string(jsonObject, \"%s\", &s);\n",
          kn));
      for (a = 0; a < f->n_serde_aliases; ++a) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "    if (!s) _rc = cdd_json_object_get_string(jsonObject, \"%s\", "
            "&s);\n",
            f->serde_aliases[a]));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    if (s) {\n"));
      {
        const char *tn = NULL;
        cdd_c_error_t rc_ref;
        int io_rc;
        rc_ref = get_type_from_ref(r, &tn);
        if (rc_ref != CDD_C_SUCCESS) {
          return rc_ref;
        }
        if (f->bit_width[0] != '\0') {
          io_rc = FPRINTF_HOOK(
              fp,
              "      { enum %s _bf_tmp; rc = %s_from_str(s, &_bf_tmp);\n"
              "        if (rc) { %s_cleanup(ret); return rc; }\n"
              "        ret->%s = _bf_tmp; }\n",
              tn, tn, struct_name, n);
          CHECK_IO(io_rc);
        } else {
          io_rc =
              FPRINTF_HOOK(fp, "      rc = %s_from_str(s, &ret->%s);\n", tn, n);
          CHECK_IO(io_rc);
          CHECK_IO(FPRINTF_HOOK(
              fp, "      if (rc) { %s_cleanup(ret); return rc; }\n",
              struct_name));
        }
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    }\n  }\n"));
    } else if (strcmp(t, "array") == 0) {
      size_t a;
      CHECK_IO(FPRINTF_HOOK(
          fp,
          "  arr = NULL;\n"
          "  _rc = cdd_json_object_get_array(jsonObject, \"%s\", &arr);\n",
          kn));
      for (a = 0; a < f->n_serde_aliases; ++a) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "  if (!arr) _rc = cdd_json_object_get_array(jsonObject, \"%s\", "
            "&arr);\n",
            f->serde_aliases[a]));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "  if (arr) {\n"));
      if (f->fixed_array_len > 0) {
        unsigned long flen = (unsigned long)f->fixed_array_len;
        CHECK_IO(
            FPRINTF_HOOK(fp,
                         "    size_t _cnt = 0;\n"
                         "    _rc = cdd_json_array_get_count(arr, &_cnt);\n"
                         "    if (_cnt > %lu) _cnt = %lu;\n"
                         "    for (i = 0; i < _cnt; ++i) {\n",
                         flen, flen));
        if (strcmp(r, "integer") == 0 || strcmp(r, "boolean") == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "      { double _num = 0.0; _rc = cdd_json_array_get_number(arr, "
              "i, &_num); ret->%s[i] = (int)_num; }\n",
              n));
        } else if (strcmp(r, "number") == 0) {
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "      _rc = cdd_json_array_get_number(arr, i, &ret->%s[i]);\n",
              n));
        } else if (strcmp(r, "string") == 0) {
          CHECK_IO(
              FPRINTF_HOOK(fp,
                           "      const char *_es = NULL;\n"
                           "      _rc = cdd_json_array_get_string(arr, i, "
                           "&_es);\n"
                           "      if (_es) {\n"
                           "        ret->%s[i] = strdup(_es);\n"
                           "        if (!ret->%s[i]) { %s_cleanup(ret); return "
                           "CDD_C_ERROR_MEMORY; }\n"
                           "      }\n",
                           n, n, struct_name));
        } else {
          const char *tn = NULL;
          cdd_c_error_t rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS)
            return rc_ref;
          CHECK_IO(FPRINTF_HOOK(
              fp,
              "      { JSON_Object *_elem_obj = NULL;\n"
              "        _rc = cdd_json_array_get_object(arr, i, &_elem_obj);\n"
              "        rc = %s_from_jsonObject(_elem_obj, &ret->%s[i]);\n"
              "        if (rc) { %s_cleanup(ret); return rc; } }\n",
              tn, n, struct_name));
        }
        CHECK_IO(FPRINTF_HOOK(fp, "    }\n  }\n"));
        continue;
      }
      CHECK_IO(FPRINTF_HOOK(
          fp, "    _rc = cdd_json_array_get_count(arr, &ret->n_%s);\n", n));
      CHECK_IO(FPRINTF_HOOK(fp, "    if (ret->n_%s > 0) {\n", n));
      if (strcmp(r, "integer") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      ret->%s = malloc(ret->n_%s * sizeof(int));\n"
            "      if (!ret->%s) { ret->n_%s = 0; %s_cleanup(ret); return "
            "CDD_C_ERROR_MEMORY; }\n",
            n, n, n, n, struct_name));
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      for(i=0; i<ret->n_%s; ++i) { double _num = 0.0; "
            "_rc = cdd_json_array_get_number(arr, i, &_num); ret->%s[i] = "
            "(int)_num; }\n",
            n, n));
      } else if (strcmp(r, "boolean") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp, "      ret->%s = malloc(ret->n_%s * sizeof(int));\n", n, n));
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      if (!ret->%s) { ret->n_%s = 0; %s_cleanup(ret); return "
            "CDD_C_ERROR_MEMORY; }\n"
            "      for(i=0; i<ret->n_%s; ++i) { int _bv = 0; "
            "_rc = cdd_json_array_get_boolean(arr, i, &_bv); ret->%s[i] = _bv "
            "? 1 : 0; }\n",
            n, n, struct_name, n, n));
      } else if (strcmp(r, "number") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp, "      ret->%s = malloc(ret->n_%s * sizeof(double));\n", n, n));
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      if (!ret->%s) { ret->n_%s = 0; %s_cleanup(ret); return "
            "CDD_C_ERROR_MEMORY; }\n"
            "      for(i=0; i<ret->n_%s; ++i) _rc = cdd_json_array_get_number("
            "arr, i, &ret->%s[i]);\n",
            n, n, struct_name, n, n));
      } else if (strcmp(r, "string") == 0) {
        CHECK_IO(FPRINTF_HOOK(
            fp, "      ret->%s = calloc(ret->n_%s, sizeof(char *));\n", n, n));
        CHECK_IO(FPRINTF_HOOK(
            fp,
            "      if (!ret->%s) { ret->n_%s = 0; %s_cleanup(ret); return "
            "CDD_C_ERROR_MEMORY; }\n"
            "      for(i=0; i<ret->n_%s; ++i) {\n"
            "        const char *_es = NULL;\n"
            "        _rc = cdd_json_array_get_string(arr, i, &_es);\n"
            "        if (_es) {\n"
            "          ret->%s[i] = strdup(_es);\n"
            "          if (!ret->%s[i]) { %s_cleanup(ret); return "
            "CDD_C_ERROR_MEMORY; }\n"
            "        }\n"
            "      }\n",
            n, n, struct_name, n, n, n, struct_name));
      } else {
        /* Object array */
        {
          const char *tn = NULL;
          cdd_c_error_t rc_ref;
          int io_rc;
          rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          io_rc = FPRINTF_HOOK(
              fp,
              "      ret->%s = calloc(ret->n_%s, sizeof(struct %s*));\n"
              "      if (!ret->%s) { ret->n_%s = 0; %s_cleanup(ret); return "
              "CDD_C_ERROR_MEMORY; }\n",
              n, n, tn, n, n, struct_name);
          CHECK_IO(io_rc);
        }
        CHECK_IO(FPRINTF_HOOK(fp, "      for(i=0; i<ret->n_%s; ++i) {\n", n));
        {
          const char *tn = NULL;
          cdd_c_error_t rc_ref;
          int io_rc;
          rc_ref = get_type_from_ref(r, &tn);
          if (rc_ref != CDD_C_SUCCESS) {
            return rc_ref;
          }
          io_rc = FPRINTF_HOOK(
              fp,
              "        JSON_Object *_elem_obj = NULL;\n"
              "        _rc = cdd_json_array_get_object(arr, i, &_elem_obj);\n"
              "        rc = %s_from_jsonObject(_elem_obj, &ret->%s[i]);\n",
              tn, n);
          CHECK_IO(io_rc);
        }
        CHECK_IO(
            FPRINTF_HOOK(fp, "        if(rc) { %s_cleanup(ret); return rc; }\n",
                         struct_name));
        CHECK_IO(FPRINTF_HOOK(fp, "      }\n"));
      }
      CHECK_IO(FPRINTF_HOOK(fp, "    }\n  }\n"));
    }
  }

  CHECK_IO(FPRINTF_HOOK(
      fp,
      "  if (_rc != CDD_C_SUCCESS && _rc != CDD_C_ERROR_INVALID_ARGUMENT) "
      "{ %s_cleanup(ret); return _rc; }\n"
      "  *out = ret;\n  return CDD_C_SUCCESS;\n}\n",
      struct_name));

  if (config && config->guard_macro)
    CHECK_IO(FPRINTF_HOOK(fp, "#endif /* %s */\n\n", config->guard_macro));

  return rc_h;
}
