#---------------------------------------------------------------------------------------
# Firmware version from version.txt + git short hash -> build/generated/version.h
#---------------------------------------------------------------------------------------
file(STRINGS "${CMAKE_SOURCE_DIR}/version.txt" version_lines)
foreach(line IN LISTS version_lines)
    if(line MATCHES "^([A-Z_]+)=(.*)$")
        set(${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
    endif()
endforeach()

set(VERSION_STRING "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}")
if(DEFINED VERSION_SUFFIX AND NOT VERSION_SUFFIX STREQUAL "")
    set(VERSION_STRING "${VERSION_STRING}-${VERSION_SUFFIX}")
endif()

execute_process(COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_HASH_RAW
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE GIT_RESULT)
if(NOT GIT_RESULT EQUAL 0 OR GIT_HASH_RAW STREQUAL "")
    set(GIT_HASH_RAW "nogit")
endif()

set(FIRMWARE_VERSION "SEM_MC_T40_v${VERSION_STRING}-g${GIT_HASH_RAW}")
message(STATUS "Firmware version: ${FIRMWARE_VERSION}")

set(VERSION_HEADER "${CMAKE_BINARY_DIR}/generated/version.h")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")
file(WRITE "${VERSION_HEADER}.tmp" "\
#ifndef VERSION_H
#define VERSION_H

#define FIRMWARE_VERSION_MAJOR   ${VERSION_MAJOR}
#define FIRMWARE_VERSION_MINOR   ${VERSION_MINOR}
#define FIRMWARE_VERSION_PATCH   ${VERSION_PATCH}
#define FIRMWARE_VERSION         \"${FIRMWARE_VERSION}\"
#define FIRMWARE_GIT_COMMIT_HASH \"${GIT_HASH_RAW}\"

#endif // VERSION_H
")
configure_file("${VERSION_HEADER}.tmp" "${VERSION_HEADER}" COPYONLY)   # only touch if changed
