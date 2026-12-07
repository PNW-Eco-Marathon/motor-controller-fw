########################################
#  SEM Motor Controller firmware       #
#  Target: Teensy 4.0 (i.MX RT1062)    #
#  Language: C11 (gnu11)               #
########################################
cmake_minimum_required(VERSION 3.25)

set(LIBS_DIR    ${CMAKE_CURRENT_LIST_DIR}/libs)
set(BSP_DIR     ${LIBS_DIR}/bsp)
set(MIDDLEWARE_DIR ${LIBS_DIR}/middleware)
set(HAL_DIR     ${LIBS_DIR}/hal)
set(MODULES_DIR ${CMAKE_CURRENT_LIST_DIR}/src)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)

# Toolchain (must be set before project())
set(COMPILER_VERSION arm-gnu-toolchain-15.2.rel1)
set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/toolchain.cmake" CACHE PATH "toolchain file")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug or Release" FORCE)
endif()

project(sem_motor_controller C CXX ASM)   # CXX only for the PJRC core, our code is C

set(CMAKE_C_STANDARD   11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_EXTENSIONS   ON)    # gnu11 / gnu++17, required by the Teensy core
set(CMAKE_CXX_EXTENSIONS ON)

#---------------------------------------------------------------------------------------
# Board options
#---------------------------------------------------------------------------------------
set(TEENSY_F_CPU    600000000  CACHE STRING "CPU clock in Hz (600 MHz default, 816 needs cooling)")
set(TEENSY_USB_TYPE USB_SERIAL CACHE STRING "USB device type (USB_SERIAL keeps soft-reboot flashing working)")

include(${CMAKE_CURRENT_LIST_DIR}/versioning.cmake)
include(teensy4_core)

# FreeRTOS (kernel sources live in the repo, like bk4000tgv2)
include(${CMAKE_CURRENT_LIST_DIR}/FreeRTOS_Kernel_import.cmake)
import_freertos(libs/middleware/freertos/FreeRTOS-KernelV11.2.0)

#---------------------------------------------------------------------------------------
# Project-wide warnings for OUR code only (the core is compiled with -w)
#---------------------------------------------------------------------------------------
set(PROJECT_WARNINGS
    -Wall -Wextra -Wshadow -Wformat=2 -Wfloat-equal -Wpointer-arith
    -Wcast-align -Wundef -Wmissing-declarations -Wno-unused-parameter
    -fmax-errors=5
    $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes -Wmissing-prototypes -Wbad-function-cast>)

#---------------------------------------------------------------------------------------
# Modules
#---------------------------------------------------------------------------------------
add_subdirectory(${HAL_DIR}/adc)
add_subdirectory(${BSP_DIR}/teensy40)
add_subdirectory(${MIDDLEWARE_DIR}/rtos)
add_subdirectory(${MODULES_DIR}/tasks)

#---------------------------------------------------------------------------------------
# Application firmware
#---------------------------------------------------------------------------------------
set(FIRMWARE_TARGET sem_motor_controller)
add_executable(${FIRMWARE_TARGET}
    ${MODULES_DIR}/main.c)
target_include_directories(${FIRMWARE_TARGET} PRIVATE ${MODULES_DIR} ${CMAKE_BINARY_DIR}/generated)
target_compile_options(${FIRMWARE_TARGET} PRIVATE ${PROJECT_WARNINGS})
target_link_libraries(${FIRMWARE_TARGET} PRIVATE tasks rtos bsp_teensy40 hal_adc freertos teensy4_core)

#---------------------------------------------------------------------------------------
# Blank image used by "erase": wipes the application, keeps USB serial alive so the
# next flash still works with a soft reboot (no button press needed)
#---------------------------------------------------------------------------------------
add_executable(blank tools/blank/blank.c)
target_link_libraries(blank PRIVATE teensy4_core)

include(firmware_targets)
teensy_firmware(${FIRMWARE_TARGET})
teensy_firmware(blank)

#---------------------------------------------------------------------------------------
# Bench test images (not built by default: cmake --build build --target <name>)
#---------------------------------------------------------------------------------------
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/test/sine_lut)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/test/hall_log)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/test/gates_off)
