add_library(rtos STATIC rtos.c)
target_include_directories(rtos PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(rtos PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(rtos PUBLIC freertos bsp_teensy40 teensy4_core)
