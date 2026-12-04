# Reads the decomp's build units (decomp/config/units.toml): which files make up each retail object of
# each image, and the compile-time switches an object was built with. units.toml is the authority on what
# ST.EXE and the FDAT overlays are made of; the port compiles the same objects (docs/ARCHITECTURE.md).
#
# st_read_units(<units.toml>) sets, in the caller's scope:
#   ST_UNITS                        every unit name, in file order
#   ST_UNIT_<name>_IMAGE            its image ("ST.EXE", "FDAT_012.BIN", ...)
#   ST_UNIT_<name>_SOURCES          its source files, relative to the decomp root, in link order
#   ST_UNIT_<name>_DEFINES          its `defines` entries
#   ST_IMAGE_UNITS_<image>          the units of one image, in link order (dots in the image name
#                                   become underscores: ST_IMAGE_UNITS_ST_EXE, ST_IMAGE_UNITS_FDAT_012_BIN)
#
# The file is TOML, but units.toml only uses a small part of it: [[unit]] tables of `key = "string"` and
# `key = ["string", ...]` (arrays may span lines). Anything else in a [[unit]] block is ignored.

function(_st_toml_value block key out)
    # a string value
    if(block MATCHES "\n${key} = \"([^\"]*)\"")
        set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
        return()
    endif()
    # an array of strings (possibly over several lines)
    if(block MATCHES "\n${key} = \\[([^]]*)\\]")
        set(items "${CMAKE_MATCH_1}")
        string(REGEX MATCHALL "\"[^\"]*\"" items "${items}")
        set(list)
        foreach(item ${items})
            string(REGEX REPLACE "^\"(.*)\"$" "\\1" item "${item}")
            list(APPEND list "${item}")
        endforeach()
        set(${out} "${list}" PARENT_SCOPE)
        return()
    endif()
    set(${out} "" PARENT_SCOPE)
endfunction()

function(st_read_units toml)
    file(READ "${toml}" text)
    # comments out (none sits inside a string in units.toml)
    string(REGEX REPLACE "#[^\n]*" "" text "${text}")
    # CMake lists split on ';': none appears in units.toml outside comments, but make sure
    string(REPLACE ";" "" text "${text}")
    string(REPLACE "[[unit]]" ";" blocks "${text}")
    list(POP_FRONT blocks) # the profiles before the first unit
    set(units)
    set(images)
    foreach(block IN LISTS blocks)
        set(block "\n${block}")
        _st_toml_value("${block}" unit name)
        _st_toml_value("${block}" image image)
        _st_toml_value("${block}" source source)
        _st_toml_value("${block}" sources sources)
        _st_toml_value("${block}" defines defines)
        if(name STREQUAL "" OR image STREQUAL "")
            message(FATAL_ERROR "units.toml: a [[unit]] without unit or image:\n${block}")
        endif()
        if(source STREQUAL "")
            set(source "${sources}")
        endif()
        if(source STREQUAL "")
            message(FATAL_ERROR "units.toml: unit ${name} names no source")
        endif()
        string(MAKE_C_IDENTIFIER "${image}" image_key)
        list(APPEND units "${name}")
        list(APPEND ST_IMAGE_UNITS_${image_key} "${name}")
        list(APPEND images "${image_key}")
        set(ST_UNIT_${name}_IMAGE "${image}" PARENT_SCOPE)
        set(ST_UNIT_${name}_SOURCES "${source}" PARENT_SCOPE)
        set(ST_UNIT_${name}_DEFINES "${defines}" PARENT_SCOPE)
    endforeach()
    list(REMOVE_DUPLICATES images)
    foreach(image_key IN LISTS images)
        set(ST_IMAGE_UNITS_${image_key} "${ST_IMAGE_UNITS_${image_key}}" PARENT_SCOPE)
    endforeach()
    set(ST_UNITS "${units}" PARENT_SCOPE)
endfunction()
