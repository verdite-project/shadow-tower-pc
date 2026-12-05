# Prefixes every symbol an FDAT overlay's objects define (cmake -P, from CMakeLists.txt).
#
# The 36 overlays were linked one at a time on the PS1, each at 0x801eb560, so they all define the same
# names: maps/common's creature functions, fdat_header, map_restore_progress, ... Linked into one
# program they would collide. Each overlay's defined global symbols are renamed PREFIX<name> in all of
# its objects, definitions and the references between them alike, so an overlay keeps calling its own
# copy, and its calls into ST.EXE (undefined in its objects) are left alone.
#
#   NM, OBJCOPY  the tools (llvm's or binutils')
#   PREFIX       fdat_012_
#   OBJECTS      the overlay's compiled objects
#   OUTPUTS      the renamed objects to write, one per object, in the same order
#   MAP          where to write the rename list (old new, one per line)

cmake_minimum_required(VERSION 3.20)
list(LENGTH OBJECTS count)
list(LENGTH OUTPUTS out_count)
if(NOT count EQUAL out_count)
    message(FATAL_ERROR "overlay_rename: ${count} objects but ${out_count} outputs")
endif()

set(names)
foreach(object IN LISTS OBJECTS)
    execute_process(COMMAND ${NM} --defined-only --extern-only --format=just-symbols ${object}
        OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "overlay_rename: ${NM} failed on ${object}:\n${err}")
    endif()
    string(REPLACE "\n" ";" lines "${out}")
    foreach(name IN LISTS lines)
        string(STRIP "${name}" name)
        if(name STREQUAL "")
            continue()
        endif()
        list(APPEND names ${name})
    endforeach()
endforeach()
list(REMOVE_DUPLICATES names)
list(SORT names)

# Sanitizer instrumentation (the ASan builds, docs/SANITIZERS.md) defines symbols of its own in each object:
# - ___asan_globals_registered (ELF): one flag for the whole program that every module constructor shares,
#   so that the asan_globals section (all of the program's globals) is registered once. Renamed, each
#   image would get a flag of its own and register every global again (an odr-violation per global).
#   It, the runtimes' other names (__asan_*, __ubsan_*, __sancov_*) and section bounds keep their names.
# - __odr_asan_gen_<global>: a global's ODR indicator. It follows its global: __odr_asan_gen_<PREFIX><global>.
set(map "")
foreach(name IN LISTS names)
    if(name MATCHES "^_?__(asan|ubsan|sancov|tsan|msan|hwasan)" OR name MATCHES "^__(start|stop)_"
            OR name MATCHES "^asan\\.")
        continue()
    elseif(name MATCHES "^__odr_asan_gen_(.+)$")
        string(APPEND map "${name} __odr_asan_gen_${PREFIX}${CMAKE_MATCH_1}\n")
    else()
        string(APPEND map "${name} ${PREFIX}${name}\n")
    endif()
endforeach()
get_filename_component(dir ${MAP} DIRECTORY)
file(MAKE_DIRECTORY ${dir})
file(WRITE ${MAP} "${map}")

math(EXPR last "${count} - 1")
foreach(i RANGE ${last})
    list(GET OBJECTS ${i} object)
    list(GET OUTPUTS ${i} output)
    execute_process(COMMAND ${OBJCOPY} --redefine-syms=${MAP} ${object} ${output}
        ERROR_VARIABLE err RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "overlay_rename: ${OBJCOPY} failed on ${object}:\n${err}")
    endif()
endforeach()
