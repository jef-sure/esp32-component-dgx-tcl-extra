# The pack of files res/ for the checks, a web page, a WAV file, an MP3 file and the file of sounds of sounds/, made here for it, and
# the same sounds built into the program. Included after idf_component_register() by the test firmware and by test/linux.
set(here "${CMAKE_CURRENT_LIST_DIR}")
set(pack "${CMAKE_CURRENT_BINARY_DIR}/res")
file(REMOVE_RECURSE "${pack}")
file(COPY "${here}/res/" DESTINATION "${pack}")
file(COPY "${here}/sounds/beep.wav" DESTINATION "${pack}/sounds")
target_sources(${COMPONENT_LIB} PRIVATE "${here}/test_pack.c")
target_include_directories(${COMPONENT_LIB} PRIVATE "${here}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE DGX_EXTRA_ROMFS_TEST=1)
if(CONFIG_DGX_TCL_EXTRA_SYNTH)
    fm_synth_sounds("${here}/sounds" PREFIX TEST)
    idf_build_get_property(python PYTHON)
    execute_process(COMMAND ${python} -I -B "$ENV{FM_SYNTHESIZER_DIR}/tools/fm_synth_sounds.py"
            "${here}/sounds" -o "${pack}/sounds/test.bin" -H "${CMAKE_CURRENT_BINARY_DIR}/pack_sounds.h" --prefix PACK
        RESULT_VARIABLE made)
    if(NOT made EQUAL 0)
        message(FATAL_ERROR "the file of sounds of the pack was not made")
    endif()
    # the same file with a damaged first sound: 2^32 - 1 samples
    execute_process(COMMAND ${python} -I -c "import sys; b = bytearray(open(sys.argv[1], 'rb').read()); b[16:20] = b'\\xff' * 4; open(sys.argv[2], 'wb').write(b)"
            "${pack}/sounds/test.bin" "${pack}/sounds/damaged.bin"
        COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${here}/sounds/tune.mml" "${here}/sounds/round.mml")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${here}/sounds/beep.wav" "${here}/res/www/index.html" "${here}/res/www/empty.css"
    "${here}/res/sounds/tone.mp3")
dgx_romfs_create_partition_image(res "${pack}" FLASH_IN_PROJECT)
