# ==============================================================================
# 1. Test Framework & DRY CTest Helpers
# ==============================================================================
function(c_cdd_setup_greatest)
    FetchContent_GetProperties(greatest SOURCE_DIR _greatest_src_dir)
    set(_download_dir "${PROJECT_BINARY_DIR}/test_downloads")
    set(_dest_hdr "${_download_dir}/greatest.h")

    file(MAKE_DIRECTORY "${_download_dir}")
    file(READ "${_greatest_src_dir}/greatest.h" _patched)
    # Prevent MSVC C4702 unreachable-code warning from do { return; } while(cond)
    string(REPLACE "} while (greatest_info.fail_line == 0)" "} while (0)" _patched "${_patched}")

    set(_need_write TRUE)
    if(EXISTS "${_dest_hdr}")
        file(READ "${_dest_hdr}" _existing)
        if(_existing STREQUAL _patched)
            set(_need_write FALSE)
        endif()
    endif()
    if(_need_write)
        file(WRITE "${_dest_hdr}" "${_patched}")
    endif()

    add_library(c_cdd_greatest INTERFACE)
    target_include_directories(c_cdd_greatest SYSTEM INTERFACE
        "$<BUILD_INTERFACE:${_download_dir}>"
    )
endfunction()

function(c_cdd_add_test test_name)
    cmake_parse_arguments(ARG "WILL_FAIL;NO_LOCK;DEFAULT_CWD" "" "COMMAND;ENV" ${ARGN})
    if(ARG_DEFAULT_CWD)
        add_test(NAME "${test_name}" COMMAND ${ARG_COMMAND})
    else()
        add_test(NAME "${test_name}" COMMAND ${ARG_COMMAND} WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()

    set(_env ${ARG_ENV})
    if(C_CDD_USE_ASAN)
        list(APPEND _env "ASAN_OPTIONS=allocator_may_return_null=1")
    endif()

    if(NOT ARG_NO_LOCK)
        set_tests_properties("${test_name}" PROPERTIES RESOURCE_LOCK cdd_shared_cwd)
    endif()
    if(ARG_WILL_FAIL)
        set_tests_properties("${test_name}" PROPERTIES WILL_FAIL TRUE)
    endif()
    if(_env)
        set_tests_properties("${test_name}" PROPERTIES ENVIRONMENT "${_env}")
    endif()
endfunction()

function(c_cdd_add_cli_smoke_tests target_name test_prefix)
    if(NOT TARGET "${target_name}")
        return()
    endif()
    set(_no_lock "")
    if(CDD_C_TRANSFORMER_ONLY)
        set(_no_lock NO_LOCK)
    endif()
    if(NOT (CMAKE_SYSTEM_NAME STREQUAL "DOS" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "I86"))
        c_cdd_add_test("${test_prefix}_help" DEFAULT_CWD ${_no_lock} COMMAND "${target_name}" --help)
    endif()
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        c_cdd_add_test("${test_prefix}_fail" DEFAULT_CWD ${_no_lock} WILL_FAIL COMMAND "${target_name}" non_existent_command)
    endif()
endfunction()

function(c_cdd_add_mock_cli_tests test_prefix exe_target)
    c_cdd_add_test("${test_prefix}" COMMAND "${exe_target}")
    c_cdd_add_test("${test_prefix}_arg" COMMAND "${exe_target}" --foo)
    c_cdd_add_test("${test_prefix}_fail" WILL_FAIL COMMAND "${exe_target}" --fail-alloc)
endfunction()

c_cdd_setup_greatest()

# ==============================================================================
# 2. Standalone Transformer-Only Test Suite (including 16/32-bit MS-DOS)
# ==============================================================================
if(CDD_C_TRANSFORMER_ONLY)
    add_executable(test_tf "test_cdd_transform.c")
    c_cdd_configure_target(test_tf)
    target_include_directories(test_tf PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>")
    if(CMAKE_SYSTEM_NAME STREQUAL "DOS" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "I86")
        target_compile_definitions(test_tf PRIVATE CDD_DOS_I86_LEAN=1)
    endif()
    target_link_libraries(test_tf PRIVATE c_cdd_transform c_cdd_greatest)
    c_cdd_add_test(test_tf DEFAULT_CWD NO_LOCK COMMAND test_tf)

    c_cdd_add_cli_smoke_tests(cdd-c-transform test_cdd_c_transform)
    return()
endif()

# ==============================================================================
# 3. Full Test Suite Interface & Helpers
# ==============================================================================
set(_c_cdd_test_headers
    "emit/sdk_tests.h"
    "emit/test_aggregator.h"
    "emit/test_arazzo_cli_gen.h"
    "emit/test_arazzo_client_gen.h"
    "emit/test_arazzo_server_gen.h"
    "emit/test_codegen_build.h"
    "emit/test_codegen_cli.h"
    "emit/test_codegen_client_body.h"
    "emit/test_codegen_client_body_common.h"
    "emit/test_codegen_client_body_coverage.h"
    "emit/test_codegen_client_body_exhaustive.h"
    "emit/test_codegen_client_body_forms.h"
    "emit/test_codegen_client_body_headers.h"
    "emit/test_codegen_client_body_helpers.h"
    "emit/test_codegen_client_body_internals.h"
    "emit/test_codegen_client_body_io_failures.h"
    "emit/test_codegen_client_body_joined.h"
    "emit/test_codegen_client_body_media.h"
    "emit/test_codegen_client_body_mega.h"
    "emit/test_codegen_client_body_operations.h"
    "emit/test_codegen_client_body_params.h"
    "emit/test_codegen_client_body_responses.h"
    "emit/test_codegen_client_body_types.h"
    "emit/test_codegen_client_sig.h"
    "emit/test_codegen_client_sig_branches.h"
    "emit/test_codegen_client_sig_common.h"
    "emit/test_codegen_client_sig_coverage.h"
    "emit/test_codegen_client_sig_helpers.h"
    "emit/test_codegen_client_sig_media.h"
    "emit/test_codegen_client_sig_params.h"
    "emit/test_codegen_client_sig_ultra.h"
    "emit/test_codegen_defaults.h"
    "emit/test_codegen_eq.h"
    "emit/test_codegen_json.h"
    "emit/test_codegen_make.h"
    "emit/test_codegen_root_arrays.h"
    "emit/test_codegen_sdk_tests.h"
    "emit/test_codegen_security.h"
    "emit/test_codegen_struct.h"
    "emit/test_codegen_struct_common.h"
    "emit/test_codegen_struct_fields.h"
    "emit/test_codegen_struct_lifecycle.h"
    "emit/test_codegen_struct_reflect.h"
    "emit/test_codegen_struct_reflect_adv.h"
    "emit/test_codegen_struct_reflect_edges.h"
    "emit/test_codegen_types.h"
    "emit/test_codegen_url.h"
    "emit/test_codegen_url_internals.h"
    "emit/test_codegen_validation.h"
    "emit/test_diff.h"
    "emit/test_generate_build_system.h"
    "emit/test_openapi_client_gen.h"
    "emit/test_openapi_client_gen_expanded.h"
    "emit/test_openapi_client_gen_helpers.h"
    "emit/test_openapi_client_gen_mocks.h"
    "emit/test_openapi_writer.h"
    "emit/test_openapi_writer_basic.h"
    "emit/test_openapi_writer_branches.h"
    "emit/test_openapi_writer_common.h"
    "emit/test_openapi_writer_components.h"
    "emit/test_openapi_writer_coverage.h"
    "emit/test_openapi_writer_extensions.h"
    "emit/test_openapi_writer_finish.h"
    "emit/test_openapi_writer_headers.h"
    "emit/test_openapi_writer_nail.h"
    "emit/test_openapi_writer_oom.h"
    "emit/test_openapi_writer_params.h"
    "emit/test_openapi_writer_paths.h"
    "emit/test_openapi_writer_reach.h"
    "emit/test_openapi_writer_schemas.h"
    "emit/test_openapi_writer_types.h"
    "emit/test_rewriter_body.h"
    "emit/test_rewriter_body_bounds.h"
    "emit/test_rewriter_body_branches.h"
    "emit/test_rewriter_body_corner.h"
    "emit/test_rewriter_body_oom.h"
    "emit/test_rewriter_sig.h"
    "emit/test_safe_crt.h"
    "emit/test_schema2tests.h"
    "emit/test_schema_codegen.h"
    "emit/test_sync_code.h"
    "emit/test_text_patcher.h"
    "emit/test_url_utils.h"
    "ffi/test_ffi_ocaml_fortran_cobol.h"
    "parse/test_analysis.h"
    "parse/test_anonymous.h"
    "parse/test_arazzo_eval.h"
    "parse/test_arazzo_expr.h"
    "parse/test_arazzo_parser.h"
    "parse/test_arazzo_types.h"
    "parse/test_arrays_object.h"
    "parse/test_arrays_primitive.h"
    "parse/test_c2arazzo.h"
    "parse/test_c2openapi_op.h"
    "parse/test_c2openapi_schema.h"
    "parse/test_c_cdd_integration.h"
    "parse/test_c_inspector_types.h"
    "parse/test_c_mapping.h"
    "parse/test_cli_c2openapi.h"
    "parse/test_cli_c2openapi_branches.h"
    "parse/test_cli_c2openapi_coverage.h"
    "parse/test_cli_c2openapi_helpers.h"
    "parse/test_cli_c2openapi_oom.h"
    "parse/test_cli_c2openapi_reach.h"
    "parse/test_cli_parser.h"
    "parse/test_code2schema.h"
    "parse/test_code2schema_coverage.h"
    "parse/test_code2schema_internals.h"
    "parse/test_code2schema_internals_branches.h"
    "parse/test_code2schema_internals_exhaustive_p1.h"
    "parse/test_code2schema_internals_exhaustive_p2.h"
    "parse/test_code2schema_internals_exhaustive_p3.h"
    "parse/test_code2schema_internals_exhaustive_p4.h"
    "parse/test_code2schema_internals_reach.h"
    "parse/test_code2schema_internals_writers.h"
    "parse/test_crypto.h"
    "parse/test_cst_parser.h"
    "parse/test_cst_parser_branches.h"
    "parse/test_cst_parser_coverage.h"
    "parse/test_cst_parser_coverage_statements.h"
    "parse/test_cst_parser_expressions.h"
    "parse/test_dataclasses.h"
    "parse/test_declarator_parser.h"
    "parse/test_doc_parser.h"
    "parse/test_fs.h"
    "parse/test_fs_coverage.h"
    "parse/test_integration_c2openapi.h"
    "parse/test_json_from_and_to.h"
    "parse/test_openapi_callbacks_and_oom_coverage.h"
    "parse/test_openapi_components_coverage.h"
    "parse/test_openapi_copy_components.h"
    "parse/test_openapi_copy_operations.h"
    "parse/test_openapi_copy_schema.h"
    "parse/test_openapi_examples_coverage.h"
    "parse/test_openapi_find_components.h"
    "parse/test_openapi_find_coverage.h"
    "parse/test_openapi_free_and_registry.h"
    "parse/test_openapi_headers_links_coverage.h"
    "parse/test_openapi_loader.h"
    "parse/test_openapi_loader_advanced.h"
    "parse/test_openapi_loader_branches.h"
    "parse/test_openapi_loader_common.h"
    "parse/test_openapi_loader_copy_free.h"
    "parse/test_openapi_loader_coverage.h"
    "parse/test_openapi_loader_info_metadata.h"
    "parse/test_openapi_loader_inline_schemas.h"
    "parse/test_openapi_loader_media.h"
    "parse/test_openapi_loader_media_encodings.h"
    "parse/test_openapi_loader_params.h"
    "parse/test_openapi_loader_paths.h"
    "parse/test_openapi_loader_refs.h"
    "parse/test_openapi_loader_schemas.h"
    "parse/test_openapi_loader_security.h"
    "parse/test_openapi_loader_validation.h"
    "parse/test_openapi_media_coverage.h"
    "parse/test_openapi_metadata_coverage.h"
    "parse/test_openapi_oauth_coverage.h"
    "parse/test_openapi_paths_coverage.h"
    "parse/test_openapi_request_body_coverage.h"
    "parse/test_openapi_responses_coverage.h"
    "parse/test_openapi_schema_ref_coverage.h"
    "parse/test_openapi_schema_registry_coverage.h"
    "parse/test_openapi_schemas_coverage.h"
    "parse/test_openapi_uri_coverage.h"
    "parse/test_openapi_utils_coverage.h"
    "parse/test_openapi_validation_op_ids.h"
    "parse/test_openapi_validation_querystring.h"
    "parse/test_parsing.h"
    "parse/test_preprocessor_internals.h"
    "parse/test_preprocessor_internals_branches.h"
    "parse/test_preprocessor_internals_coverage.h"
    "parse/test_preprocessor_internals_directives.h"
    "parse/test_query_projection.h"
    "parse/test_refactor_api_sync.h"
    "parse/test_schema_constraints.h"
    "parse/test_schema_enum_required.h"
    "parse/test_simple_json.h"
    "parse/test_str_utils.h"
    "parse/test_tokenizer.h"
    "transformers/gnu_standardizer/test_gnu_standardizer_internals.h"
    "transformers/gnulib_template/test_gnulib_template.h"
    "transformers/msvc_port/test_multicall.h"
    "transformers/msvc_port/test_vfork_lowering.h"
    "transformers/safe_crt/test_safe_crt.h"
    "transformers/safe_crt/test_safe_crt_branches.h"
    "transformers/safe_crt/test_safe_crt_internals.h"
    "transformers/safe_crt/test_safe_crt_internals_coverage.h"
    "transformers/testable/test_testable.h"
)
source_group("test_c_cdd_lib Header Files" FILES ${_c_cdd_test_headers})

add_subdirectory("cdd_test_helpers")
add_subdirectory("mocks")
add_subdirectory("${PROJECT_SOURCE_DIR}/src/mocks" "${CMAKE_CURRENT_BINARY_DIR}/src_mocks_build")

add_library(test_c_cdd_lib INTERFACE)
add_custom_target(test_c_cdd_lib-target SOURCES ${_c_cdd_test_headers})
set_property(TARGET test_c_cdd_lib-target PROPERTY FOLDER "${CMAKE_CURRENT_SOURCE_DIR}")
unset(_c_cdd_test_headers)

target_include_directories(test_c_cdd_lib INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
)
target_include_directories(test_c_cdd_lib SYSTEM INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/mocks>"
)
target_link_libraries(test_c_cdd_lib INTERFACE
    cdd_test_helpers
    simple_mocks
    c_cdd_greatest
)

# ==============================================================================
# 4. Cross-Platform Crypto & Legacy CST Coverage Units
# ==============================================================================
add_library(cdd_platform_cov_units STATIC
    "${PROJECT_SOURCE_DIR}/src/functions/parse/crypto_wasm.c"
    "${PROJECT_SOURCE_DIR}/src/functions/parse/crypto_openssl.c"
    "${PROJECT_SOURCE_DIR}/src/functions/parse/crypto_wincrypt.c"
    "${PROJECT_SOURCE_DIR}/src/classes/parse/cdd_cst_transform.c"
)
c_cdd_configure_target(cdd_platform_cov_units)
target_compile_definitions(cdd_platform_cov_units PRIVATE
    CDD_CRYPTO_WASM_STANDALONE_TEST
    CDD_CRYPTO_OPENSSL_STANDALONE_TEST
    CDD_CRYPTO_WINCRYPT_STANDALONE_TEST
    CDD_CST_TRANSFORM_LEGACY_STANDALONE
)
target_link_libraries(cdd_platform_cov_units PUBLIC c_cdd)

c_cdd_find_openssl()
if(TARGET OpenSSL::Crypto)
    target_link_libraries(cdd_platform_cov_units PRIVATE OpenSSL::Crypto)
else()
    target_compile_definitions(cdd_platform_cov_units PUBLIC CDD_NO_OPENSSL CDD_TEST_NO_OPENSSL)
endif()
if(WIN32)
    target_link_libraries(cdd_platform_cov_units PRIVATE crypt32 advapi32)
endif()

# ==============================================================================
# 5. Test Executables & Registered CTest Targets
# ==============================================================================
add_test(
    NAME test_c_cdd_prepare_workdir
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_SOURCE_DIR}/build"
)
set_tests_properties(test_c_cdd_prepare_workdir PROPERTIES
    FIXTURES_SETUP cdd_workdir_fixture
    RESOURCE_LOCK cdd_shared_cwd
)

add_executable(test_c_cdd
    "test_c_cdd.c"
    "c_cdd/test_safe_crt_msvc_unit.c"
    "c_cdd/test_crt_bridge_unit.c"
    "c_cdd/test_platform_crypto_and_cst_unit.c"
)
c_cdd_configure_target(test_c_cdd)
target_link_libraries(test_c_cdd PRIVATE test_c_cdd_lib cdd_platform_cov_units)
if(MSVC)
    target_link_options(test_c_cdd PRIVATE "/STACK:8388608")
endif()

foreach(_cdd_shard RANGE 0 7)
    c_cdd_add_test("test_c_cdd_shard_${_cdd_shard}"
        COMMAND test_c_cdd "--shard=${_cdd_shard}/8"
        ENV "CDD_C_BIN=$<TARGET_FILE:cdd-c>"
    )
    set_tests_properties("test_c_cdd_shard_${_cdd_shard}" PROPERTIES
        FIXTURES_REQUIRED cdd_workdir_fixture
    )
endforeach()
unset(_cdd_shard)

add_executable(test_simple_json
    "parse/test_simple_json.h"
    "parse/test_simple_json.c"
)
c_cdd_configure_target(test_simple_json)
target_link_libraries(test_simple_json PRIVATE simple_mocks c_cdd_greatest)
c_cdd_add_test(test_simple_json COMMAND test_simple_json)

add_executable(test_src_mocks_unit "mocks/test_src_mocks_unit.c")
c_cdd_configure_target(test_src_mocks_unit)
target_include_directories(test_src_mocks_unit PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>")
target_link_libraries(test_src_mocks_unit PRIVATE cdd_src_mocks c_cdd_greatest)
c_cdd_add_test(test_src_mocks_unit COMMAND test_src_mocks_unit)

c_cdd_add_cli_smoke_tests(cdd-c test_cdd_c)
c_cdd_add_cli_smoke_tests(cdd-c-transform test_cdd_c_transform)

if(TARGET cdd-c-transform)
    c_cdd_add_test(test_cdd_c_transform_torture
        DEFAULT_CWD
        COMMAND "${CMAKE_COMMAND}"
                "-DTRANSFORM_BIN=$<TARGET_FILE:cdd-c-transform>"
                "-DTORTURE_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/transformers/torture_gnu_c23.c.in"
                "-DWORK_DIR=${PROJECT_BINARY_DIR}/torture_test_work"
                "-DINCLUDE_DIR=${PROJECT_SOURCE_DIR}/include"
                "-DC_COMPILER=${CMAKE_C_COMPILER}"
                "-DCOMPILER_ID=${CMAKE_C_COMPILER_ID}"
                "-DCOMPILER_FRONTEND=${CMAKE_C_COMPILER_FRONTEND_VARIANT}"
                "-DCOMPILER_VERSION=${CMAKE_C_COMPILER_VERSION}"
                "-DTARGET_WIN32=${WIN32}"
                "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
                -P "${PROJECT_SOURCE_DIR}/cmake/modules/RunTransformTortureTest.cmake"
    )
endif()

c_cdd_add_mock_cli_tests(test_mocks mocks)
c_cdd_add_mock_cli_tests(test_src_mocks src_mocks)
