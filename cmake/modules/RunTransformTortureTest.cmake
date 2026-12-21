#[[.rst:
RunTransformTortureTest
-----------------------

CTest script that runs ``cdd-c-transform`` over ``torture_gnu_c23.c.in`` across
``legacy``, ``modern``, and ``iso-c89`` target profiles, then compiles and
executes the resulting C source with the active C toolchain under strict
warnings-as-errors (GCC, Clang/AppleClang, ``clang-cl``, MSVC 2005 through
MSVC 2026, and OpenWatcom).
#]]

cmake_minimum_required(VERSION 3.15...4.0)

if(NOT DEFINED TRANSFORM_BIN OR NOT EXISTS "${TRANSFORM_BIN}")
    message(FATAL_ERROR "TRANSFORM_BIN not found: ${TRANSFORM_BIN}")
endif()
if(NOT DEFINED TORTURE_INPUT OR NOT EXISTS "${TORTURE_INPUT}")
    message(FATAL_ERROR "TORTURE_INPUT not found: ${TORTURE_INPUT}")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")
set(_in_c "${WORK_DIR}/torture_input.c")
configure_file("${TORTURE_INPUT}" "${_in_c}" COPYONLY)

set(_cmd_prefix "")
if(DEFINED EMULATOR AND NOT "${EMULATOR}" STREQUAL "")
    string(REPLACE "|" ";" _cmd_prefix "${EMULATOR}")
endif()

function(cdd_compile_and_run_torture label out_exe)
    execute_process(
        COMMAND ${ARGN}
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE _cc_rc
        OUTPUT_VARIABLE _cc_out
        ERROR_VARIABLE _cc_err
    )
    if(NOT _cc_rc EQUAL 0)
        message(FATAL_ERROR "${label} compile failed (${_cc_rc}):\n${_cc_out}\n${_cc_err}")
    endif()

    if(NOT TARGET_WIN32 OR NOT CMAKE_HOST_UNIX OR NOT "${_cmd_prefix}" STREQUAL "")
        execute_process(
            COMMAND ${_cmd_prefix} "${out_exe}"
            WORKING_DIRECTORY "${WORK_DIR}"
            RESULT_VARIABLE _run_rc
        )
        if(NOT _run_rc EQUAL 0)
            message(FATAL_ERROR "${label} binary exited with non-zero code: ${_run_rc}")
        endif()
    endif()
endfunction()

if(NOT DEFINED TORTURE_VARIANT OR "${TORTURE_VARIANT}" STREQUAL "")
    set(TORTURE_VARIANT "all")
endif()

set(_modes_to_run legacy modern iso-c89)
if(TORTURE_VARIANT STREQUAL "msvc_legacy")
    set(_modes_to_run legacy iso-c89)
elseif(TORTURE_VARIANT MATCHES "^msvc_c(11|17)$")
    set(_modes_to_run modern)
endif()

foreach(_mode IN LISTS _modes_to_run)
    set(_out_c "${WORK_DIR}/torture_${_mode}.c")
    execute_process(
        COMMAND ${_cmd_prefix} "${TRANSFORM_BIN}" transform
                --passes=gnu,c_lowering,msvc_port
                "--target-msvc=${_mode}"
                --vla-mode=malloc
                "${_in_c}" -o "${_out_c}"
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE _tf_rc
        OUTPUT_VARIABLE _tf_out
        ERROR_VARIABLE _tf_err
    )
    if(NOT _tf_rc EQUAL 0)
        message(FATAL_ERROR "cdd-c-transform (${_mode}) failed (${_tf_rc}):\n${_tf_out}\n${_tf_err}")
    endif()
endforeach()

if(DEFINED C_COMPILER AND NOT "${C_COMPILER}" STREQUAL "")
    set(_is_msvc_cli FALSE)
    if(COMPILER_ID STREQUAL "MSVC" OR COMPILER_FRONTEND STREQUAL "MSVC")
        set(_is_msvc_cli TRUE)
    endif()

    if(_is_msvc_cli)
        set(_msvc_includes "-I${INCLUDE_DIR}")
        if(COMPILER_ID STREQUAL "MSVC" AND DEFINED COMPILER_VERSION AND COMPILER_VERSION VERSION_LESS "18.0")
            list(APPEND _msvc_includes "-I${INCLUDE_DIR}/msvc")
        endif()
        set(_msvc_link_tail "")
        if(NOT "${_cmd_prefix}" STREQUAL "")
            set(_msvc_link_tail /link /MANIFEST:NO /INCREMENTAL:NO)
        endif()

        if(TORTURE_VARIANT STREQUAL "all" OR TORTURE_VARIANT STREQUAL "msvc_legacy")
            cdd_compile_and_run_torture(
                "MSVC legacy /W4 /WX"
                "${WORK_DIR}/torture_legacy.exe"
                "${C_COMPILER}" /nologo /W4 /WX ${_msvc_includes}
                torture_legacy.c /Fetorture_legacy.exe ${_msvc_link_tail}
            )
        endif()

        # /std:c11 and /std:c17 require MSVC >= 19.28 (VS 2019 16.8+, MSVC 2022, MSVC 2026) or clang-cl
        if(NOT COMPILER_ID STREQUAL "MSVC"
           OR (DEFINED COMPILER_VERSION AND COMPILER_VERSION VERSION_GREATER_EQUAL "19.28"))
            set(_std_tags "")
            if(TORTURE_VARIANT STREQUAL "all")
                set(_std_tags c11 c17)
            elseif(TORTURE_VARIANT STREQUAL "msvc_c11")
                set(_std_tags c11)
            elseif(TORTURE_VARIANT STREQUAL "msvc_c17")
                set(_std_tags c17)
            endif()
            foreach(_std_tag IN LISTS _std_tags)
                cdd_compile_and_run_torture(
                    "MSVC /std:${_std_tag} /W4 /WX"
                    "${WORK_DIR}/torture_modern_${_std_tag}.exe"
                    "${C_COMPILER}" /nologo "/std:${_std_tag}" /W4 /WX ${_msvc_includes}
                    torture_modern.c "/Fetorture_modern_${_std_tag}.exe" ${_msvc_link_tail}
                )
            endforeach()
        endif()
    elseif(COMPILER_ID MATCHES "Clang|GNU")
        set(_exe "${WORK_DIR}/torture_iso89_bin")
        if(TARGET_WIN32)
            string(APPEND _exe ".exe")
        endif()
        cdd_compile_and_run_torture(
            "Strict ISO C89"
            "${_exe}"
            "${C_COMPILER}" -std=c89 -Wall -Wextra -pedantic -Werror
            "-I${INCLUDE_DIR}" "${WORK_DIR}/torture_iso-c89.c" -o "${_exe}"
        )
    elseif(COMPILER_ID MATCHES "Watcom")
        set(_exe "${WORK_DIR}/torture_ow.exe")
        cdd_compile_and_run_torture(
            "OpenWatcom C89"
            "${_exe}"
            "${C_COMPILER}" -q -wx -we "-i=${INCLUDE_DIR}"
            "${WORK_DIR}/torture_legacy.c" "-fe=${_exe}"
        )
    endif()
endif()
