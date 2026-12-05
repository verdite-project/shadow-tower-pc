# A quick save loaded from its save image (docs/SAVE_STATES.md, "Quick saves"), as after an update:
# run 1 teleports to area 3 and quick-saves; run 2 starts a new game and loads the image with
# --quick-image-only (the exact state beside it is not used). The game must say it put the player
# back in area 3 where the save says (port_quick_done checks the area and the position).
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -P quick_round_trip.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "quick_round_trip: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(q ${DIR}/quick_image.stquick)
file(REMOVE ${q} ${DIR}/quick_image.ststate)
set(common --disc ${DISC} --headless --no-audio --skip-frontend)
execute_process(COMMAND ${EXE} ${common} --max-vblanks 700 --teleport 3:2 --quick-save-at 600:${q}
    OUTPUT_VARIABLE out1 ERROR_VARIABLE out1)
if(NOT EXISTS ${q} OR NOT out1 MATCHES "Quick saved: [^\n]*[(]area 3[)]")
    message(FATAL_ERROR "run 1 made no quick save in area 3:\n${out1}")
endif()
execute_process(COMMAND ${EXE} ${common} --max-vblanks 900 --quick-image-only --quick-load ${q}
    OUTPUT_VARIABLE out2 ERROR_VARIABLE out2)
string(REGEX MATCH "Quick loaded[^\n]*" line "${out2}")
message("${line}")
if(NOT line MATCHES "[(]area 3, HP" OR out2 MATCHES "this build's exact state")
    message(FATAL_ERROR "the save image did not put the player back:\n${out2}")
endif()
