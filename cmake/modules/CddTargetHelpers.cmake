#[[.rst:
CddTargetHelpers
----------------

Target-scoped compiler, linker, sanitizer, coverage, and dependency helpers
for ``c_cdd``. All internal configuration logic executes inside functions and
stores build metadata on the ``c_cdd_internal_flags`` ``INTERFACE`` target so
that directory scope remains free of leaked helper variables.

Supported toolchains include OpenWatcom (16-bit ``I86`` and 32-bit ``I386``
MS-DOS targets), MSVC 2005 through MSVC 2026 (native Windows and Unix/Wine),
``clang-cl``, AppleClang, LLVM Clang, GCC, MinGW, Cygwin, Emscripten, and WASI.
#]]

include_guard(GLOBAL)

include(CheckCSourceCompiles)
include(CheckIPOSupported)
include(CheckSymbolExists)
include(FetchContent)
include(GenerateExportHeader)

# Touch optional cross-repository CI matrix cache variables so CMake does not
# emit unused-CLI warnings when invoked by shared c-ci workflows.
function(c_cdd_consume_ci_cli_vars)
    foreach(_var
        CDD_C_BUILD_TESTING
        CDD_C_TESTING
        cdd_c_TESTING
        CDD_DEPS
        CMAKE_CXX_COMPILER
        CMAKE_DISABLE_FIND_PACKAGE_Brotli
        CMAKE_DISABLE_FIND_PACKAGE_CURL
        CMAKE_DISABLE_FIND_PACKAGE_SQLite3
        CMAKE_DISABLE_FIND_PACKAGE_ZLIB)
        if(DEFINED ${_var})
            set(_unused "${${_var}}")
        endif()
    endforeach()
endfunction()

# Initialize c_cdd_compiler_flags and c_cdd_internal_flags INTERFACE targets,
# normalize build options, and perform target-isolated feature detection.
function(c_cdd_init_toolchain)
    c_cdd_consume_ci_cli_vars()

    if(MSVC AND CMAKE_HOST_UNIX)
        # Prevent Wine cl.exe from parsing Unix paths (-external:I/Users/...) as /U.
        set(CMAKE_INCLUDE_SYSTEM_FLAG_C "-I" PARENT_SCOPE)
    endif()

    # Strip CLI coverage flags from directory scope before FetchContent runs so
    # third-party dependencies are never instrumented into gcovr reports.
    set(_cli_had_coverage FALSE)
    if(C_CDD_IS_TOP_LEVEL
       AND "${CMAKE_C_FLAGS};${CMAKE_C_FLAGS_DEBUG}" MATCHES "(--coverage|-fprofile-arcs|-ftest-coverage)")
        set(_cli_had_coverage TRUE)
    endif()
    foreach(_flag_var
        CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
        CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL
        CMAKE_EXE_LINKER_FLAGS CMAKE_EXE_LINKER_FLAGS_DEBUG
        CMAKE_SHARED_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS_DEBUG)
        if(DEFINED ${_flag_var})
            set(_val "${${_flag_var}}")
            string(REGEX REPLACE "(--coverage|-fprofile-arcs|-ftest-coverage)" "" _val "${_val}")
            set(${_flag_var} "${_val}" PARENT_SCOPE)
        endif()
    endforeach()

    # 1. Normalize character set
    set(_charset "${C_CDD_CHARSET}")
    if(NOT "${CDD_CHARSET}" STREQUAL "")
        set(_charset "${CDD_CHARSET}")
    endif()
    string(TOUPPER "${_charset}" _charset_upper)
    if(_charset_upper STREQUAL "UNICODE")
        set(_charset "UNICODE")
    elseif(_charset_upper MATCHES "^(ANSI|MBCS)$")
        set(_charset "ANSI")
    else()
        message(FATAL_ERROR "Invalid C_CDD_CHARSET='${_charset}'. Expected Unicode, ANSI, or MBCS.")
    endif()

    # 2. Normalize threading mode
    set(_threading "${C_CDD_THREADING}")
    if(NOT "${CDD_THREADING}" STREQUAL "")
        set(_threading "${CDD_THREADING}")
    endif()
    string(TOUPPER "${_threading}" _threading_upper)
    if(_threading_upper MATCHES "^(MULTI|MULTI-THREADED|MULTITHREADED|ON|TRUE|1)$")
        set(_multithread TRUE)
    elseif(_threading_upper MATCHES "^(SINGLE|SINGLE-THREADED|SINGLETHREADED|OFF|FALSE|0)$")
        set(_multithread FALSE)
    else()
        message(FATAL_ERROR "Invalid C_CDD_THREADING='${_threading}'. Expected Multi-threaded or Single-threaded.")
    endif()

    # 3. Normalize MSVC CRT linkage & Runtime Checks (MSVC 2005 .. MSVC 2026)
    set(_crt "${C_CDD_CRT_LINKAGE}")
    if(NOT "${CDD_CRT_LINKAGE}" STREQUAL "")
        set(_crt "${CDD_CRT_LINKAGE}")
    endif()
    set(_msvc_runtime "")
    if(MSVC)
        if(DEFINED CMAKE_MSVC_RUNTIME_LIBRARY AND NOT "${CMAKE_MSVC_RUNTIME_LIBRARY}" STREQUAL "")
            set(_msvc_runtime "${CMAKE_MSVC_RUNTIME_LIBRARY}")
        else()
            string(TOUPPER "${_crt}" _crt_upper)
            if(_crt_upper MATCHES "^(STATIC|MT)$")
                set(_msvc_runtime "MultiThreaded$<$<CONFIG:Debug>:Debug>")
            elseif(_crt_upper STREQUAL "MTD")
                set(_msvc_runtime "MultiThreadedDebug")
            elseif(_crt_upper MATCHES "^(SHARED|MD)$")
                set(_msvc_runtime "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
            elseif(_crt_upper STREQUAL "MDD")
                set(_msvc_runtime "MultiThreadedDebugDLL")
            else()
                message(FATAL_ERROR "Invalid C_CDD_CRT_LINKAGE='${_crt}'. Expected Shared or Static.")
            endif()
        endif()
    endif()

    set(_rtc "${C_CDD_MSVC_RTC}")
    if(NOT "${CDD_MSVC_RTC}" STREQUAL "")
        set(_rtc "${CDD_MSVC_RTC}")
    endif()
    set(_rtc_flag "")
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND NOT "${_rtc}" STREQUAL "")
        string(TOUPPER "${_rtc}" _rtc_upper)
        if(_rtc_upper MATCHES "^(OFF|NONE)$")
            set(_rtc_flag "")
        elseif(_rtc_upper MATCHES "^(/?RTC1|1)$")
            set(_rtc_flag "/RTC1")
        elseif(_rtc_upper MATCHES "^(/?RTCS|S)$")
            set(_rtc_flag "/RTCs")
        elseif(_rtc_upper MATCHES "^(/?RTCU|U)$")
            set(_rtc_flag "/RTCu")
        else()
            message(FATAL_ERROR "Invalid C_CDD_MSVC_RTC='${_rtc}'. Expected RTC1, RTCs, RTCu, or empty.")
        endif()
    endif()

    if(MSVC AND C_CDD_IS_TOP_LEVEL AND NOT "${_rtc_flag}" STREQUAL "")
        foreach(_cfg_var
            CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
            CMAKE_C_FLAGS_MINSIZEREL CMAKE_C_FLAGS_RELWITHDEBINFO)
            if(DEFINED ${_cfg_var})
                set(_val "${${_cfg_var}}")
                string(REGEX REPLACE "[/-](O(1|2|x|b1|b2)|RTC[1suc]+|GL)" "" _val "${_val}")
                set(${_cfg_var} "${_val}" PARENT_SCOPE)
            endif()
        endforeach()
    endif()

    # 4. Detect 16-bit OpenWatcom MS-DOS target & enforce uniform Large Memory Model (-ml)
    set(_is_watcom_16 FALSE)
    if(CMAKE_C_COMPILER_ID MATCHES "Watcom")
        get_filename_component(_ow_cc "${CMAKE_C_COMPILER}" NAME)
        if(_ow_cc MATCHES "^wcl(\\.exe)?$"
           OR CMAKE_SYSTEM_PROCESSOR STREQUAL "I86"
           OR CMAKE_SIZEOF_VOID_P EQUAL 2)
            set(_is_watcom_16 TRUE)
        endif()
    endif()

    if(C_CDD_IS_TOP_LEVEL AND _is_watcom_16)
        set(_ow_cflags "${CMAKE_C_FLAGS}")
        string(REGEX REPLACE "(^| )-m[smch]( |$)" "\\1-ml\\2" _ow_cflags "${_ow_cflags}")
        string(REGEX REPLACE "(^| )-m[smch]( |$)" "\\1-ml\\2" _ow_cflags "${_ow_cflags}")
        if(NOT _ow_cflags MATCHES "(^| )-m[lh]( |$)")
            string(APPEND _ow_cflags " -ml")
        endif()
        # Strip -zc: under 16-bit -ml -zm, -zc places string literals in module_TEXT
        # while CS loads from func_TEXT, breaking near CS-relative literal addressing.
        string(REGEX REPLACE "(^| )-zc( |$)" "\\1\\2" _ow_cflags "${_ow_cflags}")
        string(REGEX REPLACE "(^| )-zc( |$)" "\\1\\2" _ow_cflags "${_ow_cflags}")
        string(REGEX REPLACE "(^| )-zt=[0-9]+( |$)" "\\1-zt=8\\2" _ow_cflags "${_ow_cflags}")
        set(CMAKE_C_FLAGS "${_ow_cflags}" PARENT_SCOPE)

        set(_ow_dbg "${CMAKE_C_FLAGS_DEBUG}")
        string(REPLACE "-d2" "-d0" _ow_dbg "${_ow_dbg}")
        string(REPLACE "-od" "-os" _ow_dbg "${_ow_dbg}")
        set(CMAKE_C_FLAGS_DEBUG "${_ow_dbg}" PARENT_SCOPE)

        set(_ow_ld_dbg "${CMAKE_EXE_LINKER_FLAGS_DEBUG}")
        string(REPLACE "debug all" "" _ow_ld_dbg "${_ow_ld_dbg}")
        set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${_ow_ld_dbg}" PARENT_SCOPE)
    endif()

    # 5. Pre-seed FetchContent cache hints for c89stringutils and c-fs
    if(APPLE)
        set(C89STRINGUTILS_STRERROR_R_CHAR_P OFF CACHE BOOL "" FORCE)
    elseif(NOT MSVC AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom")
        set(C89STRINGUTILS_HAVE_ASPRINTF OFF CACHE BOOL "" FORCE)
        set(C89STRINGUTILS_HAVE_VASPRINTF OFF CACHE BOOL "" FORCE)
        set(C89STRINGUTILS_HAVE_STRCASESTR OFF CACHE BOOL "" FORCE)
        if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "WASI" OR CMAKE_SYSTEM_NAME MATCHES "BSD|DragonFly")
            set(C89STRINGUTILS_STRERROR_R_CHAR_P OFF CACHE BOOL "" FORCE)
        endif()
    endif()

    set(CFS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CFS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(CFS_INSTALL OFF CACHE BOOL "" FORCE)
    set(CFS_CHARSET "${_charset}" CACHE STRING "" FORCE)
    if(_multithread)
        set(CFS_THREADING "Multi-threaded" CACHE STRING "" FORCE)
    else()
        set(CFS_THREADING "Single-threaded" CACHE STRING "" FORCE)
    endif()
    if(MSVC)
        set(CFS_CRT_LINKAGE "${_crt}" CACHE STRING "" FORCE)
        set(CFS_MSVC_RTC "${_rtc}" CACHE STRING "" FORCE)
    endif()

    # 6. Check LTO / IPO support
    set(_ipo_supported FALSE)
    if((C_CDD_LTO OR C_CDD_ENABLE_LTO OR CDD_LTO OR CMAKE_INTERPROCEDURAL_OPTIMIZATION)
       AND "${_rtc_flag}" STREQUAL ""
       AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        if(MSVC AND CMAKE_HOST_UNIX)
            set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /MANIFEST:NO /INCREMENTAL:NO")
        endif()
        check_ipo_supported(RESULT _ipo_supported OUTPUT _ipo_err LANGUAGES C)
        if(NOT _ipo_supported)
            message(WARNING "LTO/IPO requested for c_cdd, but is not supported by this toolchain: ${_ipo_err}")
        endif()
    endif()

    # 7. Discover POSIX threads once (needed for multi-threaded mode and POSIX test mock_server)
    if((_multithread OR C_CDD_ENABLE_TESTS)
       AND NOT WIN32
       AND NOT EMSCRIPTEN
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set(THREADS_PREFER_PTHREAD_FLAG ON)
        find_package(Threads QUIET)
    endif()

    # 8. Create exported and build-internal INTERFACE flag targets
    add_library(c_cdd_compiler_flags INTERFACE)
    add_library(c_cdd::compiler_flags ALIAS c_cdd_compiler_flags)
    add_library(c_cdd_internal_flags INTERFACE)

    set(_is_msvc_fe FALSE)
    set(_is_gnu_fe FALSE)
    if(MSVC OR CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(_is_msvc_fe TRUE)
    elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang|ARMClang|LCC)$")
        set(_is_gnu_fe TRUE)
    endif()

    if(_is_msvc_fe)
        target_compile_options(c_cdd_internal_flags INTERFACE
            /W4
            /Gy
            $<$<BOOL:${C_CDD_IS_TOP_LEVEL}>:/WX>
        )
        if(NOT "${_rtc_flag}" STREQUAL "")
            target_compile_options(c_cdd_internal_flags INTERFACE /Od "${_rtc_flag}")
        endif()
        if(MSVC AND MSVC_VERSION LESS 1800)
            target_include_directories(c_cdd_internal_flags SYSTEM INTERFACE
                "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include/msvc>"
            )
        endif()
        if(MSVC AND CMAKE_HOST_UNIX)
            target_link_options(c_cdd_internal_flags INTERFACE /MANIFEST:NO /INCREMENTAL:NO)
        endif()
    elseif(_is_gnu_fe)
        target_compile_options(c_cdd_internal_flags INTERFACE
            -fno-common
            -Wall
            -Wextra
            -Wformat=2
            -Wcast-align
            -Wcast-qual
            -Wpointer-arith
            -Wmissing-prototypes
            -Wstrict-prototypes
            -Wmissing-declarations
            -Wold-style-definition
            -Wdeclaration-after-statement
            -Wunused-result
            -pedantic
            $<$<BOOL:${C_CDD_IS_TOP_LEVEL}>:-Werror>
        )
    elseif(CMAKE_C_COMPILER_ID MATCHES "Watcom")
        if(_is_watcom_16)
            target_compile_options(c_cdd_internal_flags INTERFACE -ml -os -d0 -zm -zt=8)
        else()
            target_compile_options(c_cdd_internal_flags INTERFACE -zm -zc)
        endif()
        target_compile_definitions(c_cdd_internal_flags INTERFACE __inline__=__inline)
    endif()

    # Platform definitions & isolated asprintf check
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        target_compile_definitions(c_cdd_internal_flags INTERFACE
            _WASI_EMULATED_GETPID
            _WASI_EMULATED_SIGNAL
            _WASI_EMULATED_PROCESS_CLOCKS
        )
        target_compile_options(c_cdd_internal_flags INTERFACE -ffunction-sections -fdata-sections)
        target_link_options(c_cdd_internal_flags INTERFACE
            -lwasi-emulated-getpid
            -lwasi-emulated-signal
            -lwasi-emulated-process-clocks
            -Wl,--gc-sections
        )
    elseif(EMSCRIPTEN)
        target_link_options(c_cdd_internal_flags INTERFACE
            "-sALLOW_MEMORY_GROWTH=1"
            "-sSTACK_SIZE=524288"
            "-sNODERAWFS=1"
        )
    endif()

    set(_platform_defs "")
    if(APPLE)
        list(APPEND _platform_defs _DARWIN_C_SOURCE _POSIX_C_SOURCE=200809L)
    elseif(NOT WIN32 AND NOT MSVC AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom" AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        check_c_source_compiles("
            #if defined(__linux__) || defined(__linux)
            # include <features.h>
            #endif
            #if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 20))
            #error glibc >= 2.20
            #endif
            int main(void) { return 0; }
        " C_CDD_USE_BSD_SOURCE)
        if(C_CDD_USE_BSD_SOURCE)
            list(APPEND _platform_defs _BSD_SOURCE _POSIX_C_SOURCE=200809L)
        else()
            list(APPEND _platform_defs _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
        endif()
    endif()

    if(_platform_defs)
        target_compile_definitions(c_cdd_internal_flags INTERFACE ${_platform_defs})
    endif()

    if(NOT MSVC AND NOT WIN32 AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom" AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set(CMAKE_REQUIRED_DEFINITIONS "")
        foreach(_def IN LISTS _platform_defs)
            list(APPEND CMAKE_REQUIRED_DEFINITIONS "-D${_def}")
        endforeach()
        check_symbol_exists("asprintf" "stdio.h" C_CDD_HAVE_ASPRINTF)
        if(C_CDD_HAVE_ASPRINTF)
            target_compile_definitions(c_cdd_internal_flags INTERFACE HAVE_ASPRINTF)
        endif()
    endif()

    # Charset & threading definitions propagated transitively through c_cdd_internal_flags
    if(_charset STREQUAL "UNICODE")
        target_compile_definitions(c_cdd_internal_flags INTERFACE UNICODE _UNICODE C_CDD_UNICODE=1)
    elseif(WIN32)
        target_compile_definitions(c_cdd_internal_flags INTERFACE _MBCS C_CDD_ANSI=1)
    else()
        target_compile_definitions(c_cdd_internal_flags INTERFACE C_CDD_ANSI=1)
    endif()

    if(_multithread)
        target_compile_definitions(c_cdd_internal_flags INTERFACE C_CDD_MULTITHREADED=1)
        if(TARGET Threads::Threads)
            target_link_libraries(c_cdd_internal_flags INTERFACE Threads::Threads)
        endif()
    else()
        target_compile_definitions(c_cdd_internal_flags INTERFACE C_CDD_SINGLE_THREADED=1)
    endif()

    # Target-scoped coverage & gcovr assertion target
    set(_coverage_active FALSE)
    if(C_CDD_IS_TOP_LEVEL AND (ENABLE_COVERAGE OR C_CDD_COVERAGE OR _cli_had_coverage))
        set(_coverage_active TRUE)
    endif()

    set(_msvc_debug_fmt "")
    if(MSVC)
        if(ENABLE_COVERAGE OR C_CDD_COVERAGE)
            set(_msvc_debug_fmt "ProgramDatabase")
        else()
            set(_msvc_debug_fmt "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
        endif()
    endif()

    if(_coverage_active)
        if(_is_gnu_fe)
            target_compile_options(c_cdd_internal_flags INTERFACE --coverage -O0 -g)
            target_link_options(c_cdd_internal_flags INTERFACE --coverage)
            find_program(GCOVR_PATH gcovr)
            if(GCOVR_PATH)
                set(_gcovr_extra "")
                execute_process(
                    COMMAND "${GCOVR_PATH}" --help
                    OUTPUT_VARIABLE _gcovr_out
                    ERROR_VARIABLE _gcovr_err
                    RESULT_VARIABLE _gcovr_rc
                )
                if("${_gcovr_out};${_gcovr_err}" MATCHES "--gcov-suspicious-hits-threshold")
                    list(APPEND _gcovr_extra --gcov-suspicious-hits-threshold 0)
                endif()
                add_custom_target(coverage
                    COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure
                    COMMAND "${GCOVR_PATH}"
                            "${PROJECT_BINARY_DIR}"
                            -r "${PROJECT_SOURCE_DIR}"
                            --filter "${PROJECT_SOURCE_DIR}/src/"
                            --filter "${PROJECT_SOURCE_DIR}/include/"
                            --exclude "${PROJECT_SOURCE_DIR}/src/tests/"
                            --exclude "${PROJECT_SOURCE_DIR}/src/mocks/"
                            --html --html-details -o coverage.html
                            --fail-under-line 100
                            --fail-under-branch 100
                            --merge-mode-functions=separate
                            ${_gcovr_extra}
                    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
                    COMMENT "Running gcovr and asserting 100% line and branch coverage"
                )
            endif()
        elseif(MSVC)
            target_link_options(c_cdd_internal_flags INTERFACE /DEBUG)
        endif()
    endif()

    # Target-scoped sanitizers
    if(_is_gnu_fe)
        if(C_CDD_USE_ASAN)
            target_compile_options(c_cdd_internal_flags INTERFACE -fsanitize=address -fno-omit-frame-pointer -g -O1)
            target_link_options(c_cdd_internal_flags INTERFACE -fsanitize=address)
        endif()
        if(C_CDD_USE_UBSAN)
            target_compile_options(c_cdd_internal_flags INTERFACE -fsanitize=undefined -fno-omit-frame-pointer -g -O1)
            target_link_options(c_cdd_internal_flags INTERFACE -fsanitize=undefined)
        endif()
    endif()

    # Store non-transitive target properties on c_cdd_internal_flags instead of global vars
    set_target_properties(c_cdd_internal_flags PROPERTIES
        C_CDD_IPO_SUPPORTED "${_ipo_supported}"
        C_CDD_IS_WATCOM_16 "${_is_watcom_16}"
        C_CDD_MULTITHREAD "${_multithread}"
        C_CDD_MSVC_RUNTIME "${_msvc_runtime}"
        C_CDD_MSVC_DEBUG_FMT "${_msvc_debug_fmt}"
    )
endfunction()

# Apply target-scoped C89 standard, visibility, PIC, output paths, LTO, MSVC CRT,
# and optional GenerateExportHeader setup to any compiled c_cdd target.
function(c_cdd_configure_target target_name)
    if(NOT TARGET "${target_name}")
        return()
    endif()
    cmake_parse_arguments(ARG "EXPORT_HEADER" "EXPORT_BASE_NAME;EXPORT_FILE_VAR" "" ${ARGN})

    get_target_property(_tgt_type "${target_name}" TYPE)
    if(_tgt_type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()

    target_link_libraries("${target_name}" PRIVATE "$<BUILD_INTERFACE:c_cdd_internal_flags>")
    set_property(TARGET "${target_name}" PROPERTY LINKER_LANGUAGE C)

    if(NOT CMAKE_C_COMPILER_ID MATCHES "Watcom" AND "c_std_90" IN_LIST CMAKE_C_COMPILE_FEATURES)
        set_target_properties("${target_name}" PROPERTIES
            C_STANDARD 90
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
    endif()

    if(NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT (MSVC AND MSVC_VERSION LESS 1500)
       AND NOT CMAKE_GENERATOR MATCHES "Visual Studio 8 2005")
        set_property(TARGET "${target_name}" PROPERTY C_VISIBILITY_PRESET hidden)
    endif()

    if(_tgt_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|OBJECT_LIBRARY)$"
       AND NOT WIN32 AND NOT CYGWIN AND NOT MINGW
       AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set_property(TARGET "${target_name}" PROPERTY POSITION_INDEPENDENT_CODE ON)
    endif()

    if(C_CDD_IS_TOP_LEVEL)
        set_target_properties("${target_name}" PROPERTIES
            ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
            LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
            RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
        )
    endif()

    get_target_property(_ipo c_cdd_internal_flags C_CDD_IPO_SUPPORTED)
    if(_ipo)
        set_property(TARGET "${target_name}" PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()

    if(MSVC)
        get_target_property(_msvc_rt c_cdd_internal_flags C_CDD_MSVC_RUNTIME)
        if(_msvc_rt)
            set_property(TARGET "${target_name}" PROPERTY MSVC_RUNTIME_LIBRARY "${_msvc_rt}")
        endif()
        get_target_property(_msvc_dbg c_cdd_internal_flags C_CDD_MSVC_DEBUG_FMT)
        if(POLICY CMP0141 AND _msvc_dbg)
            set_property(TARGET "${target_name}" PROPERTY MSVC_DEBUG_INFORMATION_FORMAT "${_msvc_dbg}")
        endif()
    endif()

    if(ARG_EXPORT_HEADER)
        set(_base "${target_name}")
        if(ARG_EXPORT_BASE_NAME)
            set(_base "${ARG_EXPORT_BASE_NAME}")
        endif()
        set(_export_path "${CMAKE_CURRENT_BINARY_DIR}/${_base}_export.h")
        generate_export_header(
            "${target_name}"
            BASE_NAME "${_base}"
            EXPORT_FILE_NAME "${_export_path}"
        )
        if(ARG_EXPORT_FILE_VAR)
            set("${ARG_EXPORT_FILE_VAR}" "${_export_path}" PARENT_SCOPE)
        endif()
    endif()
endfunction()

# Configure third-party dependency targets (SYSTEM includes, static macro, ABI flags)
# without using directory-wide include_directories() or add_compile_definitions().
function(c_cdd_configure_external_target target_name)
    if(NOT TARGET "${target_name}")
        return()
    endif()
    get_target_property(_aliased "${target_name}" ALIASED_TARGET)
    if(_aliased)
        return()
    endif()

    cmake_parse_arguments(ARG "" "STATIC_DEFINE" "" ${ARGN})

    get_target_property(_inc "${target_name}" INTERFACE_INCLUDE_DIRECTORIES)
    if(_inc)
        set_target_properties("${target_name}" PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_inc}")
    endif()

    get_target_property(_dep_type "${target_name}" TYPE)
    get_target_property(_is_imported "${target_name}" IMPORTED)
    if(_is_imported)
        if(_dep_type STREQUAL "STATIC_LIBRARY" AND ARG_STATIC_DEFINE)
            target_compile_definitions("${target_name}" INTERFACE "${ARG_STATIC_DEFINE}")
        endif()
        return()
    endif()
    if(_dep_type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()

    if(_dep_type STREQUAL "STATIC_LIBRARY" AND ARG_STATIC_DEFINE)
        target_compile_definitions("${target_name}" PUBLIC "${ARG_STATIC_DEFINE}")
    endif()
    if(NOT WIN32 AND NOT CYGWIN AND NOT MINGW
       AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set_property(TARGET "${target_name}" PROPERTY POSITION_INDEPENDENT_CODE ON)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        target_compile_definitions("${target_name}" PRIVATE
            _WASI_EMULATED_GETPID
            _WASI_EMULATED_SIGNAL
            _WASI_EMULATED_PROCESS_CLOCKS
        )
    endif()
    get_target_property(_is_watcom_16 c_cdd_internal_flags C_CDD_IS_WATCOM_16)
    if(_is_watcom_16)
        target_compile_options("${target_name}" PRIVATE -ml -os -d0 -zm -zt=8)
    endif()
    if(MSVC)
        if(MSVC_VERSION LESS 1800)
            target_include_directories("${target_name}" SYSTEM PRIVATE
                "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include/msvc>"
            )
        endif()
        get_target_property(_msvc_rt c_cdd_internal_flags C_CDD_MSVC_RUNTIME)
        if(_msvc_rt)
            set_property(TARGET "${target_name}" PROPERTY MSVC_RUNTIME_LIBRARY "${_msvc_rt}")
        endif()
        if(CMAKE_HOST_UNIX)
            target_link_options("${target_name}" PRIVATE /MANIFEST:NO /INCREMENTAL:NO)
        endif()
    endif()
endfunction()

# Scoped function (never leaks helper variables) to declare and make available
# a dependency from vcpkg (when allowed), a local sibling checkout, or GitHub master.
function(c_cdd_fetch_dependency dep_name)
    cmake_parse_arguments(ARG "HEADER_ONLY" "LOCAL_DIR;GITHUB_REPO;VCPKG_PACKAGE;VCPKG_TARGET;STATIC_DEFINE" "" ${ARGN})

    if(NOT TARGET "${dep_name}" AND ARG_VCPKG_PACKAGE AND VCPKG_TOOLCHAIN AND NOT "${CDD_DEPS}" STREQUAL "FETCHCONTENT")
        find_package("${ARG_VCPKG_PACKAGE}" CONFIG QUIET)
        if(ARG_VCPKG_TARGET AND TARGET "${ARG_VCPKG_TARGET}" AND NOT TARGET "${dep_name}")
            add_library("${dep_name}" ALIAS "${ARG_VCPKG_TARGET}")
        endif()
    endif()

    if(NOT TARGET "${dep_name}")
        string(TOUPPER "${dep_name}" _dep_upper)
        string(REPLACE "-" "_" _dep_upper "${_dep_upper}")
        set(_local_dir "")
        if("${FETCHCONTENT_SOURCE_DIR_${_dep_upper}}" STREQUAL "" AND ARG_LOCAL_DIR)
            get_filename_component(_real_src "${PROJECT_SOURCE_DIR}" REALPATH)
            foreach(_cand
                "${PROJECT_SOURCE_DIR}/../${ARG_LOCAL_DIR}"
                "${PROJECT_SOURCE_DIR}/../../${ARG_LOCAL_DIR}"
                "${_real_src}/../${ARG_LOCAL_DIR}"
                "${_real_src}/../../${ARG_LOCAL_DIR}")
                if(EXISTS "${_cand}")
                    get_filename_component(_cand_abs "${_cand}" REALPATH)
                    if(ARG_HEADER_ONLY OR EXISTS "${_cand_abs}/CMakeLists.txt")
                        set(_local_dir "${_cand_abs}")
                        break()
                    endif()
                endif()
            endforeach()
        endif()

        if(_local_dir)
            FetchContent_Declare("${dep_name}" SOURCE_DIR "${_local_dir}")
        else()
            FetchContent_Declare(
                "${dep_name}"
                GIT_REPOSITORY "https://github.com/${ARG_GITHUB_REPO}.git"
                GIT_TAG "master"
            )
        endif()

        set(_bt_was_cached FALSE)
        if(DEFINED CACHE{BUILD_TESTING})
            set(_saved_bt "$CACHE{BUILD_TESTING}")
            set(_bt_was_cached TRUE)
        endif()

        if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
            set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
        endif()
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
        set(BUILD_SHARED_LIBS OFF)

        FetchContent_MakeAvailable("${dep_name}")

        if(_bt_was_cached)
            set(BUILD_TESTING "${_saved_bt}" CACHE BOOL "" FORCE)
        else()
            unset(BUILD_TESTING CACHE)
        endif()
    endif()

    if(NOT ARG_HEADER_ONLY)
        c_cdd_configure_external_target("${dep_name}" STATIC_DEFINE "${ARG_STATIC_DEFINE}")
    endif()
endfunction()

# Discover OpenSSL::Crypto at most once without leaking OPENSSL_ROOT_DIR globally.
function(c_cdd_find_openssl)
    if(TARGET OpenSSL::Crypto
       OR WIN32
       OR EMSCRIPTEN
       OR CMAKE_SYSTEM_NAME STREQUAL "WASI"
       OR CMAKE_SYSTEM_NAME STREQUAL "DOS")
        return()
    endif()
    if(APPLE AND NOT OPENSSL_ROOT_DIR)
        foreach(_brew_prefix "/opt/homebrew/opt/openssl" "/usr/local/opt/openssl")
            if(EXISTS "${_brew_prefix}")
                set(OPENSSL_ROOT_DIR "${_brew_prefix}")
                break()
            endif()
        endforeach()
    endif()
    find_package(OpenSSL QUIET)
endfunction()

# Shared builder for src/mocks and src/tests/mocks targets (eliminating duplicate CMakeLists.txt).
function(c_cdd_add_mock_suite lib_target exe_target)
    string(TOUPPER "${lib_target}" _lib_upper)
    set(_headers
        "c_cdd_stdbool.h"
        "emit/simple.h"
        "emit/simple_json.h"
    )
    set(_sources
        "emit/simple.c"
        "emit/simple_json.c"
    )
    source_group("Header Files" FILES ${_headers})
    source_group("Source Files" FILES ${_sources})

    add_library("${lib_target}" STATIC ${_headers} ${_sources})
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
