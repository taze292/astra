cmake_minimum_required(VERSION 3.25)
project(AstraDecompiler VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(MSVC)
    set(AstraWarnings /W4 /EHsc)
else()
    set(AstraWarnings -Wall -Wextra -Wpedantic)
endif()

# Release builds optimize all files together

if(CMAKE_GENERATOR MATCHES "Visual Studio" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options("$<$<CONFIG:Release>:-flto=thin>")
else()
    include(CheckIPOSupported)
    check_ipo_supported(RESULT CanOptimizeTogether OUTPUT WhyNot LANGUAGES C CXX)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ${CanOptimizeTogether})
endif()

# The decompiler library

set(AstraFolders)
foreach(Folder Interface Bytecode Analysis Optimizations "Luau Text" Reconstruction Cleanup Output)
    list(APPEND AstraFolders "${CMAKE_CURRENT_SOURCE_DIR}/Source/${Folder}")
endforeach()

set(AstraFiles)
foreach(Folder IN LISTS AstraFolders)
    file(GLOB FolderFiles CONFIGURE_DEPENDS "${Folder}/*.cpp" "${Folder}/*.hpp")
    list(APPEND AstraFiles ${FolderFiles})
endforeach()

find_package(Threads REQUIRED)
add_library(AstraDecompiler ${AstraFiles})
target_include_directories(AstraDecompiler
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source/Public"
    PRIVATE ${AstraFolders})
target_compile_options(AstraDecompiler PRIVATE ${AstraWarnings})
target_link_libraries(AstraDecompiler PRIVATE Threads::Threads)

# Everything that uses the library

add_subdirectory("Third Party")
add_subdirectory("Source/Command Line")

option(ASTRA_BUILD_TESTS "Build the tests and the developer tools" ON)
if(NOT ASTRA_BUILD_TESTS)
    return()
endif()

set(ASTRA_LUAU_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Luau" CACHE PATH "Folder with Luau's source code, for the tests")
if(EXISTS "${ASTRA_LUAU_DIR}/Compiler/include/Luau/Compiler.h")
    set(AstraHasLuau ON)
    set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
    set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${ASTRA_LUAU_DIR}" "${CMAKE_BINARY_DIR}/Luau" EXCLUDE_FROM_ALL SYSTEM)
else()
    set(AstraHasLuau OFF)
    message(WARNING "There is no Luau source code in ${ASTRA_LUAU_DIR}, so most tests are left out.")
endif()

enable_testing()
add_subdirectory("Developer Tools")
add_subdirectory(Tests)
