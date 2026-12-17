/**
 * @file cdd_api_ffi_arazzo.c
 * @brief Polyglot 42-language FFI binding dispatchers and Arazzo workflow APIs.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_api.h"
#include "c_cdd/memory.h"
#include "functions/parse/cst.h"
#include "functions/parse/fs.h"
#include "functions/parse/str.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_scope.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "dsl/cdd_dsl_parser.h"
#include "dsl/cdd_ffi_emit_dsl.h"
#include "functions/ffi/cdd_ffi_emit_ada.h"
#include "functions/ffi/cdd_ffi_emit_clojure.h"
#include "functions/ffi/cdd_ffi_emit_cobol.h"
#include "functions/ffi/cdd_ffi_emit_common_lisp.h"
#include "functions/ffi/cdd_ffi_emit_cpp.h"
#include "functions/ffi/cdd_ffi_emit_crystal.h"
#include "functions/ffi/cdd_ffi_emit_csharp.h"
#include "functions/ffi/cdd_ffi_emit_d.h"
#include "functions/ffi/cdd_ffi_emit_dart.h"
#include "functions/ffi/cdd_ffi_emit_delphi.h"
#include "functions/ffi/cdd_ffi_emit_elixir.h"
#include "functions/ffi/cdd_ffi_emit_erlang.h"
#include "functions/ffi/cdd_ffi_emit_fortran.h"
#include "functions/ffi/cdd_ffi_emit_fsharp.h"
#include "functions/ffi/cdd_ffi_emit_go.h"
#include "functions/ffi/cdd_ffi_emit_groovy.h"
#include "functions/ffi/cdd_ffi_emit_haskell.h"
#include "functions/ffi/cdd_ffi_emit_java.h"
#include "functions/ffi/cdd_ffi_emit_julia.h"
#include "functions/ffi/cdd_ffi_emit_kotlin.h"
#include "functions/ffi/cdd_ffi_emit_lua.h"
#include "functions/ffi/cdd_ffi_emit_matlab.h"
#include "functions/ffi/cdd_ffi_emit_napi.h"
#include "functions/ffi/cdd_ffi_emit_nim.h"
#include "functions/ffi/cdd_ffi_emit_objc.h"
#include "functions/ffi/cdd_ffi_emit_ocaml.h"
#include "functions/ffi/cdd_ffi_emit_odin.h"
#include "functions/ffi/cdd_ffi_emit_perl.h"
#include "functions/ffi/cdd_ffi_emit_php.h"
#include "functions/ffi/cdd_ffi_emit_python.h"
#include "functions/ffi/cdd_ffi_emit_r.h"
#include "functions/ffi/cdd_ffi_emit_racket.h"
#include "functions/ffi/cdd_ffi_emit_ruby.h"
#include "functions/ffi/cdd_ffi_emit_rust.h"
#include "functions/ffi/cdd_ffi_emit_scala.h"
#include "functions/ffi/cdd_ffi_emit_scheme.h"
#include "functions/ffi/cdd_ffi_emit_swift.h"
#include "functions/ffi/cdd_ffi_emit_tcl.h"
#include "functions/ffi/cdd_ffi_emit_typescript.h"
#include "functions/ffi/cdd_ffi_emit_vlang.h"
#include "functions/ffi/cdd_ffi_emit_webassembly.h"
#include "functions/ffi/cdd_ffi_emit_zig.h"
#include "functions/ffi/cdd_ffi_emit_ir_json.h"
#include "functions/ffi/cdd_ffi_ir_extractor.h"
#include "arazzo/emit/arazzo.h"
#include "arazzo/parse/arazzo.h"
#include "arazzo/parse/c2arazzo.h"
#include "openapi/parse/openapi.h"
#include "routes/emit/arazzo_cli_gen.h"
#include "routes/emit/arazzo_client_gen.h"
#include "routes/emit/arazzo_server_gen.h"
#include "routes/emit/cli_gen.h"
#include "routes/emit/client_gen.h"
#include "routes/emit/client_gui_gen.h"
#include "routes/emit/serve_json_rpc.h"
#include "routes/emit/server_gen.h"
#include "routes/parse/cli.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Function pointer type for FFI target language emitters */
typedef enum cdd_c_error (*ffi_emitter_fn_t)(
    cdd_ffi_ir_t *, const cdd_generate_bindings_config_t *);

/**
 * @brief Mapping entry from target language name/alias to its FFI emitter.
 */
struct FfiEmitterEntry {
  const char *name;      /**< Primary target language identifier */
  const char *alias;     /**< Optional secondary alias identifier */
  ffi_emitter_fn_t emit; /**< Emitter callback function */
};

/** @brief Static registry of supported FFI target language emitters */
static const struct FfiEmitterEntry EMITTERS[] = {
    {"python", NULL, cdd_ffi_emit_python},
    {"rust", NULL, cdd_ffi_emit_rust},
    {"csharp", NULL, cdd_ffi_emit_csharp},
    {"typescript", NULL, cdd_ffi_emit_typescript},
    {"napi", NULL, cdd_ffi_emit_napi},
    {"java", NULL, cdd_ffi_emit_java},
    {"cpp", NULL, cdd_ffi_emit_cpp},
    {"go", NULL, cdd_ffi_emit_go},
    {"swift", NULL, cdd_ffi_emit_swift},
    {"dart", NULL, cdd_ffi_emit_dart},
    {"ruby", NULL, cdd_ffi_emit_ruby},
    {"kotlin", NULL, cdd_ffi_emit_kotlin},
    {"php", NULL, cdd_ffi_emit_php},
    {"lua", NULL, cdd_ffi_emit_lua},
    {"zig", NULL, cdd_ffi_emit_zig},
    {"odin", NULL, cdd_ffi_emit_odin},
    {"julia", NULL, cdd_ffi_emit_julia},
    {"r", NULL, cdd_ffi_emit_r},
    {"matlab", NULL, cdd_ffi_emit_matlab},
    {"haskell", NULL, cdd_ffi_emit_haskell},
    {"ocaml", NULL, cdd_ffi_emit_ocaml},
    {"elixir", NULL, cdd_ffi_emit_elixir},
    {"erlang", NULL, cdd_ffi_emit_erlang},
    {"common_lisp", NULL, cdd_ffi_emit_common_lisp},
    {"racket", NULL, cdd_ffi_emit_racket},
    {"scheme", NULL, cdd_ffi_emit_scheme},
    {"scala", NULL, cdd_ffi_emit_scala},
    {"fsharp", NULL, cdd_ffi_emit_fsharp},
    {"clojure", NULL, cdd_ffi_emit_clojure},
    {"groovy", NULL, cdd_ffi_emit_groovy},
    {"webassembly", "wasm", cdd_ffi_emit_webassembly},
    {"nim", NULL, cdd_ffi_emit_nim},
    {"vlang", NULL, cdd_ffi_emit_vlang},
    {"dlang", "d", cdd_ffi_emit_d},
    {"perl", NULL, cdd_ffi_emit_perl},
    {"tcl", NULL, cdd_ffi_emit_tcl},
    {"fortran", NULL, cdd_ffi_emit_fortran},
    {"cobol", "cbl", cdd_ffi_emit_cobol},
    {"delphi", "pascal", cdd_ffi_emit_delphi},
    {"ada", NULL, cdd_ffi_emit_ada},
    {"objc", "objective-c", cdd_ffi_emit_objc},
    {"crystal", NULL, cdd_ffi_emit_crystal},
    {"ir", "json", cdd_ffi_emit_ir_json}};

/**
 * @brief Topologically sorts `ir` and computes target ABI struct/union layouts.
 *
 * @param[in,out] ir FFI IR to prepare for code emission.
 * @return CDD_C_SUCCESS on success, or error code on OOM/invalid IR.
 */
static NO_DISCARD cdd_c_error_t prepare_ffi_ir_for_emission(cdd_ffi_ir_t *ir) {
  cdd_ffi_abi_profile_t relaxed_abi;
  cdd_c_error_t rc;

  rc = cdd_ffi_ir_topological_sort(ir);
  if (rc != CDD_C_SUCCESS)
    return rc;

  memset(&relaxed_abi, 0, sizeof(relaxed_abi));
  relaxed_abi.kind = CDD_FFI_ABI_HOST;
  relaxed_abi.allow_unresolved_refs = 1;
  return cdd_ffi_ir_compute_layout(ir, &relaxed_abi);
}

/**
 * @brief Frees a heap-allocated `cdd_ffi_ir_t` and its contents while
 * propagating `err`.
 *
 * @param[in,out] ir Heap-allocated FFI IR pointer to free.
 * @param[in] err Primary status code to preserve.
 * @return `err` if non-zero, otherwise `cdd_ffi_ir_free` status.
 */
static NO_DISCARD cdd_c_error_t free_boxed_ffi_ir_err(cdd_ffi_ir_t *ir,
                                                      cdd_c_error_t err) {
  cdd_ffi_ir_t ir_copy = *ir;
  C_CDD_FREE(ir);
  return cdd_c_keep_err(err, cdd_ffi_ir_free(&ir_copy));
}

/**
 * @brief Parses an in-memory `.json`, `.dsl`, or C/C++ header buffer into
 * `*out_ir`.
 *
 * @param[in] config Binding generation configuration.
 * @param[in] file_content Null-terminated source buffer.
 * @param[out] out_ir Output pointer receiving the allocated `cdd_ffi_ir_t`.
 * @return `CDD_C_SUCCESS` on success, or an error code on failure.
 */
static NO_DISCARD cdd_c_error_t
load_ffi_ir_from_buffer(const cdd_generate_bindings_config_t *config,
                        const char *file_content, cdd_ffi_ir_t **out_ir) {
  size_t len = strlen(config->input);
  if (len > 5 && strcmp(config->input + len - 5, ".json") == 0) {
    return cdd_ffi_ir_from_json(file_content, out_ir);
  }
  if (len > 4 && strcmp(config->input + len - 4, ".dsl") == 0) {
    cdd_dsl_token_list_t tokens;
    cdd_c_error_t rc = cdd_dsl_tokenize(file_content, &tokens);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_dsl_parse(&tokens, out_ir);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_dsl_token_list_free(&tokens));
    }
    return cdd_dsl_token_list_free(&tokens);
  }
  return cdd_ffi_ir_extract_exports(config->input, file_content, config,
                                    out_ir);
}

/**
 * @brief Dispatches comma-separated `config->target_langs` tokens across
 * `EMITTERS[]` and `"dsl"`, rejecting unknown tokens with
 * `CDD_C_ERROR_NOT_FOUND`.
 *
 * @param[in,out] ir Prepared FFI IR structure.
 * @param[in] config Binding generation configuration (with non-empty
 * `target_langs`).
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on empty
 * token, CDD_C_ERROR_NOT_FOUND on unknown language, or emitter error code.
 */
static NO_DISCARD cdd_c_error_t dispatch_ffi_emitters(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config) {
  const char *cur = config->target_langs;
  cdd_c_error_t rc;

  for (;;) {
    const char *comma;
    const char *tok_s;
    const char *tok_e;
    size_t tok_len;
    char tok_buf[64];

    comma = strchr(cur, ',');
    tok_s = cur;
    tok_e = comma ? comma : (cur + strlen(cur));
    while (tok_s < tok_e && (*tok_s == ' ' || *tok_s == '\t'))
      tok_s++;
    while (tok_e > tok_s && (tok_e[-1] == ' ' || tok_e[-1] == '\t'))
      tok_e--;
    tok_len = (size_t)(tok_e - tok_s);
    if (tok_len == 0 || tok_len >= sizeof(tok_buf))
      return CDD_C_ERROR_INVALID_ARGUMENT;

    memcpy(tok_buf, tok_s, tok_len);
    tok_buf[tok_len] = '\0';

    if (strcmp(tok_buf, "all") == 0 || strcmp(tok_buf, "*") == 0) {
      size_t i;
      for (i = 0; i < sizeof(EMITTERS) / sizeof(EMITTERS[0]); ++i) {
        rc = EMITTERS[i].emit(ir, config);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (strcmp(tok_buf, "dsl") == 0) {
      rc = cdd_ffi_emit_dsl(ir, config);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (strcmp(tok_buf, "ocaml5") == 0 ||
               strcmp(tok_buf, "ocaml_native") == 0) {
      rc = cdd_ffi_emit_ocaml_native(ir, config);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      size_t i;
      int matched = 0;
      for (i = 0; i < sizeof(EMITTERS) / sizeof(EMITTERS[0]); ++i) {
        if (strcmp(tok_buf, EMITTERS[i].name) == 0 ||
            (EMITTERS[i].alias && strcmp(tok_buf, EMITTERS[i].alias) == 0)) {
          matched = 1;
          rc = EMITTERS[i].emit(ir, config);
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        }
      }
      if (!matched)
        return CDD_C_ERROR_NOT_FOUND;
    }

    if (!comma)
      break;
    cur = comma + 1;
    if (*cur == '\0')
      return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Generate FFI bindings directly from an IR DSL string.
 *
 * @param[in] source Input DSL source text.
 * @param[in] config Binding generation configuration parameters.
 * @return CDD_C_SUCCESS on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_generate_bindings_from_dsl(
    const char *source, const cdd_generate_bindings_config_t *config) {
  cdd_dsl_token_list_t tokens;
  cdd_ffi_ir_t *ir = NULL;
  cdd_c_error_t rc;

  if (!source || !config)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_dsl_tokenize(source, &tokens);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_dsl_parse(&tokens, &ir);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_dsl_token_list_free(&tokens));
  }

  rc = prepare_ffi_ir_for_emission(ir);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(free_boxed_ffi_ir_err(ir, rc),
                          cdd_dsl_token_list_free(&tokens));
  }
  if (config->target_langs && config->target_langs[0] != '\0') {
    rc = dispatch_ffi_emitters(ir, config);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(free_boxed_ffi_ir_err(ir, rc),
                            cdd_dsl_token_list_free(&tokens));
    }
  }
  return cdd_c_keep_err(free_boxed_ffi_ir_err(ir, CDD_C_SUCCESS),
                        cdd_dsl_token_list_free(&tokens));
}

/*
 * @brief Generate SWIG-like FFI bindings for multiple target languages.
 *
 * @param[in] config Binding generation configuration parameters.
 * @return CDD_C_SUCCESS on success, or an error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t
cdd_generate_bindings(const cdd_generate_bindings_config_t *config) {
  cdd_ffi_ir_t *ir = NULL;
  cdd_c_error_t rc;
  char *file_content = NULL;
  size_t file_size = 0;
  int is_dir = 0;

  if (!config || !config->output_dir || !config->target_langs ||
      config->target_langs[0] == '\0') {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  rc = fs_is_directory(config->input, &is_dir);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (is_dir) {
    rc = cdd_ffi_ir_extract_dir_exports(config->input, config, &ir);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  } else {
    rc = read_to_file(config->input, "rb", &file_content, &file_size);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    rc = load_ffi_ir_from_buffer(config, file_content, &ir);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(file_content);
      return rc;
    }
    C_CDD_FREE(file_content);
  }

  rc = prepare_ffi_ir_for_emission(ir);
  if (rc != CDD_C_SUCCESS) {
    return free_boxed_ffi_ir_err(ir, rc);
  }
  return free_boxed_ffi_ir_err(ir, dispatch_ffi_emitters(ir, config));
}

/**
 * @brief Optionally loads an auxiliary OpenAPI specification when readable and
 * valid.
 *
 * @param[in] openapi_input Path to the optional OpenAPI JSON file.
 * @param[out] openapi_spec Target `OpenAPI_Spec` structure.
 * @param[out] out_has_openapi Set to 1 if loaded successfully, 0 otherwise.
 * @return `CDD_C_SUCCESS`.
 */
static cdd_c_error_t
try_load_optional_openapi_spec(const char *openapi_input,
                               struct OpenAPI_Spec *openapi_spec,
                               int *out_has_openapi) {
  JSON_Value *oa_root = NULL;
  cdd_c_error_t rc = cdd_json_parse_file(openapi_input, &oa_root);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t load_rc = openapi_load_from_json(oa_root, openapi_spec);
    if (load_rc == CDD_C_SUCCESS) {
      *out_has_openapi = 1;
      return cdd_c_keep_err(load_rc, cdd_json_value_free(oa_root));
    }
    return cdd_c_keep_err(rc, cdd_json_value_free(oa_root));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Dispatches the selected Arazzo code generator (`to_sdk_cli`,
 * `to_server`, or `to_sdk`).
 *
 * @param[in] subcommand Requested Arazzo generation subcommand.
 * @param[in] arazzo_spec Loaded Arazzo specification.
 * @param[in] openapi_spec Optional companion OpenAPI specification (or `NULL`).
 * @param[in] client_cfg Output path and function-prefix configuration.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
static cdd_c_error_t
dispatch_arazzo_generator(cdd_arazzo_subcommand_t subcommand,
                          const struct Arazzo_Spec *arazzo_spec,
                          const struct OpenAPI_Spec *openapi_spec,
                          const struct OpenApiClientConfig *client_cfg) {
  if (subcommand == CDD_ARAZZO_SUBCOMMAND_TO_SDK_CLI) {
    return arazzo_cli_generate(arazzo_spec, openapi_spec, client_cfg);
  }
  if (subcommand == CDD_ARAZZO_SUBCOMMAND_TO_SERVER) {
    return arazzo_server_generate(arazzo_spec, openapi_spec, client_cfg);
  }
  if (subcommand == CDD_ARAZZO_SUBCOMMAND_TO_SDK) {
    return arazzo_client_generate(arazzo_spec, openapi_spec, client_cfg);
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Runs the requested Arazzo generator and frees loaded specs.
 *
 * @param[in] config Arazzo generation configuration.
 * @param[in,out] arazzo_spec Loaded Arazzo specification.
 * @param[in,out] openapi_spec Auxiliary OpenAPI specification buffer.
 * @param[in] has_openapi_ptr Pointer to `has_openapi` flag populated by caller.
 * @param[in,out] root Parsed Arazzo JSON root value.
 * @param[in] opt_rc Status from optional OpenAPI loader.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
static cdd_c_error_t finish_generate_from_arazzo(
    const cdd_from_arazzo_config_t *config, struct Arazzo_Spec *arazzo_spec,
    struct OpenAPI_Spec *openapi_spec, const int *has_openapi_ptr,
    JSON_Value *root, cdd_c_error_t opt_rc) {
  struct OpenApiClientConfig client_cfg;
  memset(&client_cfg, 0, sizeof(client_cfg));
  client_cfg.filename_base =
      config->output ? config->output : "generated_arazzo";
  client_cfg.func_prefix = config->func_prefix ? config->func_prefix : "api_";

  if (*has_openapi_ptr) {
    cdd_c_error_t gen_rc = dispatch_arazzo_generator(
        config->subcommand, arazzo_spec, openapi_spec, &client_cfg);
    if (gen_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          cdd_c_keep_err(cdd_c_keep_err(cdd_c_keep_err(gen_rc, opt_rc),
                                        cdd_json_value_free(root)),
                         openapi_spec_free(openapi_spec)),
          arazzo_spec_free(arazzo_spec));
    }
    return cdd_c_keep_err(
        cdd_c_keep_err(cdd_c_keep_err(opt_rc, cdd_json_value_free(root)),
                       openapi_spec_free(openapi_spec)),
        arazzo_spec_free(arazzo_spec));
  }
  {
    cdd_c_error_t gen_rc = dispatch_arazzo_generator(
        config->subcommand, arazzo_spec, NULL, &client_cfg);
    if (gen_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(cdd_c_keep_err(cdd_c_keep_err(gen_rc, opt_rc),
                                           cdd_json_value_free(root)),
                            arazzo_spec_free(arazzo_spec));
    }
    return cdd_c_keep_err(cdd_c_keep_err(opt_rc, cdd_json_value_free(root)),
                          arazzo_spec_free(arazzo_spec));
  }
}

/*
 * @brief Generate C SDK workflows, CLI workflow runner, or Backend Server
 * orchestrator from an Arazzo v1.1.0 specification.
 *
 * @param[in] config Configuration parameters for Arazzo-to-C generation.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
cdd_c_error_t cdd_generate_from_arazzo(const cdd_from_arazzo_config_t *config) {
  struct Arazzo_Spec arazzo_spec;
  struct OpenAPI_Spec openapi_spec;
  int has_openapi = 0;
  JSON_Value *root = NULL;
  cdd_c_error_t rc;

  if (!config || !config->input) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  memset(&arazzo_spec, 0, sizeof(arazzo_spec));
  memset(&openapi_spec, 0, sizeof(openapi_spec));

  rc = cdd_json_parse_file(config->input, &root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_IO, rc);
  }
  rc = arazzo_load_from_json_value(root, &arazzo_spec);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }

  if (config->openapi_input) {
    return finish_generate_from_arazzo(
        config, &arazzo_spec, &openapi_spec, &has_openapi, root,
        try_load_optional_openapi_spec(config->openapi_input, &openapi_spec,
                                       &has_openapi));
  }
  return finish_generate_from_arazzo(config, &arazzo_spec, &openapi_spec,
                                     &has_openapi, root, CDD_C_SUCCESS);
}

/*
 * @brief Extract an Arazzo v1.1.0 specification from annotated C source/header
 * files.
 *
 * @param[in] config Configuration parameters for C-to-Arazzo extraction.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
cdd_c_error_t cdd_generate_to_arazzo(const cdd_to_arazzo_config_t *config) {
  struct Arazzo_Spec spec;
  char *json = NULL;
  const char *out_path;
  cdd_c_error_t rc;

  if (!config || !config->input) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  out_path = config->output ? config->output : "arazzo.json";
  memset(&spec, 0, sizeof(spec));
  rc = arazzo_spec_init(&spec);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = c2arazzo_parse_dir(config->input, &spec);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, arazzo_spec_free(&spec));
  }
  if (config->self_uri && *config->self_uri) {
    C_CDD_FREE(spec.self_uri);
    spec.self_uri = NULL;
    rc = c_cdd_strdup(config->self_uri, &spec.self_uri);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, arazzo_spec_free(&spec));
    }
  }
  rc = arazzo_write_spec_to_json(&spec, &json);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, arazzo_spec_free(&spec));
  }
  rc = fs_write_to_file(out_path, json);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(json);
    return cdd_c_keep_err(rc, arazzo_spec_free(&spec));
  }
  C_CDD_FREE(json);
  return arazzo_spec_free(&spec);
}
