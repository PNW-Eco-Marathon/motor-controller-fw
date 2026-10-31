add_library(hal_adc STATIC hal_adc.c)
target_include_directories(hal_adc PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(hal_adc PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(hal_adc PUBLIC teensy4_core)
