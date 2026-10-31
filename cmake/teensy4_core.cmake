#---------------------------------------------------------------------------------------
# PJRC Teensy 4 core (startup, boot data/FCB, linker script, USB stack, imxrt.h)
#
# Source selection:
#   -DTEENSY_CORE_DIR=<path to cores/teensy4>   use a local copy (e.g. from Teensyduino:
#        %LOCALAPPDATA%/Arduino15/packages/teensy/hardware/avr/<ver>/cores/teensy4)
#   otherwise the core is fetched from GitHub at the pinned tag below (needs git + network
#   on first configure only; cached in build/_deps afterwards).
#---------------------------------------------------------------------------------------
set(TEENSY_CORE_GIT_TAG "1.62" CACHE STRING "PaulStoffregen/cores git tag")

if(NOT TEENSY_CORE_DIR)
    include(FetchContent)
    FetchContent_Declare(teensy_cores
        GIT_REPOSITORY https://github.com/PaulStoffregen/cores.git
        GIT_TAG        ${TEENSY_CORE_GIT_TAG}
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  _no_cmake_)      # download only, we build it ourselves below
    message(STATUS "Teensy core tag ${TEENSY_CORE_GIT_TAG} (fetched on first configure)")
    FetchContent_MakeAvailable(teensy_cores)
    set(TEENSY_CORE_DIR ${teensy_cores_SOURCE_DIR}/teensy4)
endif()

if(NOT EXISTS ${TEENSY_CORE_DIR}/imxrt1062.ld)
    message(FATAL_ERROR "Teensy 4 core not found at ${TEENSY_CORE_DIR}")
endif()
message(STATUS "Teensy core: ${TEENSY_CORE_DIR}")

# Teensy 4.0 linker script: 2 MB FlexSPI flash @0x60000000, ITCM/DTCM 512K, OCRAM 512K
set(TEENSY_LINKER_SCRIPT ${TEENSY_CORE_DIR}/imxrt1062.ld)

file(GLOB TEENSY_CORE_SOURCES
    ${TEENSY_CORE_DIR}/*.c
    ${TEENSY_CORE_DIR}/*.cpp
    ${TEENSY_CORE_DIR}/*.S)
# We provide our own main() in src/main.cpp (no Arduino setup()/loop())
list(FILTER TEENSY_CORE_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")

# Board definitions shared by the core and our code
set(TEENSY_DEFINITIONS
    __IMXRT1062__
    ARDUINO_TEENSY40
    TEENSYDUINO=162
    ARDUINO=10813
    F_CPU=${TEENSY_F_CPU}
    ${TEENSY_USB_TYPE}
    LAYOUT_US_ENGLISH)

add_library(teensy4_core STATIC ${TEENSY_CORE_SOURCES})
target_include_directories(teensy4_core SYSTEM PUBLIC ${TEENSY_CORE_DIR})
target_compile_definitions(teensy4_core PUBLIC ${TEENSY_DEFINITIONS})
target_compile_options(teensy4_core PRIVATE -w)                 # third-party: silence warnings
target_compile_options(teensy4_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)
target_link_options(teensy4_core INTERFACE -T${TEENSY_LINKER_SCRIPT})
target_link_libraries(teensy4_core INTERFACE m stdc++)
