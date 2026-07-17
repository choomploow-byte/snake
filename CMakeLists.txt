cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_SOURCE_DIR}/VERSION" SNAKE_VERSION)
string(STRIP "${SNAKE_VERSION}" SNAKE_VERSION)
string(REPLACE "." ";" SNAKE_VERSION_PARTS "${SNAKE_VERSION}")
list(GET SNAKE_VERSION_PARTS 0 SNAKE_VERSION_MAJOR)
list(GET SNAKE_VERSION_PARTS 1 SNAKE_VERSION_MINOR)
list(GET SNAKE_VERSION_PARTS 2 SNAKE_VERSION_PATCH)

project(Snake VERSION ${SNAKE_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(snake_core
    src/version/Version.cpp
    src/diagnostics/Error.cpp
    src/formatter/Formatter.cpp
    src/lexer/Token.cpp
    src/lexer/Lexer.cpp
    src/parser/Parser.cpp
    src/runtime/Value.cpp
    src/runtime/Environment.cpp
    src/interpreter/SemanticAnalyzer.cpp
    src/interpreter/Interpreter.cpp
    src/builtins/Builtins.cpp
    src/updater/Updater.cpp
    src/rendering2d/Render2D.cpp
    src/rendering3d/Render3D.cpp
    src/platform/windows/ConsoleControl.cpp
)

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/version")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/platform/windows")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/editor/snake-ide")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/installer/setup")

configure_file(
    "${CMAKE_SOURCE_DIR}/src/version/VersionGenerated.h.in"
    "${CMAKE_BINARY_DIR}/generated/version/VersionGenerated.h"
    @ONLY
)

target_include_directories(snake_core PUBLIC src "${CMAKE_BINARY_DIR}/generated")

if(WIN32)
    target_compile_definitions(snake_core PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(snake_core PRIVATE user32 gdi32 d3d11 dxgi d3dcompiler shell32 winhttp bcrypt)
endif()

set(SNAKE_ICON_PATH "${CMAKE_SOURCE_DIR}/assets/icons/snake.ico")
configure_file(
    "${CMAKE_SOURCE_DIR}/src/platform/windows/SNK.rc.in"
    "${CMAKE_BINARY_DIR}/generated/platform/windows/SNK.rc"
    @ONLY
)

configure_file(
    "${CMAKE_SOURCE_DIR}/editor/snake-ide/SnakeIDE.rc.in"
    "${CMAKE_BINARY_DIR}/generated/editor/snake-ide/SnakeIDE.rc"
    @ONLY
)

add_executable(SNK src/main.cpp src/cli/Cli.cpp)
if(WIN32)
    target_sources(SNK PRIVATE "${CMAKE_BINARY_DIR}/generated/platform/windows/SNK.rc")
endif()
target_link_libraries(SNK PRIVATE snake_core)
set_target_properties(SNK PROPERTIES OUTPUT_NAME "SNK")

add_executable(SnakeIDE WIN32 editor/snake-ide/SnakeIDE.cpp)
if(WIN32)
    target_sources(SnakeIDE PRIVATE "${CMAKE_BINARY_DIR}/generated/editor/snake-ide/SnakeIDE.rc")
    target_compile_definitions(SnakeIDE PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(SnakeIDE PRIVATE "${CMAKE_BINARY_DIR}/generated")
    target_link_libraries(SnakeIDE PRIVATE user32 gdi32 comdlg32 shell32 ole32 uuid)
endif()
set_target_properties(SnakeIDE PROPERTIES OUTPUT_NAME "SnakeIDE")

set(SNAKE_SETUP_PAYLOAD_PATH "${CMAKE_BINARY_DIR}/installer/SnakeSetupPayload.zip")
add_custom_command(
    OUTPUT "${SNAKE_SETUP_PAYLOAD_PATH}"
    COMMAND powershell -ExecutionPolicy Bypass -File "${CMAKE_SOURCE_DIR}/packaging/package-setup-payload.ps1" -OutputPath "${SNAKE_SETUP_PAYLOAD_PATH}"
    DEPENDS SNK SnakeIDE
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Packaging Snake setup payload"
    VERBATIM
)
add_custom_target(snake_setup_payload DEPENDS "${SNAKE_SETUP_PAYLOAD_PATH}")

configure_file(
    "${CMAKE_SOURCE_DIR}/installer/setup/SnakeSetup.rc.in"
    "${CMAKE_BINARY_DIR}/generated/installer/setup/SnakeSetup.rc"
    @ONLY
)

add_executable(SnakeSetup WIN32 installer/setup/SnakeSetup.cpp)
add_dependencies(SnakeSetup snake_setup_payload)
if(WIN32)
    target_sources(SnakeSetup PRIVATE "${CMAKE_BINARY_DIR}/generated/installer/setup/SnakeSetup.rc")
    target_compile_definitions(SnakeSetup PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(SnakeSetup PRIVATE user32 shell32 ole32 uuid advapi32)
endif()
set_target_properties(SnakeSetup PROPERTIES OUTPUT_NAME "Snake-Setup-${SNAKE_VERSION}-Windows-x64")

add_executable(snk_tests tests/test_runner.cpp)
target_link_libraries(snk_tests PRIVATE snake_core)

enable_testing()
add_test(NAME snake_core_tests COMMAND snk_tests)
add_test(NAME render2d_smoke COMMAND SNK run ${CMAKE_SOURCE_DIR}/tests/render2d_smoke.snk)
add_test(NAME render3d_smoke COMMAND SNK run ${CMAKE_SOURCE_DIR}/tests/render3d_smoke.snk)
add_test(NAME cli_help COMMAND SNK --help)
add_test(NAME cli_version COMMAND SNK --version)
add_test(NAME cli_documentation COMMAND SNK documentation)
set_tests_properties(cli_documentation PROPERTIES ENVIRONMENT "SNAKE_DOCUMENTATION_DRY_RUN=1;SNAKE_DOCS_PATH=${CMAKE_SOURCE_DIR}/docs/site")
add_test(NAME cli_update_check COMMAND SNK --update check)
set_tests_properties(cli_update_check PROPERTIES ENVIRONMENT "SNAKE_UPDATE_METADATA=${CMAKE_SOURCE_DIR}/updater/latest-windows-x64.metadata")
add_test(NAME cli_format_check COMMAND SNK format ${CMAKE_SOURCE_DIR}/tests/formatted_sample.snk --check)
set_tests_properties(render2d_smoke render3d_smoke cli_format_check PROPERTIES ENVIRONMENT "SNAKE_NO_UPDATE_CHECK=1")

install(TARGETS SNK SnakeIDE RUNTIME DESTINATION .)
install(DIRECTORY docs examples installer assets tools/vscode-snake updater DESTINATION .)
