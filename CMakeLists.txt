cmake_minimum_required(VERSION 3.18...4.0)

if(CMAKE_HOST_APPLE AND CMAKE_SYSTEM_NAME MATCHES "^(Windows|DOS)$")
    set(CMAKE_OSX_ARCHITECTURES "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND NOT DEFINED CMAKE_TRY_COMPILE_TARGET_TYPE)
        set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    endif()
endif()
if(NOT CMAKE_HOST_WIN32 AND CMAKE_SYSTEM_NAME STREQUAL "Windows" AND NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

project(c_cdd VERSION 0.0.5 LANGUAGES C)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules/CddTargetHelpers.cmake")

# ==============================================================================
# 1. Options, Target-Scoped Toolchain & Dependencies
# ==============================================================================
c_cdd_declare_options()
c_cdd_init_toolchain()

if(NOT CDD_C_TRANSFORMER_ONLY)
    c_cdd_fetch_dependency(cfs
        LOCAL_DIR "c-fs"
        GITHUB_REPO "SamuelMarks/c-fs"
        VCPKG_PACKAGE "cfs"
        STATIC_DEFINE "CFS_STATIC_DEFINE"
    )
endif()

c_cdd_fetch_dependency(c_str_span
    LOCAL_DIR "c-str-span"
    GITHUB_REPO "SamuelMarks/c-str-span"
    VCPKG_PACKAGE "c_str_span"
    VCPKG_TARGET "c_str_span::c_str_span"
    STATIC_DEFINE "C_STR_SPAN_STATIC_DEFINE"
)

c_cdd_fetch_dependency(c89stringutils
    LOCAL_DIR "c89stringutils"
    GITHUB_REPO "offscale/c89stringutils"
    STATIC_DEFINE "C89STRINGUTILS_STATIC_DEFINE"
)

# ==============================================================================
# 2. Generated Configuration Header, Library & Test Subdirectories
# ==============================================================================
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/config.h.in"
    "${PROJECT_BINARY_DIR}/src/${PROJECT_NAME}Config.h"
    @ONLY
)

add_subdirectory("src")

c_cdd_get_state(C_CDD_TESTS_ENABLED _c_cdd_tests_enabled)
if(_c_cdd_tests_enabled)
    if(NOT CMAKE_CROSSCOMPILING AND NOT WIN32)
        find_program(MEMORYCHECK_COMMAND NAMES valgrind)
        set(MEMORYCHECK_COMMAND_OPTIONS "--leak-check=full --error-exitcode=1"
            CACHE STRING "Valgrind options for CTest memcheck")
        mark_as_advanced(MEMORYCHECK_COMMAND MEMORYCHECK_COMMAND_OPTIONS)
    endif()
    if(NOT DEFINED BUILD_TESTING)
        set(BUILD_TESTING ON)
    endif()
    include(CTest)
    enable_testing()
    add_subdirectory("src/tests")
endif()
unset(_c_cdd_tests_enabled)

# ==============================================================================
# 3. Install, Package Export & Documentation
# ==============================================================================
c_cdd_install_package()
c_cdd_setup_docs()
