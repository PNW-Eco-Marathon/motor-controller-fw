#---------------------------------------------------------------------------------------
# sine_test: standalone bench image, 3-phase LUT sine PWM for the oscilloscope (no motor)
#   cmake --build build --target sine_test
#   python scripts/sem_tool.py flash --target sine_test
# Regenerate the table: python test/sine_lut/gen_sine_lut.py [--steps N]
#---------------------------------------------------------------------------------------
add_executable(sine_test EXCLUDE_FROM_ALL sine_test.c)
target_include_directories(sine_test PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(sine_test PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(sine_test PRIVATE teensy4_core)
set_target_properties(sine_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})  # next to the main .hex, where sem_tool.py looks
teensy_firmware(sine_test)
