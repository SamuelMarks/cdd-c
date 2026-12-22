# ==============================================================================
# 1. Test Framework, Mock Suite & DRY CTest Helpers
# ==============================================================================
function(c_cdd_setup_greatest)
    c_cdd_fetch_dependency(greatest
        LOCAL_DIR "greatest"
        GITHUB_REPO "SamuelMarks/greatest"
        VCPKG_PACKAGE "greatest"
        VCPKG_TARGET "greatest::greatest"
    )
    if(TARGET greatest AND NOT TARGET greatest::greatest)
        add_library(greatest::greatest ALIAS greatest)
    endif()
endfunction()

# Shared builder for src/mocks and src/tests/mocks targets.
function(c_cdd_add_mock_suite lib_target exe_target)
    string(TOUPPER "${lib_target}" _lib_upper)

    add_library("${lib_target}" STATIC
        "c_cdd_stdbool.h"
        "emit/simple.h"
        "emit/simple_json.h"
        "emit/simple.c"
        "emit/simple_json.c"
    )
    c_cdd_configure_target("${lib_target}" EXPORT_HEADER)
    target_compile_definitions("${lib_target}" PUBLIC "${_lib_upper}_STATIC_DEFINE")
    target_include_directories("${lib_target}"
        PUBLIC
            "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
            "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
        PRIVATE
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>"
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src/tests>"
    )
    target_link_libraries("${lib_target}" PUBLIC c_cdd c89stringutils)

    add_executable("${exe_target}" "parse/main.c")
    c_cdd_configure_target("${exe_target}")
    target_include_directories("${exe_target}" PRIVATE
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src/tests>"
    )
    target_link_libraries("${exe_target}" PRIVATE "${lib_target}")
endfunction()

# DRY test executable factory applying target configuration, includes, and greatest.
function(c_cdd_add_test_executable target_name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_executable("${target_name}" ${ARG_SOURCES})
    c_cdd_configure_target("${target_name}")
    target_include_directories("${target_name}" PRIVATE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "DOS")
        target_compile_definitions("${target_name}" PRIVATE GREATEST_OOM_TRACK_SLOTS=128)
    else()
        target_compile_definitions("${target_name}" PRIVATE GREATEST_OOM_TRACK_SLOTS=2048)
    endif()
    target_link_libraries("${target_name}" PRIVATE ${ARG_LIBS} greatest::greatest)
endfunction()

function(c_cdd_add_test test_name)
    cmake_parse_arguments(ARG "WILL_FAIL;NO_LOCK;DEFAULT_CWD" "FIXTURES_SETUP;FIXTURES_REQUIRED" "COMMAND;ENV" ${ARGN})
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
        set_property(TEST "${test_name}" PROPERTY RESOURCE_LOCK cdd_shared_cwd)
    endif()
    if(ARG_WILL_FAIL)
        set_property(TEST "${test_name}" PROPERTY WILL_FAIL TRUE)
    endif()
    if(ARG_FIXTURES_SETUP)
        set_property(TEST "${test_name}" PROPERTY FIXTURES_SETUP "${ARG_FIXTURES_SETUP}")
    endif()
    if(ARG_FIXTURES_REQUIRED)
        set_property(TEST "${test_name}" PROPERTY FIXTURES_REQUIRED "${ARG_FIXTURES_REQUIRED}")
    endif()
    if(_env)
        set_property(TEST "${test_name}" PROPERTY ENVIRONMENT "${_env}")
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
    c_cdd_add_test_executable(test_tf
        SOURCES "test_cdd_transform.c"
        LIBS c_cdd_transform
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "DOS" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "I86")
        target_compile_definitions(test_tf PRIVATE CDD_DOS_I86_LEAN=1)
    endif()
    c_cdd_add_test(test_tf DEFAULT_CWD NO_LOCK COMMAND test_tf)
    c_cdd_add_cli_smoke_tests(cdd-c-transform test_cdd_c_transform)
    return()
endif()

# ==============================================================================
# 3. Full Test Suite Subdirectories, Coverage Units & Test Executables
# ==============================================================================
add_subdirectory("cdd_test_helpers")
add_subdirectory("mocks")
add_subdirectory("${PROJECT_SOURCE_DIR}/src/mocks" "${CMAKE_CURRENT_BINARY_DIR}/src_mocks_build")

function(_c_cdd_register_full_test_suite)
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
    target_link_libraries(cdd_platform_cov_units
        PUBLIC c_cdd
        PRIVATE $<$<PLATFORM_ID:Windows>:crypt32;advapi32>
    )
    c_cdd_target_link_openssl(cdd_platform_cov_units
        NO_OPENSSL_SCOPE PUBLIC
        EXTRA_NO_OPENSSL_DEFS CDD_TEST_NO_OPENSSL
    )

    c_cdd_add_test(test_c_cdd_prepare_workdir
        DEFAULT_CWD
        FIXTURES_SETUP cdd_workdir_fixture
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_SOURCE_DIR}/build"
    )

    c_cdd_add_test_executable(test_c_cdd
        SOURCES
            "test_c_cdd.c"
            "c_cdd/test_safe_crt_msvc_unit.c"
            "c_cdd/test_crt_bridge_unit.c"
            "c_cdd/test_platform_crypto_and_cst_unit.c"
        LIBS
            cdd_test_helpers
            simple_mocks
            cdd_platform_cov_units
    )
    target_include_directories(test_c_cdd SYSTEM PRIVATE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/mocks>"
    )
    if(MSVC)
        target_link_options(test_c_cdd PRIVATE "/STACK:8388608")
    endif()

    set(_shard_env "CDD_C_BIN=$<TARGET_FILE:cdd-c>")
    if(greatest_SOURCE_DIR)
        list(APPEND _shard_env "FETCHCONTENT_SOURCE_DIR_GREATEST=${greatest_SOURCE_DIR}")
    endif()
    foreach(_shard RANGE 0 18)
        c_cdd_add_test("test_c_cdd_shard_${_shard}"
            FIXTURES_REQUIRED cdd_workdir_fixture
            COMMAND test_c_cdd "--shard=${_shard}/19"
            ENV ${_shard_env}
        )
    endforeach()

    c_cdd_add_test_executable(test_simple_json
        SOURCES
            "parse/test_simple_json.h"
            "parse/test_simple_json.c"
        LIBS simple_mocks
    )
    c_cdd_add_test(test_simple_json COMMAND test_simple_json)

    c_cdd_add_test_executable(test_src_mocks_unit
        SOURCES "mocks/test_src_mocks_unit.c"
        LIBS cdd_src_mocks
    )
    c_cdd_add_test(test_src_mocks_unit COMMAND test_src_mocks_unit)

    c_cdd_add_cli_smoke_tests(cdd-c test_cdd_c)
    c_cdd_add_cli_smoke_tests(cdd-c-transform test_cdd_c_transform)

    if(TARGET cdd-c-transform)
        set(_emu_encoded "")
        if(DEFINED CMAKE_CROSSCOMPILING_EMULATOR)
            string(REPLACE ";" "|" _emu_encoded "${CMAKE_CROSSCOMPILING_EMULATOR}")
        endif()
        set(_target_win32 FALSE)
        if(WIN32)
            set(_target_win32 TRUE)
        endif()
        set(_cc_fe "")
        if(DEFINED CMAKE_C_COMPILER_FRONTEND_VARIANT)
            set(_cc_fe "${CMAKE_C_COMPILER_FRONTEND_VARIANT}")
        endif()
        if(MSVC OR _cc_fe STREQUAL "MSVC")
            set(_torture_variants msvc_legacy)
            if(NOT CMAKE_C_COMPILER_ID STREQUAL "MSVC"
               OR CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL "19.28")
                list(APPEND _torture_variants msvc_c11 msvc_c17)
            endif()
            foreach(_tv IN LISTS _torture_variants)
                c_cdd_add_test("test_cdd_c_transform_torture_${_tv}"
                    DEFAULT_CWD
                    NO_LOCK
                    COMMAND "${CMAKE_COMMAND}"
                            "-DTRANSFORM_BIN=$<TARGET_FILE:cdd-c-transform>"
                            "-DTORTURE_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/transformers/torture_gnu_c23.c.in"
                            "-DWORK_DIR=${PROJECT_BINARY_DIR}/torture_test_work_${_tv}"
                            "-DTORTURE_VARIANT=${_tv}"
                            "-DINCLUDE_DIR=${PROJECT_SOURCE_DIR}/include"
                            "-DC_COMPILER=${CMAKE_C_COMPILER}"
                            "-DCOMPILER_ID=${CMAKE_C_COMPILER_ID}"
                            "-DCOMPILER_FRONTEND=${_cc_fe}"
                            "-DCOMPILER_VERSION=${CMAKE_C_COMPILER_VERSION}"
                            "-DTARGET_WIN32=${_target_win32}"
                            "-DEMULATOR=${_emu_encoded}"
                            -P "${PROJECT_SOURCE_DIR}/cmake/modules/RunTransformTortureTest.cmake"
                )
            endforeach()
        else()
            c_cdd_add_test(test_cdd_c_transform_torture
                DEFAULT_CWD
                NO_LOCK
                COMMAND "${CMAKE_COMMAND}"
                        "-DTRANSFORM_BIN=$<TARGET_FILE:cdd-c-transform>"
                        "-DTORTURE_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/transformers/torture_gnu_c23.c.in"
                        "-DWORK_DIR=${PROJECT_BINARY_DIR}/torture_test_work"
                        "-DINCLUDE_DIR=${PROJECT_SOURCE_DIR}/include"
                        "-DC_COMPILER=${CMAKE_C_COMPILER}"
                        "-DCOMPILER_ID=${CMAKE_C_COMPILER_ID}"
                        "-DCOMPILER_FRONTEND=${_cc_fe}"
                        "-DCOMPILER_VERSION=${CMAKE_C_COMPILER_VERSION}"
                        "-DTARGET_WIN32=${_target_win32}"
                        "-DEMULATOR=${_emu_encoded}"
                        -P "${PROJECT_SOURCE_DIR}/cmake/modules/RunTransformTortureTest.cmake"
            )
        endif()
    endif()

    c_cdd_add_mock_cli_tests(test_mocks mocks)
    c_cdd_add_mock_cli_tests(test_src_mocks src_mocks)
endfunction()

_c_cdd_register_full_test_suite()
