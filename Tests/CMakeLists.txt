add_executable(AstraOpcodeTests OpcodeTests.cpp)
target_link_libraries(AstraOpcodeTests PRIVATE AstraDecompiler)
target_include_directories(AstraOpcodeTests PRIVATE ${AstraFolders} "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(AstraOpcodeTests PRIVATE ${AstraWarnings})
add_test(NAME Opcodes COMMAND AstraOpcodeTests)

if(NOT AstraHasLuau)
    return()
endif()

# Tests that need Luau's source code

file(GLOB TestFiles CONFIGURE_DEPENDS "*.cpp" "Support/*.cpp" "Support/*.hpp" "Cases/*.hpp")
list(REMOVE_ITEM TestFiles "${CMAKE_CURRENT_SOURCE_DIR}/OpcodeTests.cpp")
set(ToolsFolder "${CMAKE_SOURCE_DIR}/Developer Tools")

add_executable(AstraTests ${TestFiles} "${ToolsFolder}/Parity/CanonicalForm.cpp" "${ToolsFolder}/ToolSupport.cpp")
target_link_libraries(AstraTests PRIVATE AstraDecompiler Luau.Compiler Luau.VM)
target_include_directories(AstraTests PRIVATE
    ${AstraFolders}
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Support"
    "${ToolsFolder}"
    "${ToolsFolder}/Parity"
    "${ASTRA_LUAU_DIR}/Common/include")
target_compile_options(AstraTests PRIVATE ${AstraWarnings})

function(FindInLuau Result Pattern)
    file(GLOB_RECURSE Files
        "${ASTRA_LUAU_DIR}/Compiler/*.h" "${ASTRA_LUAU_DIR}/Compiler/*.cpp"
        "${ASTRA_LUAU_DIR}/Bytecode/*.h" "${ASTRA_LUAU_DIR}/Bytecode/*.cpp")
    set(${Result} 0 PARENT_SCOPE)
    foreach(File IN LISTS Files)
        file(STRINGS "${File}" Matches REGEX "${Pattern}")
        if(Matches)
            set(${Result} 1 PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()
FindInLuau(HasEncoder "class BytecodeEncoder")
FindInLuau(HasCallFeedbackFlag "LUAU_FASTFLAGVARIABLE[(]LuauEmitCallFeedback")

target_compile_definitions(AstraTests PRIVATE
    ASTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    ASTRA_LUAU_DIR="${ASTRA_LUAU_DIR}"
    LUAU_HAS_ENCODER=${HasEncoder}
    LUAU_HAS_CALL_FEEDBACK_FLAG=${HasCallFeedbackFlag})

foreach(Group
        Language Classes ControlFlow EndlessLoops Output Names Locators Tables Options
        InlineFunctions Optimizations BytecodeChecks DamagedBytecode CanonicalForm BridgeScript Regressions
        ScrambledCode RandomGraphs RearrangedCode SimplifiedCode Variables)
    add_test(NAME ${Group} COMMAND AstraTests ${Group})
    set_tests_properties(${Group} PROPERTIES TIMEOUT 120)
endforeach()

# Tests of the finished program

find_program(AstraPowerShell NAMES pwsh powershell)
if(WIN32 AND AstraPowerShell)
    foreach(Name CommandLine Bridge)
        add_test(NAME ${Name} COMMAND "${AstraPowerShell}" -NoProfile -ExecutionPolicy Bypass
            -File "${CMAKE_CURRENT_SOURCE_DIR}/${Name}Tests.ps1"
            -Astra "$<TARGET_FILE:astra>" -Compiler "$<TARGET_FILE:AstraCompile>"
            -WorkFolder "${CMAKE_CURRENT_BINARY_DIR}/${Name}")
        set_tests_properties(${Name} PROPERTIES TIMEOUT 60)
    endforeach()
endif()
