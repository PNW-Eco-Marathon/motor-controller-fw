#---------------------------------------------------------------------------------------
# hall_log: standalone bench image, logs every hall edge over USB serial (no drive)
#   cmake --build build --target hall_log
#   python scripts/sem_tool.py flash --target hall_log
#   python scripts/hall_plot.py --revs 1
#---------------------------------------------------------------------------------------
add_executable(hall_log EXCLUDE_FROM_ALL hall_log.c)
target_compile_options(hall_log PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(hall_log PRIVATE teensy4_core)
set_target_properties(hall_log PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})  # next to the main .hex, where sem_tool.py looks
teensy_firmware(hall_log)
