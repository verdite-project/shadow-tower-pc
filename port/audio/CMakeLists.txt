# port/audio: the sound output (SDL3 audio stream and/or a WAV file), the PCM streams into the SPU's
# CD input, and the SPU trace file. Host code. SDL3 is used when the build has the SDL3::SDL3 target
# (port/platform's, or the installed package the top level finds); without it there is no audio device, and
# --dump-audio still works.
add_library(st_audio STATIC audio.c)
target_include_directories(st_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(st_audio PUBLIC st_spu)
target_include_directories(st_audio PRIVATE ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(st_audio PRIVATE -Wall -Wextra)
if(TARGET SDL3::SDL3)
    target_compile_definitions(st_audio PRIVATE ST_AUDIO_SDL=1)
    target_link_libraries(st_audio PRIVATE SDL3::SDL3)
    message(STATUS "port/audio: SDL3 audio output")
else()
    message(STATUS "port/audio: no SDL3 found, no audio device (--dump-audio still works)")
endif()
