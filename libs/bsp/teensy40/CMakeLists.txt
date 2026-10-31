add_library(bsp_teensy40 STATIC bsp.c)
target_include_directories(bsp_teensy40 PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_options(bsp_teensy40 PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(bsp_teensy40 PUBLIC hal_adc teensy4_core)
