#---------------------------------------------------------------------------------------
# teensy_firmware(<target>)
#   Post-build: .hex (what the Teensy bootloader takes), .bin, size report, .map
#---------------------------------------------------------------------------------------
function(teensy_firmware TARGET)
    set_target_properties(${TARGET} PROPERTIES SUFFIX ".elf")
    target_link_options(${TARGET} PRIVATE -Wl,-Map=$<TARGET_FILE_DIR:${TARGET}>/${TARGET}.map)
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O ihex -R .eeprom $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.hex
        COMMAND ${CMAKE_OBJCOPY} -O binary -R .eeprom $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}>
        COMMENT "Generating ${TARGET}.hex / .bin")
endfunction()

#---------------------------------------------------------------------------------------
# flash / erase targets  ->  cmake --build build --target flash | erase
#   They call scripts/sem_tool.py, which locates teensy_loader_cli / Teensy Loader.
#---------------------------------------------------------------------------------------
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    set(SEM_TOOL ${CMAKE_SOURCE_DIR}/scripts/sem_tool.py)
    add_custom_target(flash
        COMMAND ${Python3_EXECUTABLE} ${SEM_TOOL} flash --no-build --build-dir ${CMAKE_BINARY_DIR}
        DEPENDS ${FIRMWARE_TARGET}
        USES_TERMINAL
        COMMENT "Flashing ${FIRMWARE_TARGET}.hex to Teensy 4.0")
    add_custom_target(erase
        COMMAND ${Python3_EXECUTABLE} ${SEM_TOOL} erase --no-build --build-dir ${CMAKE_BINARY_DIR}
        DEPENDS blank
        USES_TERMINAL
        COMMENT "Erasing Teensy 4.0 application (loading blank image)")
endif()
