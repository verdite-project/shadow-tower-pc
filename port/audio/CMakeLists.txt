# port/audio: the sound output (SDL3 audio stream and/or a WAV file), the PCM streams into the SPU's
# CD input, and the SPU trace file. Host code. SDL3's audio subsystem (the SDL3::SDL3 target of
# cmake/sdl3.cmake) when ST_SDL3 is on; with -DST_SDL3=OFF there is no audio device, and --dump-audio and
# --no-audio still work.
add_library(st_audio STATIC audio.c rate.c)
target_include_directories(st_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(st_audio PUBLIC st_spu)
target_include_directories(st_audio PRIVATE ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(st_audio PRIVATE -Wall -Wextra)
if(ST_SDL3 AND TARGET SDL3::SDL3)
    target_compile_definitions(st_audio PRIVATE ST_AUDIO_SDL=1)
    target_link_libraries(st_audio PRIVATE SDL3::SDL3)
    message(STATUS "port/audio: SDL3 audio output")
else()
    message(STATUS "port/audio: ST_SDL3=OFF, no audio device (--dump-audio still works)")
endif()
