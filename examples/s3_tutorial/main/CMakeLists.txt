idf_component_register(SRCS "main.c" PRIV_REQUIRES esp_driver_gpio)
if(DGX_TUTORIAL_LESSON MATCHES "^(05_button|09_preferences|14_i2s_sound|15_pwm_sound)$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TUTORIAL_GPIO_EVENTS=1)
endif()
if(DGX_TUTORIAL_LESSON MATCHES "^(14_i2s_sound|15_pwm_sound)$")
    # The melody of the sound lessons is synthesized at build time and kept in flash.
    idf_build_get_property(python PYTHON)
    set(melody "${CMAKE_CURRENT_BINARY_DIR}/melody.c")
    add_custom_command(OUTPUT "${melody}"
        COMMAND "${python}" "${CMAKE_CURRENT_LIST_DIR}/make_melody.py" "${melody}"
        DEPENDS "${CMAKE_CURRENT_LIST_DIR}/make_melody.py" VERBATIM)
    target_sources(${COMPONENT_LIB} PRIVATE "${melody}")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TUTORIAL_MELODY=1)
endif()
# Give every selected script the same asset name without duplicating main.c.
configure_file("${CMAKE_CURRENT_LIST_DIR}/lessons/${DGX_TUTORIAL_LESSON}.tcl" "${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl" COPYONLY)
if(DGX_TUTORIAL_LESSON STREQUAL "13_servo")
    idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
    dgx_tcl_need("${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl" "${extra_dir}/tcl/servo.tcl")
else()
    dgx_tcl_need("${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl")
endif()
