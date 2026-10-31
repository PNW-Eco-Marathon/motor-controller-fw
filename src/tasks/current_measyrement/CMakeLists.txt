add_library(current_measurement STATIC
    current_measurement.c)
target_include_directories(current_measurement PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(current_measurement PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(current_measurement PUBLIC hal_adc bsp_teensy40 rtos freertos)
