#---------------------------------------------------------------------------------------
# FreeRTOS kernel import (same structure as bk4000tgv2)
#
#   include(FreeRTOS_Kernel_import)
#   import_freertos(libs/middleware/freertos/FreeRTOS-KernelV11.2.0)
#
# Port GCC_ARM_CM4F: correct for the i.MX RT1062 Cortex-M7 with FPv5-D16. (ARM_CM7/r0p1 is
# only for the early r0p0/r0p1 erratum silicon; the CM4F port asserts on those parts.)
#---------------------------------------------------------------------------------------
function(import_freertos FREERTOS_DIR)
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${FREERTOS_DIR}/tasks.c)
        message(FATAL_ERROR "FreeRTOS kernel not found in ${FREERTOS_DIR}. "
            "Extract libs/middleware/freertos/FreeRTOS-KernelV11.2.0.zip there "
            "(cd libs/middleware/freertos && tar -xf FreeRTOS-KernelV11.2.0.zip).")
    endif()

    add_library(freertos_config INTERFACE)

    target_sources(freertos_config INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/freertos_config/FreeRTOSConfig.h)
    target_include_directories(freertos_config INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/freertos_config)
    target_link_libraries(freertos_config INTERFACE teensy4_core)

    set(FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "")
    set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS Heap Implementation")
    add_subdirectory(${FREERTOS_DIR})
    target_link_libraries(freertos_kernel PUBLIC freertos_config)
    target_link_libraries(freertos_kernel_port PUBLIC freertos_config)

    add_library(freertos INTERFACE)
    target_link_libraries(freertos INTERFACE freertos_kernel)
endfunction()
