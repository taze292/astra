file(GLOB CommandLineFiles CONFIGURE_DEPENDS "*.cpp" "*.hpp")
set(BridgeFolder "${CMAKE_SOURCE_DIR}/Source/Bridge")
file(GLOB BridgeFiles CONFIGURE_DEPENDS "${BridgeFolder}/*.cpp" "${BridgeFolder}/*.hpp")
if(WIN32)
    list(REMOVE_ITEM BridgeFiles "${BridgeFolder}/NotWindows.cpp")
else()
    set(BridgeFiles "${BridgeFolder}/NotWindows.cpp")
endif()

set(MemoryFolder "${CMAKE_SOURCE_DIR}/Source/Memory")
add_executable(astra ${CommandLineFiles} ${BridgeFiles} "${MemoryFolder}/Memory.cpp" "${MemoryFolder}/Memory.hpp")
target_include_directories(astra PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources"
    "${BridgeFolder}"
    "${MemoryFolder}")
target_compile_definitions(astra PRIVATE ASTRA_VERSION="${PROJECT_VERSION}")
target_compile_options(astra PRIVATE ${AstraWarnings})
target_link_libraries(astra PRIVATE AstraDecompiler Mimalloc)

if(WIN32)
    target_compile_definitions(astra PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(astra PRIVATE ws2_32 bcrypt user32 shell32 advapi32)
    if(MSVC)
        target_link_libraries(astra PRIVATE delayimp)
        foreach(Library ws2_32 bcrypt user32 shell32 advapi32)
            target_link_options(astra PRIVATE "LINKER:/DELAYLOAD:${Library}.dll")
        endforeach()
    endif()
    configure_file(Resources/Astra.rc.in "${CMAKE_CURRENT_BINARY_DIR}/Astra.rc" @ONLY)
    target_sources(astra PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Astra.rc" Resources/Astra.manifest)
endif()
