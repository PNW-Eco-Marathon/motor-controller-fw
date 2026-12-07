#---------------------------------------------------------------------------------------
# gates_off: bench safety image, all six gate pins held LOW, nothing switches
#   cmake --build build --target gates_off
#   python scripts/sem_tool.py flash --target gates_off
#---------------------------------------------------------------------------------------
add_executable(gates_off EXCLUDE_FROM_ALL gates_off.c)
target_compile_options(gates_off PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(gates_off PRIVATE teensy4_core)
set_target_properties(gates_off PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})  # next to the main .hex, where sem_tool.py looks
teensy_firmware(gates_off)
