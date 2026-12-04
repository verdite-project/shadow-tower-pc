# The decomp with the port's patches applied (patches/decomp/*.patch, in name order), staged in the
# build folder: decomp/ itself is never edited. Each configure stages a fresh copy, then syncs it into
# the compiled copy so that only the files whose content changed are rebuilt.
#
# The patches are decomp commits that wait to be merged upstream (git format-patch of a decomp branch,
# docs/BUILDING.md). When the submodule is moved past them, they are deleted.

function(st_stage_decomp decomp out patches)
    find_package(Git REQUIRED)
    set(stage ${out}_stage)
    # decomp/ must be at its pin, unedited: an edit there would be compiled without being in a patch
    execute_process(COMMAND ${GIT_EXECUTABLE} -C ${decomp} status --porcelain -- src include config
        OUTPUT_VARIABLE edits OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE rc ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "git status failed in ${decomp}:\n${err}")
    endif()
    if(NOT "${edits}" STREQUAL "")
        message(FATAL_ERROR "decomp/ has local changes:\n${edits}\nPC edits to the decomp go in patches/decomp/.")
    endif()

    file(REMOVE_RECURSE ${stage})
    file(MAKE_DIRECTORY ${stage})
    # what the port compiles: ST's and the overlays' sources, the headers, units.toml
    file(MAKE_DIRECTORY ${stage}/src)
    file(COPY ${decomp}/src/game ${decomp}/src/maps ${decomp}/src/units DESTINATION ${stage}/src
        NO_SOURCE_PERMISSIONS)
    file(COPY ${decomp}/include ${decomp}/config DESTINATION ${stage} NO_SOURCE_PERMISSIONS)
    execute_process(COMMAND ${GIT_EXECUTABLE} init -q WORKING_DIRECTORY ${stage}
        RESULT_VARIABLE rc OUTPUT_VARIABLE log ERROR_VARIABLE log)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "git init failed in ${stage}:\n${log}")
    endif()
    foreach(patch IN LISTS patches)
        execute_process(COMMAND ${GIT_EXECUTABLE} apply --whitespace=nowarn ${patch}
            WORKING_DIRECTORY ${stage} RESULT_VARIABLE rc OUTPUT_VARIABLE log ERROR_VARIABLE log)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "patch ${patch} does not apply to decomp/ at its pin:\n${log}")
        endif()
    endforeach()
    file(REMOVE_RECURSE ${stage}/.git)

    # sync: copy_if_different keeps the timestamps (and objects) of unchanged files
    file(GLOB_RECURSE staged RELATIVE ${stage} ${stage}/*)
    foreach(rel IN LISTS staged)
        get_filename_component(dir ${out}/${rel} DIRECTORY)
        file(MAKE_DIRECTORY ${dir})
        file(COPY_FILE ${stage}/${rel} ${out}/${rel} ONLY_IF_DIFFERENT)
    endforeach()
    # files a patch removed
    file(GLOB_RECURSE compiled RELATIVE ${out} ${out}/*)
    foreach(rel IN LISTS compiled)
        if(NOT EXISTS ${stage}/${rel})
            file(REMOVE ${out}/${rel})
        endif()
    endforeach()
    list(LENGTH patches count)
    message(STATUS "decomp: staged in ${out} with ${count} patch(es) from patches/decomp/")
endfunction()
