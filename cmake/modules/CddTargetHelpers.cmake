#[[.rst:
CddTargetHelpers
----------------

Target-scoped options, toolchain configuration, dependency resolution, and
package installation helpers for ``c_cdd``.

All internal logic runs inside ``function()`` scopes and persists build metadata
as properties on ``c_cdd_internal_flags`` so directory scope and the user-facing
CMake cache remain free of leaked helper variables.

Supported toolchains include:
* OpenWatcom v2 (16-bit ``I86`` and 32-bit ``I386`` MS-DOS targets, plus host builds)
* MSVC 2005 through MSVC 2026 (native Windows and Unix/Wine cross-compilation)
* ``clang-cl``, AppleClang, LLVM Clang, GCC, MinGW, Cygwin, Emscripten, and WASI
#]]

include_guard(GLOBAL)

include(CheckCSourceCompiles)
include(CheckIPOSupported)
include(CheckSymbolExists)
include(CMakePushCheckState)
include(FetchContent)
include(GenerateExportHeader)

# Determine whether c_cdd is the top-level CMake project without setting globals.
function(_c_cdd_is_top_level out_var)
    if(DEFINED PROJECT_IS_TOP_LEVEL)
        set("${out_var}" "${PROJECT_IS_TOP_LEVEL}" PARENT_SCOPE)
    else()
        string(COMPARE EQUAL "${PROJECT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}" _is_top)
        set("${out_var}" "${_is_top}" PARENT_SCOPE)
    endif()
endfunction()

# Resolve the first defined non-empty variable from ARGN (falling back to default_val),
# touching every defined candidate so CMake never emits unused-CLI warnings.
function(_c_cdd_resolve_var out_var default_val)
    set(_resolved "${default_val}")
    set(_found FALSE)
    foreach(_cand IN LISTS ARGN)
        if(DEFINED ${_cand})
            set(_val "${${_cand}}")
            if(NOT _found AND NOT "${_val}" STREQUAL "")
                set(_resolved "${_val}")
                set(_found TRUE)
            endif()
        endif()
    endforeach()
    set("${out_var}" "${_resolved}" PARENT_SCOPE)
endfunction()

# Touch optional cross-repository CI matrix CLI variables so shared c-ci workflows
# and monorepo FetchContent scripts never trigger unused-CLI warnings.
function(_c_cdd_consume_ci_cli_vars)
    foreach(_var IN ITEMS
        BUILD_TESTING_c_cdd CDD_C_BUILD_TESTING CDD_C_TESTING cdd_c_TESTING
        CDD_CHARSET CDD_CRT_LINKAGE CDD_DEPS CDD_LTO CDD_MSVC_RTC CDD_THREADING
        CODE_COVERAGE ENABLE_COVERAGE C_CDD_ENABLE_LTO C_CDD_STATIC_CRT
        TARGET_ARCH VCPKG_CRT_LINKAGE CMAKE_CXX_COMPILER
        CMAKE_DISABLE_FIND_PACKAGE_Brotli CMAKE_DISABLE_FIND_PACKAGE_CURL
        CMAKE_DISABLE_FIND_PACKAGE_SQLite3 CMAKE_DISABLE_FIND_PACKAGE_ZLIB
        FETCHCONTENT_SOURCE_DIR_AUTO-WIN-MSVC FETCHCONTENT_SOURCE_DIR_AUTO_WIN_MSVC
        FETCHCONTENT_SOURCE_DIR_C-ABSTRACT-HTTP FETCHCONTENT_SOURCE_DIR_C_ABSTRACT_HTTP
        FETCHCONTENT_SOURCE_DIR_C-ORM FETCHCONTENT_SOURCE_DIR_C_ORM
        FETCHCONTENT_SOURCE_DIR_C-STR-SPAN FETCHCONTENT_SOURCE_DIR_C_STR_SPAN
        FETCHCONTENT_SOURCE_DIR_C89STRINGUTILS FETCHCONTENT_SOURCE_DIR_GREATEST
        FETCHCONTENT_SOURCE_DIR_CDD-C FETCHCONTENT_SOURCE_DIR_CDD_C
        FETCHCONTENT_SOURCE_DIR_CFS FETCHCONTENT_SOURCE_DIR_C_FS
        FETCHCONTENT_SOURCE_DIR_PARSON)
        if(DEFINED ${_var})
            set(_ack "${${_var}}")
        endif()
    endforeach()
endfunction()

# Declare a CACHE STRING option with enumerated STRINGS metadata for CMake GUIs.
function(_c_cdd_cache_choice var_name default_val doc_str)
    set("${var_name}" "${default_val}" CACHE STRING "${doc_str}")
    set_property(CACHE "${var_name}" PROPERTY STRINGS ${ARGN})
endfunction()

# Read a build-state property stored on c_cdd_internal_flags.
function(c_cdd_get_state prop_name out_var)
    get_target_property(_val c_cdd_internal_flags "${prop_name}")
    if(_val STREQUAL "_val-NOTFOUND")
        set(_val "")
    endif()
    set("${out_var}" "${_val}" PARENT_SCOPE)
endfunction()

# Declare canonical c_cdd build options without leaking helper variables to root scope.
function(c_cdd_declare_options)
    _c_cdd_is_top_level(_is_top)

    set(_is_dos FALSE)
    if(CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set(_is_dos TRUE)
    endif()

    option(CDD_C_TRANSFORMER_ONLY "Build only standalone CST/AST transformer library and CLI" ${_is_dos})
    option(BUILD_SHARED_LIBS "Build shared libraries" OFF)

    set(_default_tests OFF)
    if(_is_top)
        _c_cdd_resolve_var(_explicit_test ""
            CDD_C_BUILD_TESTING CDD_C_TESTING cdd_c_TESTING BUILD_TESTING_c_cdd BUILD_TESTING)
        if(CDD_C_TRANSFORMER_ONLY)
            if(_explicit_test)
                set(_default_tests ON)
            endif()
        elseif("${_explicit_test}" STREQUAL "" OR _explicit_test)
            set(_default_tests ON)
        endif()
    endif()
    option(C_CDD_BUILD_TESTS "Build cdd-c test suite" ${_default_tests})

    set(_default_install OFF)
    if(_is_top AND NOT _is_dos)
        set(_default_install ON)
    endif()
    option(C_CDD_INSTALL "Generate install and CMake package export rules" ${_default_install})

    _c_cdd_resolve_var(_default_cov OFF ENABLE_COVERAGE CODE_COVERAGE)
    option(C_CDD_COVERAGE "Enable coverage reporting" ${_default_cov})

    _c_cdd_resolve_var(_default_lto OFF CDD_LTO C_CDD_ENABLE_LTO)
    option(C_CDD_LTO "Enable Link-Time Optimization (LTO)" ${_default_lto})

    option(C_CDD_USE_ASAN "Enable AddressSanitizer" OFF)
    option(C_CDD_USE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)

    set(_default_crt "Shared")
    if(C_CDD_STATIC_CRT)
        set(_default_crt "Static")
    endif()
    set(_default_threading "Multi-threaded")
    if(CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
        set(_default_threading "Single-threaded")
    endif()

    _c_cdd_cache_choice(C_CDD_CRT_LINKAGE "${_default_crt}" "MSVC CRT Linkage: Shared or Static" "Shared" "Static")
    _c_cdd_cache_choice(C_CDD_CHARSET "Unicode" "Charset to use: Unicode, ANSI, or MBCS" "Unicode" "ANSI" "MBCS")
    _c_cdd_cache_choice(C_CDD_THREADING "${_default_threading}" "Threading: Multi-threaded or Single-threaded" "Multi-threaded" "Single-threaded")
    _c_cdd_cache_choice(C_CDD_MSVC_RTC "" "MSVC Runtime Checks: RTC1, RTCs, RTCu, OFF, or empty" "" "RTC1" "RTCs" "RTCu" "OFF")
    _c_cdd_cache_choice(CDD_SQLITE "OFF" "SQLite backend mode: OFF, LINKED, or DYNAMIC" "OFF" "LINKED" "DYNAMIC")
    _c_cdd_cache_choice(CDD_MYSQL "OFF" "MySQL backend mode: OFF, LINKED, or DYNAMIC" "OFF" "LINKED" "DYNAMIC")
endfunction()

# Resolve a matching gcov command for gcovr across versioned GCC and Clang/AppleClang.
function(_c_cdd_resolve_gcov_arg out_var)
    set(_arg "")
    get_filename_component(_cc_name "${CMAKE_C_COMPILER}" NAME)
    get_filename_component(_cc_dir "${CMAKE_C_COMPILER}" DIRECTORY)

    if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND _cc_name MATCHES "gcc(-[0-9]+)")
        set(_gcov_ver "gcov${CMAKE_MATCH_1}")
        find_program(_gcov_bin NAMES "${_gcov_ver}" HINTS "${_cc_dir}" NO_CACHE)
        if(_gcov_bin)
            set(_arg --gcov-executable "${_gcov_bin}")
        endif()
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
        find_program(_llvm_cov NAMES llvm-cov HINTS "${_cc_dir}" NO_CACHE)
        if(_llvm_cov)
            set(_arg --gcov-executable "${_llvm_cov} gcov")
        elseif(APPLE)
            find_program(_xcrun_bin NAMES xcrun NO_CACHE)
            if(_xcrun_bin)
                set(_arg --gcov-executable "${_xcrun_bin} llvm-cov gcov")
            endif()
        endif()
    endif()
    set("${out_var}" "${_arg}" PARENT_SCOPE)
endfunction()

# Initialize c_cdd_compiler_flags, c_cdd_abi_flags, and c_cdd_internal_flags
# INTERFACE targets, normalize build options, and perform isolated feature checks.
function(c_cdd_init_toolchain)
    _c_cdd_consume_ci_cli_vars()
    _c_cdd_is_top_level(_is_top)

    if((CMAKE_SYSTEM_NAME STREQUAL "DOS" OR NOT CMAKE_SIZEOF_VOID_P) AND NOT DEFINED CMAKE_INSTALL_LIBDIR)
        set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "Object code libraries (lib)")
    endif()

    if(MSVC AND CMAKE_HOST_UNIX)
        # Prevent Wine cl.exe from misparsing Unix paths (-external:I/Users/...) as /U.
        set(CMAKE_INCLUDE_SYSTEM_FLAG_C "-I" PARENT_SCOPE)
    endif()

    # Strip CLI coverage flags from directory scope before FetchContent runs so
    # third-party dependencies are never instrumented into gcovr reports.
    set(_cli_had_coverage FALSE)
    if(_is_top AND "${CMAKE_C_FLAGS};${CMAKE_C_FLAGS_DEBUG}" MATCHES "(--coverage|-fprofile-arcs|-ftest-coverage)")
        set(_cli_had_coverage TRUE)
    endif()
    foreach(_flag_var IN ITEMS
        CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
        CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL
        CMAKE_EXE_LINKER_FLAGS CMAKE_EXE_LINKER_FLAGS_DEBUG
        CMAKE_SHARED_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS_DEBUG)
        if(DEFINED ${_flag_var} AND "${${_flag_var}}" MATCHES "(--coverage|-fprofile-arcs|-ftest-coverage)")
            string(REGEX REPLACE "(--coverage|-fprofile-arcs|-ftest-coverage)" "" _cleaned "${${_flag_var}}")
            set(${_flag_var} "${_cleaned}" PARENT_SCOPE)
        endif()
    endforeach()

    # 1. Resolve effective test enablement
    set(_tests_enabled FALSE)
    if(_is_top AND C_CDD_BUILD_TESTS)
        if((NOT DEFINED BUILD_TESTING OR BUILD_TESTING)
           AND (NOT DEFINED BUILD_TESTING_c_cdd OR BUILD_TESTING_c_cdd))
            set(_tests_enabled TRUE)
        endif()
    endif()

    # 2. Normalize character set
    _c_cdd_resolve_var(_charset_raw "Unicode" CDD_CHARSET C_CDD_CHARSET)
    string(TOUPPER "${_charset_raw}" _charset_upper)
    if(_charset_upper STREQUAL "UNICODE")
        set(_charset "UNICODE")
    elseif(_charset_upper MATCHES "^(ANSI|MBCS)$")
        set(_charset "ANSI")
    else()
        message(FATAL_ERROR "Invalid C_CDD_CHARSET='${_charset_raw}'. Expected Unicode, ANSI, or MBCS.")
    endif()

    # 3. Normalize threading mode
    _c_cdd_resolve_var(_threading_raw "Multi-threaded" CDD_THREADING C_CDD_THREADING)
    string(TOUPPER "${_threading_raw}" _threading_upper)
    if(_threading_upper MATCHES "^(MULTI|MULTI-THREADED|MULTITHREADED|ON|TRUE|1)$")
        set(_multithread TRUE)
    elseif(_threading_upper MATCHES "^(SINGLE|SINGLE-THREADED|SINGLETHREADED|OFF|FALSE|0)$")
        set(_multithread FALSE)
    else()
        message(FATAL_ERROR "Invalid C_CDD_THREADING='${_threading_raw}'. Expected Multi-threaded or Single-threaded.")
    endif()

    # 4. Normalize MSVC CRT linkage & Runtime Checks (MSVC 2005 .. MSVC 2026)
    _c_cdd_resolve_var(_crt_raw "Shared" CDD_CRT_LINKAGE C_CDD_CRT_LINKAGE)
    _c_cdd_resolve_var(_crt_cli_override "" CDD_CRT_LINKAGE)
    if(C_CDD_STATIC_CRT AND "${_crt_cli_override}" STREQUAL "")
        set(_crt_raw "Static")
    endif()
    set(_msvc_runtime "")
    if(MSVC)
        _c_cdd_resolve_var(_user_msvc_rt "" CMAKE_MSVC_RUNTIME_LIBRARY)
        if(NOT "${_user_msvc_rt}" STREQUAL "")
            set(_msvc_runtime "${_user_msvc_rt}")
        else()
            string(TOUPPER "${_crt_raw}" _crt_upper)
            if(_crt_upper MATCHES "^(STATIC|[/-]?MT)$")
                set(_msvc_runtime "MultiThreaded$<$<CONFIG:Debug>:Debug>")
            elseif(_crt_upper MATCHES "^[/-]?MTD$")
                set(_msvc_runtime "MultiThreadedDebug")
            elseif(_crt_upper MATCHES "^(SHARED|DYNAMIC|[/-]?MD)$")
                set(_msvc_runtime "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
            elseif(_crt_upper MATCHES "^[/-]?MDD$")
                set(_msvc_runtime "MultiThreadedDebugDLL")
            else()
                message(FATAL_ERROR "Invalid C_CDD_CRT_LINKAGE='${_crt_raw}'. Expected Shared or Static.")
            endif()
        endif()
    endif()

    _c_cdd_resolve_var(_rtc_raw "" CDD_MSVC_RTC C_CDD_MSVC_RTC)
    set(_rtc_flag "")
    set(_msvc_rtc_mode FALSE)
    set(_msvc_rtc_prop "")
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND NOT "${_rtc_raw}" STREQUAL "")
        string(REGEX REPLACE "^[/-]" "" _rtc_clean "${_rtc_raw}")
        string(TOUPPER "${_rtc_clean}" _rtc_upper)
        if(_rtc_upper MATCHES "^(OFF|NONE)$")
            set(_rtc_flag "")
            set(_msvc_rtc_prop "")
        elseif(_rtc_upper MATCHES "^(RTC1|RTCSU|RTCUS|1)$")
            set(_rtc_flag "/RTC1")
            set(_msvc_rtc_prop "$<$<CONFIG:Debug>:StackFrameErrorCheck;UninitializedVariable>")
        elseif(_rtc_upper MATCHES "^(RTCS|S)$")
            set(_rtc_flag "/RTCs")
            set(_msvc_rtc_prop "$<$<CONFIG:Debug>:StackFrameErrorCheck>")
        elseif(_rtc_upper MATCHES "^(RTCU|U)$")
            set(_rtc_flag "/RTCu")
            set(_msvc_rtc_prop "$<$<CONFIG:Debug>:UninitializedVariable>")
        else()
            message(FATAL_ERROR "Invalid C_CDD_MSVC_RTC='${_rtc_raw}'. Expected RTC1, RTCs, RTCu, OFF, or empty.")
        endif()

        set(_cmp0184 "")
        if(POLICY CMP0184)
            cmake_policy(GET CMP0184 _cmp0184)
        endif()
        if(_cmp0184 STREQUAL "NEW")
            set(_msvc_rtc_mode TRUE)
        elseif(_is_top)
            # Legacy fallback for CMake < 3.32 without target-scoped MSVC_RUNTIME_CHECKS
            foreach(_cfg_var IN ITEMS
                CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
                CMAKE_C_FLAGS_MINSIZEREL CMAKE_C_FLAGS_RELWITHDEBINFO)
                if(DEFINED ${_cfg_var})
                    set(_strip_re "[/-]RTC[1suc]+")
                    if(NOT "${_rtc_flag}" STREQUAL "")
                        string(APPEND _strip_re "|[/-](O(1|2|x|b1|b2)|GL)")
                    endif()
                    string(REGEX REPLACE "${_strip_re}" "" _val "${${_cfg_var}}")
                    set(${_cfg_var} "${_val}" PARENT_SCOPE)
                endif()
            endforeach()
        endif()
    endif()

    # 5. Detect 16-bit OpenWatcom MS-DOS target & enforce uniform Large Memory Model (-ml)
    set(_is_watcom_16 FALSE)
    if(CMAKE_C_COMPILER_ID MATCHES "Watcom")
        get_filename_component(_ow_cc "${CMAKE_C_COMPILER}" NAME)
        if(_ow_cc MATCHES "^wcl(\\.exe)?$"
           OR CMAKE_SYSTEM_PROCESSOR STREQUAL "I86"
           OR CMAKE_SIZEOF_VOID_P EQUAL 2)
            set(_is_watcom_16 TRUE)
        endif()
    endif()

    set(_ow_cflags "${CMAKE_C_FLAGS}")
    if(_is_top AND _is_watcom_16)
        # Strip conflicting toolchain-injected -mm/-zc/debug-all flags so target-scoped
        # 16-bit -ml -zm options apply uniformly without near/far CS literal mismatches,
        # and advertise -ml in CMAKE_C_FLAGS so FetchContent subprojects do not default to -mm -zc.
        string(REGEX REPLACE "(^| )(-m[smch]|-zc|-zt=[0-9]+)( |$)" " " _ow_cflags "${_ow_cflags}")
        string(REGEX REPLACE "(^| )(-m[smch]|-zc|-zt=[0-9]+)( |$)" " " _ow_cflags "${_ow_cflags}")
        string(APPEND _ow_cflags " -ml")
        set(CMAKE_C_FLAGS "${_ow_cflags}" PARENT_SCOPE)

        string(REPLACE "debug all" "" _ow_ld_dbg "${CMAKE_EXE_LINKER_FLAGS_DEBUG}")
        set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${_ow_ld_dbg}" PARENT_SCOPE)
    endif()

    if(_is_top AND CMAKE_C_COMPILER_ID MATCHES "Watcom" AND CMAKE_SYSTEM_NAME STREQUAL "DOS")
        string(REGEX REPLACE "(^| )-fpi( |$)" " " _ow_cflags "${_ow_cflags}")
        if(NOT _ow_cflags MATCHES "(^| )-fpi87( |$)")
            string(APPEND _ow_cflags " -fpi87")
        endif()
        set(CMAKE_C_FLAGS "${_ow_cflags}" PARENT_SCOPE)

        string(REPLACE "-d2" "-d0" _ow_dbg "${CMAKE_C_FLAGS_DEBUG}")
        if(_is_watcom_16)
            string(REPLACE "-od" "-os" _ow_dbg "${_ow_dbg}")
        endif()
        set(CMAKE_C_FLAGS_DEBUG "${_ow_dbg}" PARENT_SCOPE)
    endif()

    # 6. Check LTO / IPO support in isolated check state
    _c_cdd_resolve_var(_lto_req FALSE CDD_LTO C_CDD_ENABLE_LTO C_CDD_LTO CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    set(_ipo_supported FALSE)
    set(_ipo_link_opt "")
    if(_lto_req
       AND "${_rtc_flag}" STREQUAL ""
       AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        cmake_push_check_state()
        if(MSVC AND CMAKE_HOST_UNIX)
            string(APPEND CMAKE_EXE_LINKER_FLAGS " /MANIFEST:NO /INCREMENTAL:NO")
        endif()
        check_ipo_supported(RESULT _ipo_supported OUTPUT _ipo_err LANGUAGES C)
        if(NOT _ipo_supported AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT APPLE AND NOT WIN32 AND NOT MSVC)
            find_program(_lld_bin NAMES ld.lld lld NO_CACHE)
            if(_lld_bin)
                string(APPEND CMAKE_EXE_LINKER_FLAGS " -fuse-ld=lld")
                string(APPEND CMAKE_SHARED_LINKER_FLAGS " -fuse-ld=lld")
                check_ipo_supported(RESULT _ipo_supported OUTPUT _ipo_err LANGUAGES C)
                if(_ipo_supported)
                    set(_ipo_link_opt "-fuse-ld=lld")
                endif()
            endif()
        endif()
        cmake_pop_check_state()
        if(NOT _ipo_supported)
            message(WARNING "LTO/IPO requested for c_cdd, but is not supported by this toolchain: ${_ipo_err}")
        endif()
    endif()

    # 7. Discover POSIX threads once (for multi-threaded mode and POSIX test mock_server)
    if((_multithread OR _tests_enabled)
       AND NOT WIN32
       AND NOT EMSCRIPTEN
       AND NOT CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
        set(THREADS_PREFER_PTHREAD_FLAG ON)
        find_package(Threads QUIET)
    endif()

    # 8. Create exported, shared-ABI, and project-internal INTERFACE flag targets
    add_library(c_cdd_compiler_flags INTERFACE)
    add_library(c_cdd::compiler_flags ALIAS c_cdd_compiler_flags)
    add_library(c_cdd_abi_flags INTERFACE)
    add_library(c_cdd_internal_flags INTERFACE)
    target_link_libraries(c_cdd_internal_flags INTERFACE c_cdd_abi_flags)

    if(_ipo_link_opt)
        target_link_options(c_cdd_abi_flags INTERFACE "${_ipo_link_opt}")
    endif()

    set(_is_msvc_fe FALSE)
    set(_is_gnu_fe FALSE)
    if(MSVC OR CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(_is_msvc_fe TRUE)
    elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang|ARMClang|LCC)$")
        set(_is_gnu_fe TRUE)
    endif()

    # ABI-critical flags shared across internal and external targets
    if(MSVC)
        if(MSVC_VERSION LESS 1800)
            target_include_directories(c_cdd_abi_flags SYSTEM INTERFACE
                "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include/msvc>"
            )
        endif()
        if(CMAKE_HOST_UNIX)
            target_link_options(c_cdd_abi_flags INTERFACE /MANIFEST:NO /INCREMENTAL:NO)
        endif()
    elseif(CMAKE_C_COMPILER_ID MATCHES "Watcom")
        target_compile_definitions(c_cdd_abi_flags INTERFACE __inline__=__inline)
        if(CMAKE_SYSTEM_NAME STREQUAL "DOS")
            target_compile_options(c_cdd_abi_flags INTERFACE -fpi87 -d0)
            target_link_options(c_cdd_abi_flags INTERFACE
                "SHELL:option symfile"
                "SHELL:option eliminate"
                "SHELL:option map"
            )
        endif()
        if(_is_watcom_16)
            target_compile_options(c_cdd_abi_flags INTERFACE -ml -os -d0 -zm -zt=8)
            target_link_options(c_cdd_abi_flags INTERFACE "SHELL:option nofarcalls")
        elseif(CMAKE_SYSTEM_NAME STREQUAL "DOS")
            target_link_options(c_cdd_abi_flags INTERFACE "SHELL:option stack=262144")
        endif()
    endif()

    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        target_compile_definitions(c_cdd_abi_flags INTERFACE
            _WASI_EMULATED_GETPID
            _WASI_EMULATED_SIGNAL
            _WASI_EMULATED_PROCESS_CLOCKS
        )
    elseif(EMSCRIPTEN AND _multithread)
        target_compile_options(c_cdd_abi_flags INTERFACE "-pthread")
        target_link_options(c_cdd_abi_flags INTERFACE "-pthread")
        target_compile_options(c_cdd_compiler_flags INTERFACE "-pthread")
        target_link_options(c_cdd_compiler_flags INTERFACE "-pthread")
    endif()

    # Strict project-internal warnings & compiler options
    if(_is_msvc_fe)
        target_compile_options(c_cdd_internal_flags INTERFACE
            /W4
            /Gy
            $<$<BOOL:${_is_top}>:/WX>
        )
        if(CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND MSVC_VERSION GREATER_EQUAL 1910)
            target_compile_options(c_cdd_internal_flags INTERFACE /permissive-)
        endif()
        if(NOT _msvc_rtc_mode AND NOT "${_rtc_flag}" STREQUAL "")
            target_compile_options(c_cdd_internal_flags INTERFACE /Od "${_rtc_flag}")
        endif()
    elseif(_is_gnu_fe)
        target_compile_options(c_cdd_internal_flags INTERFACE
            -fno-common
            -Wall
            -Wextra
            -Wpedantic
            -Wformat=2
            -Wcast-align
            -Wcast-qual
            -Wpointer-arith
            -Wundef
            -Wwrite-strings
            -Wshadow
            -Wmissing-prototypes
            -Wstrict-prototypes
            -Wmissing-declarations
            -Wold-style-definition
            -Wdeclaration-after-statement
            -Wunused-result
            -pedantic
            $<$<BOOL:${_is_top}>:-Werror>
        )
        if(CMAKE_C_COMPILER_ID MATCHES "Clang")
            target_compile_options(c_cdd_internal_flags INTERFACE
                -Wdocumentation
                -Wc99-extensions
                -Wc11-extensions
            )
        endif()
    elseif(CMAKE_C_COMPILER_ID MATCHES "Watcom")
        target_compile_options(c_cdd_internal_flags INTERFACE -w4 -we)
        if(NOT _is_watcom_16)
            target_compile_options(c_cdd_internal_flags INTERFACE -zm -zc)
        endif()
    endif()

    # Platform definitions & isolated asprintf check
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        target_compile_options(c_cdd_internal_flags INTERFACE -ffunction-sections -fdata-sections)
        target_link_options(c_cdd_internal_flags INTERFACE
            -lwasi-emulated-getpid
            -lwasi-emulated-signal
            -lwasi-emulated-process-clocks
            -Wl,--gc-sections
        )
    elseif(EMSCRIPTEN)
        if(_multithread)
            target_link_options(c_cdd_internal_flags INTERFACE
                "-sINITIAL_MEMORY=134217728"
                $<$<BOOL:${_is_top}>:-sSTACK_SIZE=524288>
                $<$<BOOL:${_is_top}>:-sNODERAWFS=1>
            )
        else()
            target_link_options(c_cdd_internal_flags INTERFACE
                "-sALLOW_MEMORY_GROWTH=1"
                $<$<BOOL:${_is_top}>:-sSTACK_SIZE=524288>
                $<$<BOOL:${_is_top}>:-sNODERAWFS=1>
            )
        endif()
    endif()

    set(_platform_defs "")
    if(APPLE)
        list(APPEND _platform_defs _DARWIN_C_SOURCE _POSIX_C_SOURCE=200809L)
    elseif(NOT WIN32 AND NOT MSVC AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom" AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        cmake_push_check_state(RESET)
        check_c_source_compiles("
            #if defined(__linux__) || defined(__linux)
            # include <features.h>
            #endif
            #if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 20))
            #error glibc >= 2.20
            #endif
            int main(void) { return 0; }
        " C_CDD_USE_BSD_SOURCE)
        cmake_pop_check_state()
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
        cmake_push_check_state(RESET)
        foreach(_def IN LISTS _platform_defs)
            list(APPEND CMAKE_REQUIRED_DEFINITIONS "-D${_def}")
        endforeach()
        check_symbol_exists("asprintf" "stdio.h" C_CDD_HAVE_ASPRINTF)
        cmake_pop_check_state()
        if(C_CDD_HAVE_ASPRINTF)
            target_compile_definitions(c_cdd_internal_flags INTERFACE HAVE_ASPRINTF)
        endif()
    endif()

    # Charset & threading definitions propagated through c_cdd_internal_flags
    if(_charset STREQUAL "UNICODE")
        target_compile_definitions(c_cdd_internal_flags INTERFACE UNICODE _UNICODE C_CDD_UNICODE=1)
    else()
        target_compile_definitions(c_cdd_internal_flags INTERFACE
            C_CDD_ANSI=1
            $<$<PLATFORM_ID:Windows>:_MBCS>
        )
    endif()

    if(_multithread)
        target_compile_definitions(c_cdd_internal_flags INTERFACE C_CDD_MULTITHREADED=1)
        target_link_libraries(c_cdd_internal_flags INTERFACE
            $<$<TARGET_EXISTS:Threads::Threads>:Threads::Threads>
        )
    else()
        target_compile_definitions(c_cdd_internal_flags INTERFACE C_CDD_SINGLE_THREADED=1)
    endif()

    # Target-scoped coverage & gcovr assertion target
    _c_cdd_resolve_var(_cov_opt FALSE C_CDD_COVERAGE ENABLE_COVERAGE CODE_COVERAGE)
    set(_coverage_active FALSE)
    if(_is_top AND (_cov_opt OR _cli_had_coverage))
        set(_coverage_active TRUE)
    endif()

    set(_msvc_debug_fmt "")
    if(MSVC)
        if(_cov_opt)
            set(_msvc_debug_fmt "ProgramDatabase")
        else()
            set(_msvc_debug_fmt "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
        endif()
    endif()

    if(_coverage_active)
        if(_is_gnu_fe)
            target_compile_options(c_cdd_internal_flags INTERFACE --coverage -O0 -g)
            target_link_options(c_cdd_internal_flags INTERFACE --coverage)
            find_program(_gcovr_path NAMES gcovr NO_CACHE)
            if(_gcovr_path)
                _c_cdd_resolve_gcov_arg(_gcovr_extra)
                execute_process(
                    COMMAND "${_gcovr_path}" --help
                    OUTPUT_VARIABLE _gcovr_out
                    ERROR_VARIABLE _gcovr_err
                    RESULT_VARIABLE _gcovr_rc
                )
                if("${_gcovr_out};${_gcovr_err}" MATCHES "--gcov-suspicious-hits-threshold")
                    list(APPEND _gcovr_extra --gcov-suspicious-hits-threshold 0)
                endif()
                get_filename_component(_cov_src_dir "${PROJECT_SOURCE_DIR}" REALPATH)
                get_filename_component(_cov_bin_dir "${PROJECT_BINARY_DIR}" REALPATH)
                add_custom_target(coverage
                    COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure
                    COMMAND "${_gcovr_path}"
                            "${_cov_bin_dir}"
                            -r "${_cov_src_dir}"
                            --filter "${_cov_src_dir}/src/"
                            --filter "${_cov_src_dir}/include/"
                            --exclude "${_cov_src_dir}/src/tests/"
                            --exclude "${_cov_src_dir}/src/mocks/"
                            --html --html-details -o coverage.html
                            --fail-under-line 100
                            --fail-under-branch 100
                            --merge-mode-functions=separate
                            ${_gcovr_extra}
                    WORKING_DIRECTORY "${_cov_bin_dir}"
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

    _c_cdd_resolve_var(_deps_strategy "" CDD_DEPS)

    # Persist all non-transitive build state on c_cdd_internal_flags
    set_target_properties(c_cdd_internal_flags PROPERTIES
        C_CDD_IS_TOP_LEVEL "${_is_top}"
        C_CDD_TESTS_ENABLED "${_tests_enabled}"
        C_CDD_IPO_SUPPORTED "${_ipo_supported}"
        C_CDD_IS_WATCOM_16 "${_is_watcom_16}"
        C_CDD_MULTITHREAD "${_multithread}"
        C_CDD_CHARSET "${_charset}"
        C_CDD_CRT_RAW "${_crt_raw}"
        C_CDD_RTC_RAW "${_rtc_raw}"
        C_CDD_DEPS_STRATEGY "${_deps_strategy}"
        C_CDD_MSVC_RUNTIME "${_msvc_runtime}"
        C_CDD_MSVC_DEBUG_FMT "${_msvc_debug_fmt}"
        C_CDD_MSVC_RTC_MODE "${_msvc_rtc_mode}"
        C_CDD_MSVC_RTC_PROP "${_msvc_rtc_prop}"
    )
endfunction()

# Shared ABI property applicator for both c_cdd targets and third-party dependencies.
function(_c_cdd_apply_abi_properties target_name)
    get_target_property(_tgt_type "${target_name}" TYPE)
    target_link_libraries("${target_name}" PRIVATE "$<BUILD_INTERFACE:c_cdd_abi_flags>")

    if(_tgt_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|OBJECT_LIBRARY)$"
       AND NOT WIN32 AND NOT CYGWIN AND NOT MINGW
       AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom"
       AND NOT CMAKE_SYSTEM_NAME STREQUAL "DOS")
        set_property(TARGET "${target_name}" PROPERTY POSITION_INDEPENDENT_CODE ON)
    endif()

    if(MSVC)
        c_cdd_get_state(C_CDD_MSVC_RUNTIME _msvc_rt)
        if(_msvc_rt)
            set_property(TARGET "${target_name}" PROPERTY MSVC_RUNTIME_LIBRARY "${_msvc_rt}")
        endif()
        c_cdd_get_state(C_CDD_MSVC_DEBUG_FMT _msvc_dbg)
        if(POLICY CMP0141 AND _msvc_dbg)
            set_property(TARGET "${target_name}" PROPERTY MSVC_DEBUG_INFORMATION_FORMAT "${_msvc_dbg}")
        endif()
    endif()
endfunction()

# Apply target-scoped C90 standard, visibility, PIC, output paths, LTO, MSVC CRT/RTC,
# and optional GenerateExportHeader setup to any compiled c_cdd target.
function(c_cdd_configure_target target_name)
    if(NOT TARGET "${target_name}")
        return()
    endif()
    cmake_parse_arguments(ARG "EXPORT_HEADER" "EXPORT_BASE_NAME" "" ${ARGN})

    get_target_property(_tgt_type "${target_name}" TYPE)
    if(_tgt_type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()

    _c_cdd_apply_abi_properties("${target_name}")
    target_link_libraries("${target_name}" PRIVATE "$<BUILD_INTERFACE:c_cdd_internal_flags>")
    set_property(TARGET "${target_name}" PROPERTY LINKER_LANGUAGE C)

    if(NOT CMAKE_C_COMPILER_ID MATCHES "Watcom" AND "c_std_90" IN_LIST CMAKE_C_COMPILE_FEATURES)
        target_compile_features("${target_name}" PRIVATE c_std_90)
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

    c_cdd_get_state(C_CDD_IS_TOP_LEVEL _is_top)
    if(_is_top)
        foreach(_out_prop IN ITEMS ARCHIVE LIBRARY RUNTIME)
            if(NOT DEFINED "CMAKE_${_out_prop}_OUTPUT_DIRECTORY")
                set_property(TARGET "${target_name}" PROPERTY "${_out_prop}_OUTPUT_DIRECTORY" "${PROJECT_BINARY_DIR}")
            endif()
        endforeach()
    endif()

    c_cdd_get_state(C_CDD_IPO_SUPPORTED _ipo)
    if(_ipo)
        set_property(TARGET "${target_name}" PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()

    if(MSVC)
        c_cdd_get_state(C_CDD_MSVC_RTC_MODE _rtc_mode)
        if(_rtc_mode)
            c_cdd_get_state(C_CDD_MSVC_RTC_PROP _rtc_prop)
            set_property(TARGET "${target_name}" PROPERTY MSVC_RUNTIME_CHECKS "${_rtc_prop}")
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
        set_property(TARGET "${target_name}" PROPERTY C_CDD_EXPORT_HEADER "${_export_path}")
    endif()
endfunction()

# Configure third-party dependency targets (SYSTEM includes, static macro, ABI flags)
# without directory-wide include_directories() or add_compile_definitions().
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
    _c_cdd_apply_abi_properties("${target_name}")
endfunction()

# Pre-seed internal dependency hints right before populating a specific FetchContent target
# so unused dependency cache entries never pollute user-facing CMake cache output.
function(_c_cdd_preseed_dependency_hints dep_name)
    if(dep_name STREQUAL "c89stringutils")
        if(APPLE)
            set(C89STRINGUTILS_STRERROR_R_CHAR_P OFF CACHE INTERNAL "")
        elseif(NOT MSVC AND NOT CMAKE_C_COMPILER_ID MATCHES "Watcom")
            set(C89STRINGUTILS_HAVE_ASPRINTF OFF CACHE INTERNAL "")
            set(C89STRINGUTILS_HAVE_VASPRINTF OFF CACHE INTERNAL "")
            set(C89STRINGUTILS_HAVE_STRCASESTR OFF CACHE INTERNAL "")
            if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "WASI" OR CMAKE_SYSTEM_NAME MATCHES "BSD|DragonFly")
                set(C89STRINGUTILS_STRERROR_R_CHAR_P OFF CACHE INTERNAL "")
            endif()
        endif()
    elseif(dep_name STREQUAL "cfs")
        c_cdd_get_state(C_CDD_CHARSET _charset)
        c_cdd_get_state(C_CDD_MULTITHREAD _multithread)
        set(CFS_BUILD_TESTS OFF CACHE INTERNAL "")
        set(CFS_BUILD_TESTING OFF CACHE INTERNAL "")
        set(CFS_INSTALL OFF CACHE INTERNAL "")
        set(CFS_CHARSET "${_charset}" CACHE INTERNAL "")
        if(_multithread)
            set(CFS_THREADING "Multi-threaded" CACHE INTERNAL "")
        else()
            set(CFS_THREADING "Single-threaded" CACHE INTERNAL "")
        endif()
        if(MSVC)
            c_cdd_get_state(C_CDD_CRT_RAW _crt)
            c_cdd_get_state(C_CDD_RTC_RAW _rtc)
            set(CFS_CRT_LINKAGE "${_crt}" CACHE INTERNAL "")
            set(CFS_MSVC_RTC "${_rtc}" CACHE INTERNAL "")
        endif()
    endif()
endfunction()

# Resolve a local sibling checkout directory for dep_name when present on disk.
function(_c_cdd_find_local_dependency dep_name local_dir_name out_var)
    set(_marker_file "CMakeLists.txt")
    string(TOUPPER "${dep_name}" _dep_upper)
    string(REPLACE "-" "_" _dep_upper "${_dep_upper}")
    if(DEFINED FETCHCONTENT_SOURCE_DIR_${_dep_upper})
        set(_fc_override "${FETCHCONTENT_SOURCE_DIR_${_dep_upper}}")
        if(NOT "${_fc_override}" STREQUAL "" AND EXISTS "${_fc_override}")
            get_filename_component(_fc_abs "${_fc_override}" REALPATH)
            if(EXISTS "${_fc_abs}/${_marker_file}")
                set("${out_var}" "${_fc_abs}" PARENT_SCOPE)
                return()
            endif()
        endif()
    endif()

    set(_found "")
    if(local_dir_name)
        get_filename_component(_real_src "${PROJECT_SOURCE_DIR}" REALPATH)
        foreach(_cand IN ITEMS
            "${PROJECT_SOURCE_DIR}/../${local_dir_name}"
            "${PROJECT_SOURCE_DIR}/../../${local_dir_name}"
            "${_real_src}/../${local_dir_name}"
            "${_real_src}/../../${local_dir_name}")
            if(EXISTS "${_cand}")
                get_filename_component(_cand_abs "${_cand}" REALPATH)
                if(EXISTS "${_cand_abs}/${_marker_file}")
                    set(_found "${_cand_abs}")
                    break()
                endif()
            endif()
        endforeach()
    endif()
    set("${out_var}" "${_found}" PARENT_SCOPE)
endfunction()

# Declare and populate a dependency from vcpkg (when allowed), a local sibling
# checkout, or GitHub master without leaking helper variables or cache clutter.
function(c_cdd_fetch_dependency dep_name)
    cmake_parse_arguments(ARG "" "LOCAL_DIR;GITHUB_REPO;VCPKG_PACKAGE;VCPKG_TARGET;STATIC_DEFINE" "" ${ARGN})

    c_cdd_get_state(C_CDD_DEPS_STRATEGY _deps_strategy)
    if(NOT TARGET "${dep_name}" AND ARG_VCPKG_PACKAGE AND VCPKG_TOOLCHAIN AND NOT "${_deps_strategy}" STREQUAL "FETCHCONTENT")
        find_package("${ARG_VCPKG_PACKAGE}" CONFIG QUIET)
        if(ARG_VCPKG_TARGET AND TARGET "${ARG_VCPKG_TARGET}" AND NOT TARGET "${dep_name}")
            add_library("${dep_name}" ALIAS "${ARG_VCPKG_TARGET}")
        endif()
    endif()

    if(NOT TARGET "${dep_name}")
        _c_cdd_preseed_dependency_hints("${dep_name}")
        _c_cdd_find_local_dependency("${dep_name}" "${ARG_LOCAL_DIR}" _local_dir)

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

    c_cdd_configure_external_target("${dep_name}" STATIC_DEFINE "${ARG_STATIC_DEFINE}")
endfunction()

# Discover OpenSSL::Crypto at most once without leaking OPENSSL_ROOT_DIR globally.
function(c_cdd_find_openssl)
    if(TARGET OpenSSL::Crypto
       OR WIN32
       OR EMSCRIPTEN
       OR CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
        return()
    endif()
    if(APPLE AND NOT OPENSSL_ROOT_DIR)
        foreach(_brew_prefix IN ITEMS "/opt/homebrew/opt/openssl" "/usr/local/opt/openssl")
            if(EXISTS "${_brew_prefix}")
                set(OPENSSL_ROOT_DIR "${_brew_prefix}")
                break()
            endif()
        endforeach()
    endif()
    find_package(OpenSSL QUIET)
endfunction()

# Link OpenSSL::Crypto into target_name when available, or attach fallback
# CDD_NO_OPENSSL compile definitions (DRY across library and test targets).
function(c_cdd_target_link_openssl target_name)
    cmake_parse_arguments(ARG "" "NO_OPENSSL_SCOPE" "EXTRA_NO_OPENSSL_DEFS" ${ARGN})
    if(NOT ARG_NO_OPENSSL_SCOPE)
        set(ARG_NO_OPENSSL_SCOPE PRIVATE)
    endif()

    c_cdd_find_openssl()
    if(TARGET OpenSSL::Crypto)
        target_link_libraries("${target_name}" PRIVATE OpenSSL::Crypto)
    else()
        target_compile_definitions("${target_name}" "${ARG_NO_OPENSSL_SCOPE}"
            CDD_NO_OPENSSL
            ${ARG_EXTRA_NO_OPENSSL_DEFS}
        )
    endif()
endfunction()

# Unified target-driven installation and CMake package export helper.
function(c_cdd_install_package)
    if(NOT C_CDD_INSTALL)
        return()
    endif()

    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(_primary_lib "c_cdd")
    if(CDD_C_TRANSFORMER_ONLY)
        set(_primary_lib "c_cdd_transform")
    endif()

    set(_export_libs "${_primary_lib}" c_cdd_compiler_flags)
    if(NOT CDD_C_TRANSFORMER_ONLY)
        list(APPEND _export_libs c_cdd_transform)
    endif()

    c_cdd_get_state(C_CDD_IS_TOP_LEVEL _is_top)
    if(_is_top)
        foreach(_dep_tgt IN ITEMS cfs c89stringutils c89stringutils_compiler_flags c_str_span c_str_span_compiler_flags)
            if(TARGET "${_dep_tgt}")
                get_target_property(_is_imp "${_dep_tgt}" IMPORTED)
                get_target_property(_is_alias "${_dep_tgt}" ALIASED_TARGET)
                if(NOT _is_imp AND NOT _is_alias)
                    list(APPEND _export_libs "${_dep_tgt}")
                endif()
            endif()
        endforeach()
    endif()

    install(TARGETS ${_export_libs}
        EXPORT c_cddTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        PUBLIC_HEADER DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )

    foreach(_cli_tgt IN ITEMS cdd-c-transform cdd-c)
        if(TARGET "${_cli_tgt}")
            install(TARGETS "${_cli_tgt}"
                RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
            )
        endif()
    endforeach()

    install(EXPORT c_cddTargets
        DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}"
    )

    get_target_property(_export_hdr "${_primary_lib}" C_CDD_EXPORT_HEADER)
    install(FILES
        "${PROJECT_BINARY_DIR}/src/${PROJECT_NAME}Config.h"
        "${_export_hdr}"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )

    if(CDD_C_TRANSFORMER_ONLY)
        install(FILES
            "${PROJECT_SOURCE_DIR}/include/cdd_cst_transform.h"
            "${PROJECT_SOURCE_DIR}/include/cdd_c_error.h"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        )
    else()
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        )
        install(FILES
            "${PROJECT_SOURCE_DIR}/src/classes/parse/cdd_cst_node.h"
            "${PROJECT_SOURCE_DIR}/src/classes/parse/cdd_token.h"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/classes/parse"
        )
    endif()

    set(_C_CDD_PACKAGE_FIND_DEPS "")
    c_cdd_get_state(C_CDD_MULTITHREAD _mt)
    if(_mt
       AND NOT WIN32
       AND NOT EMSCRIPTEN
       AND NOT CMAKE_SYSTEM_NAME MATCHES "^(WASI|DOS)$")
        string(APPEND _C_CDD_PACKAGE_FIND_DEPS "find_dependency(Threads)\n")
    endif()
    if(NOT CDD_C_TRANSFORMER_ONLY AND TARGET c_cdd)
        get_target_property(_lib_type c_cdd TYPE)
        get_target_property(_libs c_cdd LINK_LIBRARIES)
        if(_lib_type STREQUAL "STATIC_LIBRARY" AND _libs AND "OpenSSL::Crypto" IN_LIST _libs)
            string(APPEND _C_CDD_PACKAGE_FIND_DEPS "find_dependency(OpenSSL)\n")
        endif()
    endif()

    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion
    )

    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/cmake/Config.cmake.in"
        "${PROJECT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}"
    )

    install(FILES
        "${PROJECT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
        "${PROJECT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}"
    )
endfunction()

# Register top-level Doxygen documentation target when Doxygen and Doxyfile.in exist.
function(c_cdd_setup_docs)
    c_cdd_get_state(C_CDD_IS_TOP_LEVEL _is_top)
    if(NOT _is_top OR NOT EXISTS "${PROJECT_SOURCE_DIR}/Doxyfile.in")
        return()
    endif()

    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND)
        configure_file(
            "${PROJECT_SOURCE_DIR}/Doxyfile.in"
            "${PROJECT_BINARY_DIR}/Doxyfile"
            @ONLY
        )
        add_custom_target(doc
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_BINARY_DIR}/docs"
            COMMAND "${DOXYGEN_EXECUTABLE}" "${PROJECT_BINARY_DIR}/Doxyfile"
            WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
            COMMENT "Generating API documentation with Doxygen"
            VERBATIM
        )
    endif()
endfunction()
