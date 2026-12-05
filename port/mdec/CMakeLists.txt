# port/mdec: the PS1 MDEC (macroblock decoder) model and the BS bitstream
# decoder (DecDCTvlc) for LIBPRESS. Used from the top level with
#   add_subdirectory(port/mdec)
# and linked as st_mdec. Consumers get port/mdec on the include path (mdec.h,
# which includes no system header). Also builds standalone:
#   cmake -S port/mdec -B <dir> && cmake --build <dir> && ctest --test-dir <dir>
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.16)
    project(st_mdec C)
endif()

option(ST_MDEC_BUILD_TESTS "Build the st_mdec unit tests" ON)

add_library(st_mdec STATIC
    mdec.c
    vlc.c
)
target_include_directories(st_mdec PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(st_mdec PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(st_mdec PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(ST_MDEC_BUILD_TESTS)
    if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
        include(CTest) # standalone; inside the port the top level has enabled testing
    endif()
    add_executable(st_mdec_test tests/test_mdec.c)
    target_link_libraries(st_mdec_test PRIVATE st_mdec)
    set_target_properties(st_mdec_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(st_mdec_test PRIVATE -Wall -Wextra)
    endif()
    if(UNIX)
        target_link_libraries(st_mdec_test PRIVATE m) # reference IDCT uses libm
    endif()
    add_test(NAME st_mdec_test COMMAND st_mdec_test)
endif()
