add_library(motor_control STATIC
    motor_control.c)
target_include_directories(motor_control PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(motor_control PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(motor_control PUBLIC hal_adc bsp_teensy40 rtos freertos)
