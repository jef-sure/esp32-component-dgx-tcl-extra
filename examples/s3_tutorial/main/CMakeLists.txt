idf_component_register(SRCS "main.c" PRIV_REQUIRES esp_driver_gpio)
if(DGX_TUTORIAL_LESSON MATCHES "^(05_button|09_preferences)$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TUTORIAL_GPIO_EVENTS=1)
endif()
# Give every selected script the same asset name without duplicating main.c.
configure_file("${CMAKE_CURRENT_LIST_DIR}/lessons/${DGX_TUTORIAL_LESSON}.tcl" "${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl" COPYONLY)
dgx_tcl_need("${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl")
