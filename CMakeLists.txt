cmake_minimum_required(VERSION 3.20)
project(cpuemu LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "cpuemu supports Windows only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(cpuemu_lib STATIC cpuemu/source/library.cpp)
target_include_directories(cpuemu_lib
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu/source
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu)
if(MSVC)
    target_compile_options(cpuemu_lib PRIVATE /W3 /EHsc)
endif()

add_executable(cpuemu-main cpuemu/main.cpp)
target_link_libraries(cpuemu-main PRIVATE cpuemu_lib)
target_include_directories(cpuemu-main PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu)
target_compile_definitions(cpuemu-main PRIVATE _CRT_SECURE_NO_WARNINGS)

set(CPUEMU_BIN_DIR ${CMAKE_BINARY_DIR}/bin)
set_target_properties(cpuemu_lib PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CPUEMU_BIN_DIR})
set_target_properties(cpuemu-main PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CPUEMU_BIN_DIR})

add_custom_command(TARGET cpuemu_lib POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu/source/cpuemu.h
            ${CPUEMU_BIN_DIR}/cpuemu.h)
