# Screen lessons of the ESP32-S3 tutorial: the display comes from jef-sure/boards by the board chosen
# at build time, and the logic of each lesson is a Tcl script in main/lessons.
#
#     python3 managed_components/jef-sure__boards/tools/board_select.py tutorial_st77916 .
#     idf.py -B build/tutorial_st77916 -D SDKCONFIG=sdkconfig.tutorial_st77916 -D BOARD=tutorial_st77916 \
#         -D DGX_TUTORIAL_LESSON=12_animation build flash monitor
#
cmake_minimum_required(VERSION 3.22)

set(DGX_TUTORIAL_LESSON "12_animation" CACHE STRING "Name of the Tcl lesson to build")
set_property(CACHE DGX_TUTORIAL_LESSON PROPERTY STRINGS 12_animation 18_clock)
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/main/lessons/${DGX_TUTORIAL_LESSON}.tcl")
    message(FATAL_ERROR "Unknown Tcl lesson: ${DGX_TUTORIAL_LESSON}")
endif()

# BOARD=<board> builds with sdkconfig.defaults.<board>, which board_select.py of jef-sure/boards writes,
# then with the example's own sdkconfig.defaults. A -D SDKCONFIG_DEFAULTS=... on the command line wins.
set(BOARD "" CACHE STRING "a board of this project: its file sdkconfig.defaults.<board>")
if(NOT SDKCONFIG_DEFAULTS AND BOARD)
    if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.${BOARD})
        message(FATAL_ERROR "no sdkconfig.defaults.${BOARD} here: run board_select.py ${BOARD} . of jef-sure/boards")
    endif()
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults.${BOARD};sdkconfig.defaults")
elseif(NOT BOARD AND NOT SDKCONFIG)
    set(SDKCONFIG ${CMAKE_BINARY_DIR}/sdkconfig)
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# each board has its lock of the components beside the project
if(BOARD)
    idf_build_set_property(DEPENDENCIES_LOCK ${CMAKE_CURRENT_LIST_DIR}/dependencies.lock.${BOARD})
endif()
project(dgx_tcl_s3_tutorial_screen)
