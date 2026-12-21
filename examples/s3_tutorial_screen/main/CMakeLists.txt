idf_component_register(SRCS "main.c")
if(DGX_TUTORIAL_LESSON STREQUAL "18_clock")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TUTORIAL_BOARD_SETUP=1)
endif()
# Give every selected script the same asset name without duplicating main.c.
configure_file("${CMAKE_CURRENT_LIST_DIR}/lessons/${DGX_TUTORIAL_LESSON}.tcl" "${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl" COPYONLY)
dgx_tcl_need("${CMAKE_CURRENT_BINARY_DIR}/lesson.tcl")
# jef-sure/boards gives the fonts the size of the chosen display.
dgx_font_need(font SIZE 18px POSTSCRIPT DejaVuSans BITS 4 LETTERS " 0123456789:./-abcdefghijklmnopqrstuvwxyzADFJMNOSTW")
dgx_font_need(big SIZE 44px POSTSCRIPT DejaVuSans-Bold BITS 4 LETTERS " 0123456789:")
