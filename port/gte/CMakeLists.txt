# port/gte: the C GTE (COP2), DMPSX INLINE_C.H/GTEMAC.H replacements and the
# LIBGTE functions Shadow Tower links. Used from the top level with
#   add_subdirectory(port/gte)
# and linked as st_gte. Consumers get two include directories:
#   port/gte      gte.h, inline_c.h, gtemac.h, libgte.h
#   port/gte/sdk  INLINE_C.H, GTEMAC.H, LIBGTE.H case shims for the decomp
#
# Set ST_GTE_LIBGPU_INCLUDE_DIR to the directory holding the port's LIBGPU.H
# to make RCpoly* and gte_stsxy3_* address primitives by member name
# (STGTE_HAVE_LIBGPU). Without it they use the PS1 primitive layout.
cmake_minimum_required(VERSION 3.16)
project(st_gte C)

option(ST_GTE_BUILD_TESTS "Build the st_gte unit tests" ON)
set(ST_GTE_LIBGPU_INCLUDE_DIR "" CACHE PATH "Directory containing the port's LIBGPU.H")

add_library(st_gte STATIC
    gte.c
    libgte.c
    rcpoly.c
)
target_include_directories(st_gte PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/sdk
)
set_target_properties(st_gte PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(ST_GTE_LIBGPU_INCLUDE_DIR)
    target_include_directories(st_gte PUBLIC ${ST_GTE_LIBGPU_INCLUDE_DIR})
    target_compile_definitions(st_gte PUBLIC STGTE_HAVE_LIBGPU)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(st_gte PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(UNIX)
    target_link_libraries(st_gte PUBLIC m) # table generation uses libm
endif()

if(ST_GTE_BUILD_TESTS)
    include(CTest)
    foreach(t test_gte test_libgte test_libgte_retail)
        add_executable(st_gte_${t} tests/${t}.c)
        target_link_libraries(st_gte_${t} PRIVATE st_gte)
        set_target_properties(st_gte_${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(st_gte_${t} PRIVATE -Wall -Wextra)
        endif()
        add_test(NAME st_gte_${t} COMMAND st_gte_${t})
    endforeach()
endif()
