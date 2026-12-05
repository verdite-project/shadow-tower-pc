# port/spu: the PS1 SPU (spu.h), host code with fixed-width types, and its unit tests.
add_library(st_spu STATIC spu.c)
target_include_directories(st_spu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(st_spu PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(st_spu PRIVATE -Wall -Wextra)
target_include_directories(st_spu PRIVATE ${CMAKE_SOURCE_DIR}/port/include)

add_executable(st_spu_test tests/test_spu.c)
target_link_libraries(st_spu_test PRIVATE st_spu)
target_compile_options(st_spu_test PRIVATE -Wall -Wextra)
add_test(NAME st_spu_test COMMAND st_spu_test)
