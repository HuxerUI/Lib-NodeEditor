cmake_minimum_required(VERSION 3.20)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(lib_nodeeditor_tests LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    if (NOT TARGET HuxerUI::huxerui AND NOT TARGET HuxerUI::huxerui_static)
        find_package(HuxerUI CONFIG REQUIRED COMPONENTS static testing HINTS "$ENV{HUXERUI_HOME}")
    endif ()
    add_subdirectory(.. lib_nodeeditor)
    enable_testing()
endif ()

if (TARGET HuxerUI::huxerui_static)
    set(NODEEDITOR_TEST_FRAMEWORK HuxerUI::huxerui_static)
else ()
    set(NODEEDITOR_TEST_FRAMEWORK HuxerUI::huxerui)
endif ()

if ((ANDROID OR APPLE OR EMSCRIPTEN OR WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND NOT TARGET HuxerUI::testing)
    find_package(HuxerUI CONFIG QUIET COMPONENTS static testing HINTS "${HUXERUI_HOME}" "$ENV{HUXERUI_HOME}")
endif ()

function(_nodeeditor_configure_test_target target_name)
    target_compile_features(${target_name} PRIVATE cxx_std_20)
    set_target_properties(${target_name} PROPERTIES CXX_EXTENSIONS OFF)
    if (WIN32)
        target_compile_definitions(${target_name} PRIVATE NOMINMAX)
    endif ()
    if (EMSCRIPTEN)
        target_link_options(${target_name} PRIVATE
                "-sALLOW_MEMORY_GROWTH=1"
                "-sEXPORTED_FUNCTIONS=['_main']"
                "-sMODULARIZE=1"
                "-sEXPORT_ES6=1"
        )
        set_target_properties(${target_name} PROPERTIES SUFFIX ".js")
    endif ()
endfunction()

add_executable(nodeeditor_contract_tests nodeeditor_contract_tests.cpp)
target_link_libraries(nodeeditor_contract_tests PRIVATE HuxerUI::NodeEditor ${NODEEDITOR_TEST_FRAMEWORK})
_nodeeditor_configure_test_target(nodeeditor_contract_tests)

if (TARGET HuxerUI::testing)
    add_executable(nodeeditor_ui_tests nodeeditor_ui_tests.cpp)
    target_link_libraries(nodeeditor_ui_tests PRIVATE HuxerUI::NodeEditor ${NODEEDITOR_TEST_FRAMEWORK} HuxerUI::testing)
    _nodeeditor_configure_test_target(nodeeditor_ui_tests)
    if (COMMAND huxerui_enable_codegen)
        huxerui_enable_codegen(nodeeditor_ui_tests)
    endif ()
endif ()

if (EMSCRIPTEN)
    configure_file(web_tests.html "${CMAKE_CURRENT_BINARY_DIR}/web_tests.html" COPYONLY)
    configure_file(web_runner.cjs "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs" COPYONLY)
    find_program(NODEEDITOR_NODE_EXECUTABLE node)
    if (NODEEDITOR_NODE_EXECUTABLE)
        add_test(NAME nodeeditor_web_contract
                COMMAND "${NODEEDITOR_NODE_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs"
                        "${CMAKE_CURRENT_BINARY_DIR}/nodeeditor_contract_tests.js")
        if (TARGET nodeeditor_ui_tests)
            add_test(NAME nodeeditor_web_ui
                    COMMAND "${NODEEDITOR_NODE_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs"
                            "${CMAKE_CURRENT_BINARY_DIR}/nodeeditor_ui_tests.js")
        endif ()
    endif ()
elseif (NOT ANDROID AND NOT IOS)
    add_test(NAME nodeeditor_contract COMMAND nodeeditor_contract_tests)
    if (TARGET nodeeditor_ui_tests)
        add_test(NAME nodeeditor_ui COMMAND nodeeditor_ui_tests)
    endif ()
endif ()
