include(GNUInstallDirs)

function(_c_cdd_setup_library_and_cli)
    c_cdd_get_state(C_CDD_TESTS_ENABLED _tests_enabled)

    # ==========================================================================
    # 1. Primary Library Target (Unified across full & transformer-only modes)
    # ==========================================================================
    if(CDD_C_TRANSFORMER_ONLY)
        set(_primary_lib "c_cdd_transform")
        add_library(c_cdd_transform STATIC)
        add_library(c_cdd ALIAS c_cdd_transform)
        if(_tests_enabled)
            target_sources(c_cdd_transform PRIVATE "tests/mocks/g_fail_io_after.c")
        endif()
        target_compile_definitions(c_cdd_transform PUBLIC
            CDD_C_TRANSFORMER_ONLY=1
            C_CDD_STATIC_DEFINE
        )
    else()
        set(_primary_lib "c_cdd")
        add_library(c_cdd)
        add_library(c_cdd_transform INTERFACE)
        target_link_libraries(c_cdd_transform INTERFACE c_cdd)
    endif()

    add_library(c_cdd::c_cdd ALIAS "${_primary_lib}")
    add_library(c_cdd::c_cdd_transform ALIAS c_cdd_transform)

    # Core CST / AST Transformer Sources (shared by full & transformer-only builds)
    target_sources("${_primary_lib}" PRIVATE
        "cdd_c_error.c"
        "classes/emit/cdd_cst_emit.c"
        "classes/parse/cdd_cst_builder.c"
        "classes/parse/cdd_cst_builder_trivia.c"
        "classes/parse/cdd_cst_cfg.c"
        "classes/parse/cdd_cst_escape.c"
        "classes/parse/cdd_cst_factory.c"
        "classes/parse/cdd_cst_factory_format.c"
        "classes/parse/cdd_cst_mutate.c"
        "classes/parse/cdd_cst_mutate_splice.c"
        "classes/parse/cdd_cst_parser.c"
        "classes/parse/cdd_cst_parser_expr.c"
        "classes/parse/cdd_cst_query.c"
        "classes/parse/cdd_cst_scope.c"
        "classes/parse/cdd_cst_semantic.c"
        "classes/parse/cdd_cst_semantic_eval.c"
        "classes/parse/cdd_cst_trivia.c"
        "classes/parse/cdd_cst_type_eval.c"
        "classes/parse/cdd_lexer.c"
        "classes/parse/initializer.c"
        "classes/parse/numeric.c"
        "code_writer.c"
        "context.c"
        "functions/emit/patcher.c"
        "functions/emit/weaver.c"
        "functions/emit/weaver_attributes.c"
        "functions/parse/cst.c"
        "functions/parse/cst_match.c"
        "functions/parse/decl_hoist.c"
        "functions/parse/declarator.c"
        "functions/parse/desig_init.c"
        "functions/parse/fs.c"
        "functions/parse/fs_dir.c"
        "functions/parse/str.c"
        "functions/parse/tokenizer.c"
        "functions/parse/tokenizer_keywords.c"
        "functions/parse/tokenizer_punct.c"
        "functions/parse/vla_analyzer.c"
        "log.c"
        "routes/parse/cli_cst.c"
        "routes/parse/cli_cst_options.c"
        "routes/parse/cli_cst_runner.c"
        "transformers/c_lowering/c_lowering_anon_agg.c"
        "transformers/c_lowering/c_lowering_c11_c23.c"
        "transformers/c_lowering/c_lowering_cl_macros.c"
        "transformers/c_lowering/c_lowering_compound_lit.c"
        "transformers/c_lowering/c_lowering_const_fold.c"
        "transformers/c_lowering/c_lowering_decl_hoist.c"
        "transformers/c_lowering/c_lowering_desig_init.c"
        "transformers/c_lowering/c_lowering_inline_restrict.c"
        "transformers/c_lowering/c_lowering_legacy.c"
        "transformers/c_lowering/c_lowering_legacy_helpers.c"
        "transformers/c_lowering/c_lowering_modern.c"
        "transformers/c_lowering/c_lowering_modern_atomics.c"
        "transformers/c_lowering/c_lowering_pp_branches.c"
        "transformers/c_lowering/c_lowering_preproc_hygiene.c"
        "transformers/c_lowering/c_lowering_strbuf.c"
        "transformers/c_lowering/c_lowering_vla.c"
        "transformers/error_percolator/error_percolator.c"
        "transformers/error_percolator/error_percolator_call_sites.c"
        "transformers/extern_c/extern_c.c"
        "transformers/gnu_standardizer/gnu_standardizer.c"
        "transformers/gnu_standardizer/gnu_standardizer_asm.c"
        "transformers/gnu_standardizer/gnu_standardizer_builtins.c"
        "transformers/gnu_standardizer/gnu_standardizer_expr.c"
        "transformers/gnu_standardizer/gnu_standardizer_expr_vptr.c"
        "transformers/gnu_standardizer/gnu_standardizer_helpers.c"
        "transformers/gnu_standardizer/gnu_standardizer_ranges.c"
        "transformers/gnu_standardizer/gnu_standardizer_stmt_expr.c"
        "transformers/gnu_standardizer/gnu_standardizer_stmt_expr_helpers.c"
        "transformers/gnu_standardizer/gnu_standardizer_types.c"
        "transformers/gnu_standardizer/gnu_standardizer_types_attrs.c"
        "transformers/gnu_standardizer/gnu_standardizer_types_macros.c"
        "transformers/gnu_standardizer/gnu_standardizer_types_noreturn.c"
        "transformers/gnu_standardizer/gnu_standardizer_types_typeof.c"
        "transformers/gnu_standardizer/gnu_standardizer_unroll.c"
        "transformers/gnulib_template/autoconf_config.c"
        "transformers/gnulib_template/glibc_glh.c"
        "transformers/gnulib_template/gnulib_inh.c"
        "transformers/macros/macros.c"
        "transformers/macros/macros_pp_eval.c"
        "transformers/macros/macros_rewrite.c"
        "transformers/msvc_port/msvc_port.c"
        "transformers/msvc_port/msvc_port_float_math.c"
        "transformers/msvc_port/msvc_port_scalar_eval.c"
        "transformers/msvc_port/msvc_port_llp64_arith.c"
        "transformers/msvc_port/msvc_port_llp64_casts.c"
        "transformers/msvc_port/msvc_port_llp64_taint.c"
        "transformers/msvc_port/msvc_port_posix_calls.c"
        "transformers/msvc_port/msvc_port_posix_headers.c"
        "transformers/msvc_port/msvc_port_static_array_param.c"
        "transformers/msvc_port/msvc_port_tokens.c"
        "transformers/msvc_port/msvc_port_unused_params.c"
        "transformers/msvc_port/msvc_port_watcom_dos.c"
        "transformers/msvc_port/msvc_port_win_sdk_collisions.c"
        "transformers/msvc_port/multicall.c"
        "transformers/msvc_port/multicall_symbols.c"
        "transformers/msvc_port/vfork_lowering.c"
        "transformers/msvc_port/vfork_lowering_analyze.c"
        "transformers/safe_crt/safe_crt.c"
        "transformers/safe_crt/safe_crt_parse.c"
        "transformers/safe_crt/safe_crt_rules.c"
        "transformers/safe_crt/safe_crt_rules_conv.c"
        "transformers/safe_crt/safe_crt_rules_env.c"
        "transformers/safe_crt/safe_crt_rules_io.c"
        "transformers/safe_crt/safe_crt_rules_str.c"
        "transformers/testable/testable.c"
        "transformers/testable/testable_analyze.c"
        "transformers/testable/testable_emit.c"
    )

    c_cdd_configure_target("${_primary_lib}"
        EXPORT_HEADER
        EXPORT_BASE_NAME "c_cdd"
    )

    target_compile_definitions("${_primary_lib}" PUBLIC
        $<$<BOOL:${_tests_enabled}>:CDD_BUILD_TESTS>
    )

    target_include_directories("${_primary_lib}" PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/mocks>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    )

    target_link_libraries("${_primary_lib}"
        PUBLIC
            c_str_span
            c_cdd_compiler_flags
        PRIVATE
            c89stringutils
    )

    # ==========================================================================
    # 2. Full SDK / OpenAPI / Arazzo / FFI / Codegen Sources & Optional Backends
    # ==========================================================================
    if(NOT CDD_C_TRANSFORMER_ONLY)
        target_sources(c_cdd PRIVATE
            # Headers (for IDE target indexing)
            "../include/c_cdd/code_writer.h"
            "../include/c_cdd/context.h"
            "../include/c_cdd/json_dom.h"
            "../include/c_cdd/json_dom_ext.h"
            "../include/c_cdd/sql_meta.h"
            "../include/cdd_cst_transform.h"
            "../include/parson.h"
            "../include/routes/parse/cli_cst.h"
            "arazzo/emit/arazzo.h"
            "arazzo/parse/arazzo.h"
            "arazzo/parse/arazzo_eval.h"
            "arazzo/parse/arazzo_expr.h"
            "arazzo/parse/arazzo_parse_internal.h"
            "arazzo/parse/arazzo_types.h"
            "arazzo/parse/c2arazzo.h"
            "cdd_api.h"
            "classes/emit/cdd_cst_emit.h"
            "classes/emit/cli_struct.h"
            "classes/emit/cli_struct_internal.h"
            "classes/emit/enum.h"
            "classes/emit/form.h"
            "classes/emit/json.h"
            "classes/emit/jwt.h"
            "classes/emit/oauth2_error.h"
            "classes/emit/schema.h"
            "classes/emit/schema_codegen.h"
            "classes/emit/struct.h"
            "classes/emit/struct_internal.h"
            "classes/emit/struct_reflect_json_internal.h"
            "classes/emit/types.h"
            "classes/parse/cdd_cst_cfg.h"
            "classes/parse/cdd_cst_escape.h"
            "classes/parse/cdd_cst_mutate.h"
            "classes/parse/cdd_cst_node.h"
            "classes/parse/cdd_cst_parser.h"
            "classes/parse/cdd_cst_query.h"
            "classes/parse/cdd_cst_scope.h"
            "classes/parse/cdd_cst_semantic.h"
            "classes/parse/cdd_cst_semantic_internal.h"
            "classes/parse/cdd_cst_trivia.h"
            "classes/parse/cdd_cst_type_eval.h"
            "classes/parse/cdd_lexer.h"
            "classes/parse/cdd_serde.h"
            "classes/parse/cdd_serde_internal.h"
            "classes/parse/cdd_token.h"
            "classes/parse/cli_parser.h"
            "classes/parse/code2schema.h"
            "classes/parse/initializer.h"
            "classes/parse/inspector.h"
            "classes/parse/mapping.h"
            "classes/parse/numeric.h"
            "classes/parse/query_projection.h"
            "docstrings/parse/doc.h"
            "functions/emit/build.h"
            "functions/emit/build_system.h"
            "functions/emit/client_body.h"
            "functions/emit/client_sig.h"
            "functions/emit/codegen.h"
            "functions/emit/diff.h"
            "functions/emit/make.h"
            "functions/emit/patcher.h"
            "functions/emit/rewriter_body.h"
            "functions/emit/rewriter_sig.h"
            "functions/emit/safe_crt.h"
            "functions/emit/sync.h"
            "functions/ffi/cdd_ffi_emit_ada.h"
            "functions/ffi/cdd_ffi_emit_clojure.h"
            "functions/ffi/cdd_ffi_emit_cobol.h"
            "functions/ffi/cdd_ffi_emit_cobol_internal.h"
            "functions/ffi/cdd_ffi_emit_common.h"
            "functions/ffi/cdd_ffi_emit_common_lisp.h"
            "functions/ffi/cdd_ffi_emit_cpp.h"
            "functions/ffi/cdd_ffi_emit_crystal.h"
            "functions/ffi/cdd_ffi_emit_csharp.h"
            "functions/ffi/cdd_ffi_emit_d.h"
            "functions/ffi/cdd_ffi_emit_dart.h"
            "functions/ffi/cdd_ffi_emit_delphi.h"
            "functions/ffi/cdd_ffi_emit_elixir.h"
            "functions/ffi/cdd_ffi_emit_erlang.h"
            "functions/ffi/cdd_ffi_emit_fortran.h"
            "functions/ffi/cdd_ffi_emit_fortran_internal.h"
            "functions/ffi/cdd_ffi_emit_fsharp.h"
            "functions/ffi/cdd_ffi_emit_go.h"
            "functions/ffi/cdd_ffi_emit_groovy.h"
            "functions/ffi/cdd_ffi_emit_haskell.h"
            "functions/ffi/cdd_ffi_emit_java.h"
            "functions/ffi/cdd_ffi_emit_julia.h"
            "functions/ffi/cdd_ffi_emit_kotlin.h"
            "functions/ffi/cdd_ffi_emit_lua.h"
            "functions/ffi/cdd_ffi_emit_matlab.h"
            "functions/ffi/cdd_ffi_emit_napi.h"
            "functions/ffi/cdd_ffi_emit_nim.h"
            "functions/ffi/cdd_ffi_emit_objc.h"
            "functions/ffi/cdd_ffi_emit_ocaml.h"
            "functions/ffi/cdd_ffi_emit_ocaml5_internal.h"
            "functions/ffi/cdd_ffi_emit_ocaml_internal.h"
            "functions/ffi/cdd_ffi_emit_odin.h"
            "functions/ffi/cdd_ffi_emit_perl.h"
            "functions/ffi/cdd_ffi_emit_php.h"
            "functions/ffi/cdd_ffi_emit_python.h"
            "functions/ffi/cdd_ffi_emit_r.h"
            "functions/ffi/cdd_ffi_emit_racket.h"
            "functions/ffi/cdd_ffi_emit_ruby.h"
            "functions/ffi/cdd_ffi_emit_rust.h"
            "functions/ffi/cdd_ffi_emit_scala.h"
            "functions/ffi/cdd_ffi_emit_scheme.h"
            "functions/ffi/cdd_ffi_emit_swift.h"
            "functions/ffi/cdd_ffi_emit_tcl.h"
            "functions/ffi/cdd_ffi_emit_typescript.h"
            "functions/ffi/cdd_ffi_emit_vlang.h"
            "functions/ffi/cdd_ffi_emit_webassembly.h"
            "functions/ffi/cdd_ffi_emit_zig.h"
            "functions/ffi/cdd_ffi_ir_extractor_internal.h"
            "functions/parse/analysis.h"
            "functions/parse/audit.h"
            "functions/parse/audit_internal.h"
            "functions/parse/cmake_parser.h"
            "functions/parse/crypto_types.h"
            "functions/parse/cst.h"
            "functions/parse/db_loader.h"
            "functions/parse/decl_hoist.h"
            "functions/parse/declarator.h"
            "functions/parse/desig_init.h"
            "functions/parse/fs.h"
            "functions/parse/macro_overlay.h"
            "functions/parse/makefile_scraper.h"
            "functions/parse/orchestrator.h"
            "functions/parse/preprocessor.h"
            "functions/parse/refactor.h"
            "functions/parse/str.h"
            "functions/parse/strategy.h"
            "functions/parse/tokenizer.h"
            "functions/parse/vcpkg_integration.h"
            "functions/parse/vla_analyzer.h"
            "mocks/c_cdd_stdbool.h"
            "openapi/emit/openapi.h"
            "openapi/parse/openapi.h"
            "openapi/parse/openapi_internal.h"
            "openapi/parse/openapi_internal_components.h"
            "openapi/parse/openapi_media.h"
            "openapi/parse/openapi_schema.h"
            "openapi/parse/openapi_types.h"
            "openapi/parse/openapi_uri.h"
            "openapi/parse/openapi_validate.h"
            "routes/emit/aggregator.h"
            "routes/emit/arazzo_cli_gen.h"
            "routes/emit/arazzo_client_gen.h"
            "routes/emit/arazzo_server_gen.h"
            "routes/emit/cli_gen.h"
            "routes/emit/client_gen.h"
            "routes/emit/client_gui_gen.h"
            "routes/emit/operation.h"
            "routes/emit/security.h"
            "routes/emit/serve_json_rpc.h"
            "routes/emit/server_gen.h"
            "routes/emit/url.h"
            "routes/parse/cli.h"
            "routes/parse/cli_cst_internal.h"
            "routes/parse/sync.h"
            "tests/emit/schema2tests.h"
            "tests/emit/sdk_tests.h"
            "json_dom_internal.h"
            "transformers/c_lowering/c_lowering_legacy_internal.h"
            "transformers/c_lowering/c_lowering_modern_internal.h"
            "transformers/gnu_standardizer/gnu_standardizer_expr_internal.h"
            "transformers/gnu_standardizer/gnu_standardizer_types_internal.h"
            "transformers/gnu_standardizer/gnu_standardizer_unroll_internal.h"
            "transformers/gnulib_template/gnulib_template_internal.h"
            "transformers/macros/macros_internal.h"
            "transformers/msvc_port/msvc_port_internal.h"
            "transformers/msvc_port/multicall_internal.h"
            "transformers/msvc_port/vfork_lowering_internal.h"
            "transformers/testable/testable_internal.h"
            "win_compat_sym.h"

            # Implementation sources
            "arazzo/emit/arazzo.c"
            "arazzo/parse/arazzo.c"
            "arazzo/parse/arazzo_eval.c"
            "arazzo/parse/arazzo_expr.c"
            "arazzo/parse/arazzo_free.c"
            "arazzo/parse/arazzo_steps.c"
            "arazzo/parse/c2arazzo.c"
            "cdd_api.c"
            "cdd_api_docs.c"
            "cdd_api_ffi_arazzo.c"
            "classes/emit/cli_struct.c"
            "classes/emit/cli_struct_help.c"
            "classes/emit/cli_struct_parse.c"
            "classes/emit/cli_struct_serialize.c"
            "classes/emit/enum.c"
            "classes/emit/form.c"
            "classes/emit/json.c"
            "classes/emit/jwt.c"
            "classes/emit/oauth2_error.c"
            "classes/emit/schema.c"
            "classes/emit/schema_codegen.c"
            "classes/emit/standalone_json.c"
            "classes/emit/struct.c"
            "classes/emit/struct_fields.c"
            "classes/emit/struct_reflect_access.c"
            "classes/emit/struct_reflect_emit.c"
            "classes/emit/struct_reflect_json.c"
            "classes/emit/struct_reflect_patch_schema.c"
            "classes/emit/struct_reflect_lifecycle.c"
            "classes/emit/struct_reflect_registry.c"
            "classes/emit/struct_reflect_validate.c"
            "classes/emit/types.c"
            "classes/emit/types_array.c"
            "classes/parse/cdd_serde.c"
            "classes/parse/cdd_serde_container.c"
            "classes/parse/cdd_serde_field.c"
            "classes/parse/cdd_serde_lexer.c"
            "classes/parse/cdd_serde_sql.c"
            "classes/parse/cli_parser.c"
            "classes/parse/code2schema.c"
            "classes/parse/code2schema_defaults.c"
            "classes/parse/code2schema_enum.c"
            "classes/parse/code2schema_extras.c"
            "classes/parse/code2schema_mapper.c"
            "classes/parse/code2schema_merge.c"
            "classes/parse/code2schema_names.c"
            "classes/parse/code2schema_parser.c"
            "classes/parse/code2schema_props.c"
            "classes/parse/code2schema_unions.c"
            "classes/parse/code2schema_utils.c"
            "classes/parse/code2schema_writer.c"
            "classes/parse/inspector.c"
            "classes/parse/mapping.c"
            "classes/parse/query_projection.c"
            "docstrings/parse/doc.c"
            "docstrings/parse/doc_arazzo.c"
            "docstrings/parse/doc_operations.c"
            "docstrings/parse/doc_scanner.c"
            "docstrings/parse/doc_security.c"
            "docstrings/parse/doc_tags.c"
            "functions/dsl/cdd_dsl_parser.c"
            "functions/dsl/cdd_dsl_tokenizer.c"
            "functions/dsl/cdd_ffi_emit_dsl.c"
            "functions/emit/build.c"
            "functions/emit/build_system.c"
            "functions/emit/client_body.c"
            "functions/emit/client_body_cookie.c"
            "functions/emit/client_body_form.c"
            "functions/emit/client_body_header.c"
            "functions/emit/client_body_media.c"
            "functions/emit/client_body_multipart.c"
            "functions/emit/client_body_payload.c"
            "functions/emit/client_sig.c"
            "functions/emit/client_sig_media.c"
            "functions/emit/client_sig_param.c"
            "functions/emit/client_sig_types.c"
            "functions/emit/codegen.c"
            "functions/emit/cst_printer.c"
            "functions/emit/diff.c"
            "functions/emit/diff_generator.c"
            "functions/emit/make.c"
            "functions/emit/rewriter_body.c"
            "functions/emit/rewriter_sig.c"
            "functions/emit/safe_crt.c"
            "functions/emit/sync.c"
            "functions/ffi/cdd_ffi_emit_ada.c"
            "functions/ffi/cdd_ffi_emit_clojure.c"
            "functions/ffi/cdd_ffi_emit_cobol.c"
            "functions/ffi/cdd_ffi_emit_cobol_copybook.c"
            "functions/ffi/cdd_ffi_emit_common.c"
            "functions/ffi/cdd_ffi_emit_common_lisp.c"
            "functions/ffi/cdd_ffi_emit_cpp.c"
            "functions/ffi/cdd_ffi_emit_crystal.c"
            "functions/ffi/cdd_ffi_emit_csharp.c"
            "functions/ffi/cdd_ffi_emit_d.c"
            "functions/ffi/cdd_ffi_emit_dart.c"
            "functions/ffi/cdd_ffi_emit_delphi.c"
            "functions/ffi/cdd_ffi_emit_elixir.c"
            "functions/ffi/cdd_ffi_emit_erlang.c"
            "functions/ffi/cdd_ffi_emit_fortran.c"
            "functions/ffi/cdd_ffi_emit_fortran_types.c"
            "functions/ffi/cdd_ffi_emit_fsharp.c"
            "functions/ffi/cdd_ffi_emit_go.c"
            "functions/ffi/cdd_ffi_emit_groovy.c"
            "functions/ffi/cdd_ffi_emit_haskell.c"
            "functions/ffi/cdd_ffi_emit_ir_json.c"
            "functions/ffi/cdd_ffi_emit_java.c"
            "functions/ffi/cdd_ffi_emit_julia.c"
            "functions/ffi/cdd_ffi_emit_kotlin.c"
            "functions/ffi/cdd_ffi_emit_lua.c"
            "functions/ffi/cdd_ffi_emit_matlab.c"
            "functions/ffi/cdd_ffi_emit_napi.c"
            "functions/ffi/cdd_ffi_emit_nim.c"
            "functions/ffi/cdd_ffi_emit_objc.c"
            "functions/ffi/cdd_ffi_emit_ocaml.c"
            "functions/ffi/cdd_ffi_emit_ocaml5.c"
            "functions/ffi/cdd_ffi_emit_ocaml5_types.c"
            "functions/ffi/cdd_ffi_emit_ocaml_types.c"
            "functions/ffi/cdd_ffi_emit_odin.c"
            "functions/ffi/cdd_ffi_emit_perl.c"
            "functions/ffi/cdd_ffi_emit_php.c"
            "functions/ffi/cdd_ffi_emit_python.c"
            "functions/ffi/cdd_ffi_emit_r.c"
            "functions/ffi/cdd_ffi_emit_racket.c"
            "functions/ffi/cdd_ffi_emit_ruby.c"
            "functions/ffi/cdd_ffi_emit_rust.c"
            "functions/ffi/cdd_ffi_emit_scala.c"
            "functions/ffi/cdd_ffi_emit_scheme.c"
            "functions/ffi/cdd_ffi_emit_swift.c"
            "functions/ffi/cdd_ffi_emit_tcl.c"
            "functions/ffi/cdd_ffi_emit_typescript.c"
            "functions/ffi/cdd_ffi_emit_vlang.c"
            "functions/ffi/cdd_ffi_emit_webassembly.c"
            "functions/ffi/cdd_ffi_emit_zig.c"
            "functions/ffi/cdd_ffi_ir.c"
            "functions/ffi/cdd_ffi_ir_extractor.c"
            "functions/ffi/cdd_ffi_ir_extractor_decls.c"
            "functions/ffi/cdd_ffi_ir_extractor_includes.c"
            "functions/ffi/cdd_ffi_ir_json.c"
            "functions/ffi/cdd_ffi_ir_templates.c"
            "functions/ffi/cdd_ffi_ir_types.c"
            "functions/ffi/cdd_ffi_variadic.c"
            "functions/parse/analysis.c"
            "functions/parse/audit.c"
            "functions/parse/cmake_parser.c"
            "functions/parse/db_loader.c"
            "functions/parse/macro_evaluator.c"
            "functions/parse/macro_overlay.c"
            "functions/parse/main.c"
            "functions/parse/makefile_scraper.c"
            "functions/parse/orchestrator.c"
            "functions/parse/preprocessor.c"
            "functions/parse/preprocessor_directives.c"
            "functions/parse/preprocessor_eval.c"
            "functions/parse/refactor.c"
            "functions/parse/strategy.c"
            "functions/parse/vcpkg_integration.c"
            "json_dom.c"
            "json_dom_access.c"
            "json_dom_parse.c"
            "json_dom_patch_schema.c"
            "json_dom_query.c"
            "json_dom_serialize.c"
            "openapi/emit/openapi.c"
            "openapi/emit/openapi_components.c"
            "openapi/emit/openapi_info.c"
            "openapi/emit/openapi_parameters.c"
            "openapi/emit/openapi_paths.c"
            "openapi/emit/openapi_schemas.c"
            "openapi/parse/openapi.c"
            "openapi/parse/openapi_components.c"
            "openapi/parse/openapi_copy_components.c"
            "openapi/parse/openapi_copy_operations.c"
            "openapi/parse/openapi_copy_schema.c"
            "openapi/parse/openapi_examples.c"
            "openapi/parse/openapi_find.c"
            "openapi/parse/openapi_free.c"
            "openapi/parse/openapi_free_components.c"
            "openapi/parse/openapi_headers_links.c"
            "openapi/parse/openapi_init.c"
            "openapi/parse/openapi_media.c"
            "openapi/parse/openapi_metadata.c"
            "openapi/parse/openapi_metadata_types.c"
            "openapi/parse/openapi_parameters.c"
            "openapi/parse/openapi_paths.c"
            "openapi/parse/openapi_responses.c"
            "openapi/parse/openapi_schema_ref.c"
            "openapi/parse/openapi_schema_registry.c"
            "openapi/parse/openapi_schemas.c"
            "openapi/parse/openapi_security.c"
            "openapi/parse/openapi_uri.c"
            "openapi/parse/openapi_utils.c"
            "openapi/parse/openapi_validation.c"
            "routes/emit/aggregator.c"
            "routes/emit/arazzo_cli_gen.c"
            "routes/emit/arazzo_client_gen.c"
            "routes/emit/arazzo_server_gen.c"
            "routes/emit/cli_gen.c"
            "routes/emit/client_gen.c"
            "routes/emit/client_gen_helpers.c"
            "routes/emit/client_gen_mcp.c"
            "routes/emit/client_gen_mocks.c"
            "routes/emit/client_gen_models.c"
            "routes/emit/client_gen_operations.c"
            "routes/emit/client_gen_preamble.c"
            "routes/emit/client_gen_url_utils_c1.c"
            "routes/emit/client_gen_url_utils_c2.c"
            "routes/emit/client_gen_url_utils_h.c"
            "routes/emit/client_gui_gen.c"
            "routes/emit/operation.c"
            "routes/emit/operation_body.c"
            "routes/emit/operation_param.c"
            "routes/emit/operation_response.c"
            "routes/emit/security.c"
            "routes/emit/serve_json_rpc.c"
            "routes/emit/serve_mcp_stdio.c"
            "routes/emit/server_gen.c"
            "routes/emit/url.c"
            "routes/emit/url_path.c"
            "routes/emit/url_query.c"
            "routes/emit/url_serialization.c"
            "routes/parse/cli.c"
            "routes/parse/cli_meta.c"
            "routes/parse/cli_security.c"
            "routes/parse/sync.c"
            "routes/parse/sync_gen.c"
            "routes/parse/url.c"
            "tests/emit/schema2tests.c"
            "tests/mocks/g_fail_io_after.c"
        )

        if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME MATCHES "^(DOS|WASI)$")
            target_sources(c_cdd PRIVATE "functions/parse/crypto_wasm.c")
        elseif(WIN32)
            target_sources(c_cdd PRIVATE "functions/parse/crypto_wincrypt.c")
        elseif(APPLE)
            target_sources(c_cdd PRIVATE "functions/parse/crypto_apple.c")
        else()
            target_sources(c_cdd PRIVATE "functions/parse/crypto_openssl.c")
        endif()

        set_target_properties(c_cdd PROPERTIES
            VERSION "${PROJECT_VERSION}"
            SOVERSION "${PROJECT_VERSION_MAJOR}"
        )
        set(cdd_c_RESOLVED ON CACHE INTERNAL "Prevent c-abstract-http from re-fetching cdd-c")

        target_link_libraries(c_cdd PRIVATE
            cfs
            $<$<PLATFORM_ID:Windows>:ws2_32;crypt32;advapi32>
        )

        if(NOT WIN32 AND NOT APPLE AND NOT EMSCRIPTEN AND NOT CMAKE_SYSTEM_NAME MATCHES "^(DOS|WASI)$")
            c_cdd_target_link_openssl(c_cdd)
        endif()

        if(CDD_SQLITE STREQUAL "LINKED")
            find_package(unofficial-sqlite3 CONFIG QUIET)
            if(TARGET unofficial::sqlite3::sqlite3)
                target_link_libraries(c_cdd PRIVATE unofficial::sqlite3::sqlite3)
                target_compile_definitions(c_cdd PRIVATE USE_SQLITE_LINKED)
            else()
                find_package(SQLite3 QUIET)
                if(TARGET SQLite::SQLite3)
                    target_link_libraries(c_cdd PRIVATE SQLite::SQLite3)
                    target_compile_definitions(c_cdd PRIVATE USE_SQLITE_LINKED)
                endif()
            endif()
        elseif(CDD_SQLITE STREQUAL "DYNAMIC")
            target_compile_definitions(c_cdd PRIVATE USE_SQLITE_DYNAMIC)
        endif()

        if(CDD_MYSQL STREQUAL "LINKED")
            target_compile_definitions(c_cdd PRIVATE USE_MYSQL_LINKED)
        elseif(CDD_MYSQL STREQUAL "DYNAMIC")
            target_compile_definitions(c_cdd PRIVATE USE_MYSQL_DYNAMIC)
        endif()

        if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
            target_link_libraries(c_cdd PRIVATE ${CMAKE_DL_LIBS})
        endif()
    endif()

    # ==========================================================================
    # 3. CLI Executables & Build-Tree Export
    # ==========================================================================
    add_executable(cdd-c-transform "bin_cdd.c")
    c_cdd_configure_target(cdd-c-transform)
    target_compile_definitions(cdd-c-transform PRIVATE CDD_C_TRANSFORMER_ONLY=1)
    target_link_libraries(cdd-c-transform PRIVATE c_cdd_transform)
    set(_cli_targets cdd-c-transform)

    if(NOT CDD_C_TRANSFORMER_ONLY)
        add_executable(cdd-c "bin_cdd.c")
        c_cdd_configure_target(cdd-c)
        target_link_libraries(cdd-c PRIVATE c_cdd)
        list(APPEND _cli_targets cdd-c)
    endif()

    export(
        TARGETS ${_cli_targets}
        FILE "${PROJECT_BINARY_DIR}/cdd-c-transformTargets.cmake"
    )
endfunction()

_c_cdd_setup_library_and_cli()
