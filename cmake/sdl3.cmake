# SDL3 for the platform layer (port/platform), as the target SDL3::SDL3.
#
# An installed SDL3 is used when CMake finds one (CMAKE_PREFIX_PATH, SDL3_DIR). Otherwise the release
# pinned here is fetched into the build directory, checked against its SHA-256:
#   Windows: SDL's MinGW development package (SDL3.dll is copied beside the program);
#   Linux:   SDL's source, built as a static library with the build (its video drivers are those whose
#            development files are installed: X11, Wayland, EGL; without them only SDL's offscreen
#            driver, enough for --headless).
# ST_SDL3_ARCHIVE names a local copy of the archive instead of downloading it.
set(ST_SDL3_VERSION 3.2.30)
set(ST_SDL3_ARCHIVE "" CACHE FILEPATH "A local copy of the pinned SDL3 archive (the MinGW package on Windows, the source elsewhere)")

find_package(SDL3 CONFIG QUIET)
if(SDL3_FOUND)
    message(STATUS "SDL3: ${SDL3_DIR}")
elseif(WIN32)
    set(ST_SDL3_ROOT ${CMAKE_BINARY_DIR}/_deps/SDL3-${ST_SDL3_VERSION})
    if(NOT EXISTS ${ST_SDL3_ROOT}/x86_64-w64-mingw32)
        set(archive "${ST_SDL3_ARCHIVE}")
        if(NOT archive)
            set(archive ${CMAKE_BINARY_DIR}/_deps/SDL3-devel-${ST_SDL3_VERSION}-mingw.tar.gz)
            message(STATUS "Downloading SDL3 ${ST_SDL3_VERSION} (MinGW development package)")
            file(DOWNLOAD
                https://github.com/libsdl-org/SDL/releases/download/release-${ST_SDL3_VERSION}/SDL3-devel-${ST_SDL3_VERSION}-mingw.tar.gz
                ${archive} TLS_VERIFY ON STATUS status
                EXPECTED_HASH SHA256=5aace39ddf66bd490834498359528bd9f07434f1a0dab3a27ed0e3e254f7e1fa)
            list(GET status 0 code)
            if(NOT code EQUAL 0)
                message(FATAL_ERROR "Cannot download SDL3 (${status}): set ST_SDL3_ARCHIVE or CMAKE_PREFIX_PATH, or -DST_SDL3=OFF for a headless-only build")
            endif()
        endif()
        file(ARCHIVE_EXTRACT INPUT ${archive} DESTINATION ${CMAKE_BINARY_DIR}/_deps)
    endif()
    find_package(SDL3 CONFIG REQUIRED PATHS ${ST_SDL3_ROOT}/x86_64-w64-mingw32 NO_DEFAULT_PATH)
    message(STATUS "SDL3: ${ST_SDL3_ROOT} (fetched)")
else()
    include(FetchContent)
    if(ST_SDL3_ARCHIVE)
        set(url "${ST_SDL3_ARCHIVE}")
    else()
        set(url https://github.com/libsdl-org/SDL/releases/download/release-${ST_SDL3_VERSION}/SDL3-${ST_SDL3_VERSION}.tar.gz)
    endif()
    FetchContent_Declare(sdl3 URL ${url}
        URL_HASH SHA256=4c3b09330d866dc52eb65b66259a6684ad387252ca8c57901b3a2b534eb42e3d)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(sdl3)
    if(NOT TARGET SDL3::SDL3)
        add_library(SDL3::SDL3 ALIAS SDL3-static)
    endif()
    message(STATUS "SDL3: ${ST_SDL3_VERSION} from source (static)")
endif()
