#---------------------------------------------------------------------------------------
# ARM GNU toolchain for Teensy 4.0 (NXP i.MX RT1062, Cortex-M7 @ 600 MHz)
#
# Toolchain lookup order:
#   1. ARM_TOOLCHAIN_DIR env var        -> <dir>/bin/arm-none-eabi-gcc
#   2. DEV_TOOLS env var                -> $DEV_TOOLS/compilers/<COMPILER_VERSION>/bin
#                                          (same layout as the bk4000tgv2 project)
#   3. arm-none-eabi-gcc found on PATH
#---------------------------------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)

set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR ARM)

set(TOOLCHAIN arm-none-eabi)
if(NOT COMPILER_VERSION)
    set(COMPILER_VERSION arm-gnu-toolchain-15.2.rel1)
endif()

if(WIN32 OR CMAKE_HOST_WIN32)
    set(TOOLCHAIN_EXT ".exe")
else()
    set(TOOLCHAIN_EXT "")
endif()

if(DEFINED ENV{ARM_TOOLCHAIN_DIR})
    file(TO_CMAKE_PATH "$ENV{ARM_TOOLCHAIN_DIR}" TOOLCHAIN_PREFIX)
elseif(DEFINED ENV{DEV_TOOLS} AND EXISTS "$ENV{DEV_TOOLS}/compilers/${COMPILER_VERSION}")
    file(TO_CMAKE_PATH "$ENV{DEV_TOOLS}/compilers/${COMPILER_VERSION}" TOOLCHAIN_PREFIX)
else()
    find_program(_ARM_GCC ${TOOLCHAIN}-gcc)
    if(NOT _ARM_GCC)
        message(FATAL_ERROR
            "arm-none-eabi-gcc not found. Set ARM_TOOLCHAIN_DIR, or DEV_TOOLS "
            "(expects DEV_TOOLS/compilers/${COMPILER_VERSION}), or add it to PATH.")
    endif()
    get_filename_component(_ARM_BIN ${_ARM_GCC} DIRECTORY)
    get_filename_component(TOOLCHAIN_PREFIX ${_ARM_BIN} DIRECTORY)
endif()
set(TOOLCHAIN_BIN_DIR ${TOOLCHAIN_PREFIX}/bin)

# Compiler test with a static library (no linker script available at that point)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER   ${TOOLCHAIN_BIN_DIR}/${TOOLCHAIN}-gcc${TOOLCHAIN_EXT} CACHE INTERNAL "C Compiler")
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_BIN_DIR}/${TOOLCHAIN}-g++${TOOLCHAIN_EXT} CACHE INTERNAL "C++ Compiler")
set(CMAKE_ASM_COMPILER ${TOOLCHAIN_BIN_DIR}/${TOOLCHAIN}-gcc${TOOLCHAIN_EXT} CACHE INTERNAL "ASM Compiler")
set(CMAKE_OBJCOPY      ${TOOLCHAIN_BIN_DIR}/${TOOLCHAIN}-objcopy${TOOLCHAIN_EXT} CACHE INTERNAL "objcopy")
set(CMAKE_SIZE         ${TOOLCHAIN_BIN_DIR}/${TOOLCHAIN}-size${TOOLCHAIN_EXT} CACHE INTERNAL "size")

#---------------------------------------------------------------------------------------
# CPU flags (from PJRC boards.txt, teensy40)
#   -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-d16  -> double-precision HW FPU
#---------------------------------------------------------------------------------------
set(MCU_FLAGS "-mthumb -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-d16")
set(COMMON_FLAGS "${MCU_FLAGS} -ffunction-sections -fdata-sections -g")

set(CMAKE_C_FLAGS   "${COMMON_FLAGS}" CACHE INTERNAL "C Compiler options")
set(CMAKE_CXX_FLAGS "${COMMON_FLAGS} -fno-exceptions -fpermissive -fno-rtti -fno-threadsafe-statics -felide-constructors -Wno-error=narrowing" CACHE INTERNAL "C++ Compiler options")
set(CMAKE_ASM_FLAGS "${MCU_FLAGS} -x assembler-with-cpp" CACHE INTERNAL "ASM Compiler options")
set(CMAKE_EXE_LINKER_FLAGS "${MCU_FLAGS} -Wl,--gc-sections,--relax -Wl,--no-warn-rwx-segments" CACHE INTERNAL "Linker options")

# Debug: -Og keeps code debuggable; Release: -O2 is what Teensyduino uses by default
set(CMAKE_C_FLAGS_DEBUG     "-Og" CACHE INTERNAL "")
set(CMAKE_CXX_FLAGS_DEBUG   "-Og" CACHE INTERNAL "")
set(CMAKE_C_FLAGS_RELEASE   "-O2" CACHE INTERNAL "")
set(CMAKE_CXX_FLAGS_RELEASE "-O2" CACHE INTERNAL "")

set(CMAKE_FIND_ROOT_PATH ${TOOLCHAIN_PREFIX}/${TOOLCHAIN})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
