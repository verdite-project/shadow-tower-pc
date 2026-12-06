# The F1 menu's settings (docs/F1_MENU.md, "Tests"): a run changes settings as the menu does (--ui-set) over a copy
# of tools/state_tests/menu_settings.ini; the file must then hold the new values on the same lines, keep its
# comments, its other keys and its unknown key, and gain the changed keys it lacked. A second run reads it back.
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -DSRC=tools/state_tests/menu_settings.ini -P menu_settings.cmake
foreach(v EXE DIR DISC SRC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "menu_settings: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ini ${DIR}/menu_settings.ini)
configure_file(${SRC} ${ini} COPYONLY)
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 400
        --render-settings ${ini} --ui-set 100:msaa=8,120:filter=3point,140:volume=40,160:renderer=native,180:aspect=16:9,200:automap=1,220:automap_minimap_corner=3,240:automap_fog_reach=5,260:automap_cheat_ids=1,280:automap_cheat_secrets=1
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/menu_settings_1.log ERROR_FILE ${DIR}/menu_settings_1.log)
file(READ ${ini} text)
foreach(want "# the menu's test file" "msaa = 8  # a comment after the value" "filter = 3point\n" "renderer = native\n"
        "not_a_key = 1" "draw_distance = 2" "volume = 40\n" "aspect = 16:9\n"
        "automap = 1\n" "automap_minimap_corner = 3\n" "automap_fog_reach = 5\n"
        "automap_cheat_ids = 1\n" "automap_cheat_secrets = 1\n")
    string(FIND "${text}" "${want}" at)
    if(at LESS 0)
        message(FATAL_ERROR "menu_settings: '${want}' is not in the written file:\n${text}")
    endif()
endforeach()
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 60
        --render-settings ${ini}
    RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(FIND "${out}" "native: modern; msaa 8, supersample 1, aspect 1.778, scale 0, filter 3point / 2d nearest" at)
if(at LESS 0)
    message(FATAL_ERROR "menu_settings: the written file does not read back:\n${out}")
endif()
message("${text}")
