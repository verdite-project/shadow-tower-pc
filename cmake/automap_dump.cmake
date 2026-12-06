# The automap's floor plans (docs/AUTOMAP.md, "Tests"): a run teleports into area 12 and dumps every area's plan from
# the disc (--automap-dump); it fails itself when an area has no plan, the player's area built from memory differs
# from the disc's or the player is not on its floor, or the markers do not check out (each area's census off the disc,
# the player's area's from memory, and every way out with a way back). Each area's floor cells must then be within 5% of
# tools/automap/expected_counts.tsv (the plan builder changed: look at the pictures, then write the new counts).
#
#   cmake -DEXE=shadowtower -DDIR=out/test_automap -DDISC=... -DEXPECTED=tools/automap/expected_counts.tsv
#         -P automap_dump.cmake
foreach(v EXE DIR DISC EXPECTED)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "automap_dump: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --teleport 12:1
        --max-vblanks 3000 --automap-dump ${DIR}@900
    RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT r EQUAL 0)
    message(FATAL_ERROR "automap_dump: the run failed (${r}):\n${out}")
endif()
string(FIND "${out}" "live area 12: " at)
if(at LESS 0)
    message(FATAL_ERROR "automap_dump: no plan of the player's area:\n${out}")
endif()
# the markers (M4): each area's census off the disc (every marked object has a marker, every way out names its
# area, every key its item: the run fails itself otherwise), the player's from memory, and the way audit
# (M7) the door and gate audit: area 1's lamps (objects 15-21, gates of mode 0xfe that only animate) have no marker,
# its doors 7 and 9 (models facing along their way) are drawn across their doorways, and every marker of the area is
# shown once its floors are seen (the run fails itself when a door's is not)
foreach(want "live area 12 markers: " "ways between areas: 0 with no way back"
        "area 01: object #15 (type 29, kind 50, mode 0xfe) only animates: scenery, no marker"
        "area 01: door object #7 (yaw 3072) is turned across its doorway"
        "area 01: door object #9 (yaw 0) is turned across its doorway"
        "area 01 doors: 7, 2 turned across their doorway; 14 markers shown of 14 with the area seen; 7 scenery gates")
    string(FIND "${out}" "${want}" at)
    if(at LESS 0)
        message(FATAL_ERROR "automap_dump: no \"${want}\" in the log:\n${out}")
    endif()
endforeach()
file(STRINGS ${EXPECTED} lines REGEX "^[0-9]")
list(LENGTH lines n)
if(NOT n EQUAL 36)
    message(FATAL_ERROR "automap_dump: ${EXPECTED} lists ${n} areas, not 36")
endif()
foreach(line IN LISTS lines)
    string(REPLACE "\t" ";" f "${line}")
    list(GET f 0 area)
    list(GET f 2 want)
    if(area LESS 10)
        set(name "0${area}")
    else()
        set(name "${area}")
    endif()
    set(txt ${DIR}/area_${name}.txt)
    if(NOT EXISTS ${txt} OR NOT EXISTS ${DIR}/area_${name}.png)
        message(FATAL_ERROR "automap_dump: area ${area} was not dumped")
    endif()
    file(STRINGS ${txt} got REGEX "^floor_cells ")
    string(REGEX REPLACE "^floor_cells " "" got "${got}")
    math(EXPR diff "${got} - ${want}")
    if(diff LESS 0)
        math(EXPR diff "0 - ${diff}")
    endif()
    math(EXPR limit "${want} / 20")
    if(diff GREATER limit OR got EQUAL 0)
        message(FATAL_ERROR "automap_dump: area ${area} has ${got} floor cells, ${EXPECTED} says ${want}")
    endif()
endforeach()
message("automap_dump: 36 areas, each within 5% of ${EXPECTED}")
