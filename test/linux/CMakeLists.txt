# The component on the computer, the linux target of ESP-IDF; run.py runs the program built here.
cmake_minimum_required(VERSION 3.16)

# The checkouts under their registry names, as test/firmware has them.
get_filename_component(extra_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(dgx_dir "${extra_dir}/../esp32-component-dgx" ABSOLUTE)
foreach(name dgx dgx-tcl-extra)
    if(name STREQUAL "dgx")
        set(source_dir "${dgx_dir}")
    else()
        set(source_dir "${extra_dir}")
    endif()
    set(component_dir "${CMAKE_BINARY_DIR}/jef-sure__${name}")
    file(MAKE_DIRECTORY "${component_dir}")
    file(GLOB entries RELATIVE "${source_dir}" "${source_dir}/*")
    foreach(entry IN LISTS entries)
        if(NOT entry MATCHES "^(examples|test|build|build-.*|managed_components|dist)$" AND NOT EXISTS "${component_dir}/${entry}")
            file(CREATE_LINK "${source_dir}/${entry}" "${component_dir}/${entry}" SYMBOLIC)
        endif()
    endforeach()
    list(APPEND EXTRA_COMPONENT_DIRS "${component_dir}")
endforeach()

set(COMPONENTS main)
set(CMAKE_EXE_LINKER_FLAGS "-B/usr/bin/") # the linker of the computer, not that of a chip first in PATH
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")
project(dgx_tcl_extra_linux)
