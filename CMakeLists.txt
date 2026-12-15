cmake_minimum_required(VERSION 3.15...4.0)

project(c_cdd VERSION 0.0.5 LANGUAGES C)

string(COMPARE EQUAL "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}" C_CDD_IS_TOP_LEVEL)

# ==============================================================================
# 1. Build System Options
# ==============================================================================
set(_c_cdd_is_dos FALSE)
if(CMAKE_SYSTEM_NAME STREQUAL "DOS")
    set(_c_cdd_is_dos TRUE)
endif()

option(CDD_C_TRANSFORMER_ONLY "Build only standalone CST/AST transformer library and CLI" ${_c_cdd_is_dos})
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)

set(_c_cdd_default_tests OFF)
if(C_CDD_IS_TOP_LEVEL)
    if(CDD_C_TRANSFORMER_ONLY)
        if(BUILD_TESTING)
            set(_c_cdd_default_tests ON)
        endif()
    elseif(NOT DEFINED BUILD_TESTING OR BUILD_TESTING)
        set(_c_cdd_default_tests ON)
    endif()
endif()
unset(_c_cdd_is_dos)

option(C_CDD_BUILD_TESTS "Build cdd-c test suite" ${_c_cdd_default_tests})
option(BUILD_TESTING_c_cdd "Build cdd-c test suite" ${C_CDD_BUILD_TESTS})
unset(_c_cdd_default_tests)

set(C_CDD_ENABLE_TESTS FALSE)
if(C_CDD_IS_TOP_LEVEL AND C_CDD_BUILD_TESTS AND BUILD_TESTING_c_cdd)
    if(NOT DEFINED BUILD_TESTING OR BUILD_TESTING)
        set(C_CDD_ENABLE_TESTS TRUE)
    endif()
endif()

option(ENABLE_COVERAGE "Enable coverage reporting" OFF)
option(C_CDD_COVERAGE "Enable coverage reporting" ${ENABLE_COVERAGE})
option(C_CDD_USE_ASAN "Enable AddressSanitizer" OFF)
option(C_CDD_USE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(C_CDD_INSTALL "Generate install and CMake package export rules" ON)
option(C_CDD_LTO "Enable Link-Time Optimization (LTO)" OFF)
option(C_CDD_ENABLE_LTO "Enable Link-Time Optimization (LTO)" OFF)

set(C_CDD_CRT_LINKAGE "Shared" CACHE STRING "MSVC CRT Linkage: Shared or Static")
set_property(CACHE C_CDD_CRT_LINKAGE PROPERTY STRINGS "Shared" "Static")

set(C_CDD_CHARSET "Unicode" CACHE STRING "Charset to use: Unicode, ANSI, or MBCS")
set_property(CACHE C_CDD_CHARSET PROPERTY STRINGS "Unicode" "ANSI" "MBCS")

if(CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
    set(_c_cdd_default_threading "Single-threaded")
else()
    set(_c_cdd_default_threading "Multi-threaded")
endif()
set(C_CDD_THREADING "${_c_cdd_default_threading}" CACHE STRING "Threading: Multi-threaded or Single-threaded")
set_property(CACHE C_CDD_THREADING PROPERTY STRINGS "Multi-threaded" "Single-threaded")
unset(_c_cdd_default_threading)

set(C_CDD_MSVC_RTC "" CACHE STRING "MSVC Runtime Checks: RTC1, RTCs, RTCu, or empty")
set_property(CACHE C_CDD_MSVC_RTC PROPERTY STRINGS "" "RTC1" "RTCs" "RTCu" "OFF")

set(CDD_SQLITE "OFF" CACHE STRING "SQLite backend mode: OFF, LINKED, or DYNAMIC")
set_property(CACHE CDD_SQLITE PROPERTY STRINGS "OFF" "LINKED" "DYNAMIC")

set(CDD_MYSQL "OFF" CACHE STRING "MySQL backend mode: OFF, LINKED, or DYNAMIC")
set_property(CACHE CDD_MYSQL PROPERTY STRINGS "OFF" "LINKED" "DYNAMIC")

# Cross-project CI matrix overrides
foreach(_ci_var CDD_CHARSET CDD_CRT_LINKAGE CDD_DEPS CDD_LTO CDD_MSVC_RTC CDD_THREADING)
    set(${_ci_var} "" CACHE STRING "c-ci matrix override for ${_ci_var}")
    mark_as_advanced(${_ci_var})
endforeach()
unset(_ci_var)

# ==============================================================================
# 2. Target-Scoped Toolchain & Dependencies
# ==============================================================================
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules")
include(CddTargetHelpers)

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

if(C_CDD_ENABLE_TESTS)
    c_cdd_fetch_dependency(greatest
        LOCAL_DIR "greatest"
        GITHUB_REPO "SamuelMarks/greatest"
        HEADER_ONLY
    )
endif()

# ==============================================================================
# 3. Generated Configuration Header & Subdirectories
# ==============================================================================
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/config.h.in"
    "${PROJECT_BINARY_DIR}/src/${PROJECT_NAME}Config.h"
)

add_subdirectory("src")

if(C_CDD_ENABLE_TESTS)
    find_program(MEMORYCHECK_COMMAND NAMES valgrind)
    set(MEMORYCHECK_COMMAND_OPTIONS "--leak-check=full --error-exitcode=1" CACHE STRING "Valgrind options for CTest memcheck")
    mark_as_advanced(MEMORYCHECK_COMMAND MEMORYCHECK_COMMAND_OPTIONS)
    include(CTest)
    enable_testing()
    add_subdirectory("src/tests")
endif()

# ==============================================================================
# 4. Install & Package Configuration Rules
# ==============================================================================
if(C_CDD_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(_C_CDD_PACKAGE_FIND_DEPS "")
    get_target_property(_c_cdd_mt c_cdd_internal_flags C_CDD_MULTITHREAD)
    if(_c_cdd_mt
       AND NOT WIN32
       AND NOT EMSCRIPTEN
       AND NOT CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
        string(APPEND _C_CDD_PACKAGE_FIND_DEPS "find_dependency(Threads)\n")
    endif()
    if(TARGET c_cdd)
        get_target_property(_c_cdd_alias c_cdd ALIASED_TARGET)
        if(NOT _c_cdd_alias)
            get_target_property(_c_cdd_libs c_cdd LINK_LIBRARIES)
            if(_c_cdd_libs AND "OpenSSL::Crypto" IN_LIST _c_cdd_libs)
                string(APPEND _C_CDD_PACKAGE_FIND_DEPS "find_dependency(OpenSSL)\n")
            endif()
        endif()
    endif()

    install(
        FILES "${PROJECT_BINARY_DIR}/src/${PROJECT_NAME}Config.h"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )

    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        COMPATIBILITY SameMajorVersion
    )

    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Config.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}"
    )

    install(
        FILES
            "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}"
    )
    unset(_C_CDD_PACKAGE_FIND_DEPS)
    unset(_c_cdd_mt)
    unset(_c_cdd_alias)
    unset(_c_cdd_libs)
endif()

# ==============================================================================
# 5. Documentation (Top-Level Only)
# ==============================================================================
if(C_CDD_IS_TOP_LEVEL)
    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in"
            "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
            @ONLY
        )
        add_custom_target(doc
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/docs"
            COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            COMMENT "Generating API documentation with Doxygen"
            VERBATIM
        )
    endif()
endif()
