add_library(cdd_test_helpers STATIC
    "cdd_crt_bridge.h"
    "cdd_helpers.h"
    "mock_server.h"
    "cdd_helpers.c"
    "mock_server.c"
)
c_cdd_configure_target(cdd_test_helpers EXPORT_HEADER)

target_compile_definitions(cdd_test_helpers PUBLIC CDD_TEST_HELPERS_STATIC_DEFINE)
target_include_directories(cdd_test_helpers PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
)
target_link_libraries(cdd_test_helpers PUBLIC c_cdd)

if(TARGET Threads::Threads)
    target_link_libraries(cdd_test_helpers PUBLIC Threads::Threads)
endif()
if(WIN32)
    target_link_libraries(cdd_test_helpers PUBLIC ws2_32)
endif()
