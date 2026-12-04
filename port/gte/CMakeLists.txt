# port/gte: the C GTE (COP2), DMPSX INLINE_C.H/GTEMAC.H replacements and the
# LIBGTE functions Shadow Tower links. Used from the top level with
#   add_subdirectory(port/gte)
# and linked as st_gte. Consumers get two include directories:
#   port/gte      gte.h, inline_c.h, gtemac.h, libgte.h
#   port/gte/sdk  INLINE_C.H, GTEMAC.H, LIBGTE.H case shims for the decomp
#
# Set ST_GTE_LIBGPU_INCLUDE_DIR to the directory holding the port's LIBGPU.H
# to make RCpoly* address primitives by member name (rcpoly.c is compiled with
# STGTE_HAVE_LIBGPU). Code that includes inline_c.h defines STGTE_HAVE_LIBGPU
# itself to get the same for gte_stsxy3_*. Without it both use the PS1
# primitive layout.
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
    # Only rcpoly.c sees LIBGPU.H's directory: it is an SDK include directory (MALLOC.H, sys/types.h,
    # ...) that would shadow the host's headers in host code, case-insensitively on Windows. Code
    # that includes inline_c.h with STGTE_HAVE_LIBGPU (the game) defines it and has LIBGPU.H on its
    # own include path; the tests keep the PS1-layout primitives.
    set_property(SOURCE rcpoly.c APPEND PROPERTY INCLUDE_DIRECTORIES ${ST_GTE_LIBGPU_INCLUDE_DIR})
    set_property(SOURCE rcpoly.c APPEND PROPERTY COMPILE_DEFINITIONS STGTE_HAVE_LIBGPU)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(st_gte PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(UNIX)
    target_link_libraries(st_gte PUBLIC m) # table generation uses libm
endif()

if(ST_GTE_BUILD_TESTS)
    if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
        include(CTest) # standalone; inside the port the top level has enabled testing
    endif()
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
