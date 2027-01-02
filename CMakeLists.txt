cmake_minimum_required(VERSION 3.20)
project(cpuemu LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "cpuemu supports Windows only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(cpuemu_lib STATIC cpuemu/source/library.cpp)
include(GNUInstallDirs)

target_include_directories(cpuemu_lib
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/cpuemu/source>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu)
if(MSVC)
    target_compile_options(cpuemu_lib PRIVATE /W3 /EHsc)
endif()

add_executable(cpuemu-main cpuemu/main.cpp)
target_link_libraries(cpuemu-main PRIVATE cpuemu_lib)
target_include_directories(cpuemu-main PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu)
target_compile_definitions(cpuemu-main PRIVATE _CRT_SECURE_NO_WARNINGS)

set(CPUEMU_BIN_DIR ${CMAKE_BINARY_DIR}/bin)
set_target_properties(cpuemu_lib PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CPUEMU_BIN_DIR} OUTPUT_NAME cpuemu-lib)
set_target_properties(cpuemu-main PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CPUEMU_BIN_DIR})

add_custom_command(TARGET cpuemu_lib POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/cpuemu/source/cpuemu.h
            ${CPUEMU_BIN_DIR}/cpuemu.h)

install(TARGETS cpuemu_lib EXPORT cpuemuTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(TARGETS cpuemu-main
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES cpuemu/source/cpuemu.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT cpuemuTargets
    NAMESPACE cpuemu::
    FILE cpuemuTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/cpuemu)
install(FILES cmake/cpuemuConfig.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/cpuemu)
