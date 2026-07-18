cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_SOURCE_DIR}/VERSION" SNAKE_VERSION)
string(STRIP "${SNAKE_VERSION}" SNAKE_VERSION)
string(REPLACE "." ";" SNAKE_VERSION_PARTS "${SNAKE_VERSION}")
list(GET SNAKE_VERSION_PARTS 0 SNAKE_VERSION_MAJOR)
list(GET SNAKE_VERSION_PARTS 1 SNAKE_VERSION_MINOR)
list(GET SNAKE_VERSION_PARTS 2 SNAKE_VERSION_PATCH)

project(Snake VERSION ${SNAKE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(sqlite3 STATIC third_party/sqlite/sqlite3.c)
target_include_directories(sqlite3 PUBLIC third_party/sqlite)
target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION)

add_library(monocypher STATIC
    third_party/monocypher/monocypher.c
    third_party/monocypher/monocypher-ed25519.c
)
target_include_directories(monocypher PUBLIC third_party/monocypher)

add_library(snake_core
    src/automation/AutomationRuntime.cpp
    src/version/Version.cpp
    src/diagnostics/Error.cpp
    src/formatter/Formatter.cpp
    src/lexer/Token.cpp
    src/lexer/Lexer.cpp
    src/parser/Parser.cpp
    src/project/Project.cpp
    src/json/Json.cpp
    src/network/Network.cpp
    src/network/HttpRuntime.cpp
    src/network/WebSocketRuntime.cpp
    src/operations/OperationsRuntime.cpp
    src/protocol/JsonRpc.cpp
    src/lsp/LanguageServer.cpp
    src/dap/DebugAdapter.cpp
    src/discord/DiscordRuntime.cpp
    src/runtime/Value.cpp
    src/runtime/Environment.cpp
    src/runtime/AsyncRuntime.cpp
    src/storage/StorageRuntime.cpp
    src/interpreter/SemanticAnalyzer.cpp
    src/interpreter/Interpreter.cpp
    src/builtins/Builtins.cpp
    src/updater/Updater.cpp
    src/engine/FrameRuntime.cpp
    src/audio/Audio.cpp
    src/rendering2d/Render2D.cpp
    src/rendering3d/ObjLoader.cpp
    src/rendering3d/Render3D.cpp
    src/server/HttpServerRuntime.cpp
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
target_link_libraries(snake_core PRIVATE sqlite3 monocypher)

if(WIN32)
    target_compile_definitions(snake_core PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(snake_core PRIVATE user32 gdi32 gdiplus d3d11 dxgi d3dcompiler shell32 winhttp ws2_32 bcrypt xinput9_1_0 winmm)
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
file(GLOB_RECURSE SNAKE_SETUP_CONTENT CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/assets/*"
    "${CMAKE_SOURCE_DIR}/docs/*"
    "${CMAKE_SOURCE_DIR}/examples/*"
    "${CMAKE_SOURCE_DIR}/tools/vscode-snake/*"
)
add_custom_command(
    OUTPUT "${SNAKE_SETUP_PAYLOAD_PATH}"
    COMMAND powershell -ExecutionPolicy Bypass -File "${CMAKE_SOURCE_DIR}/packaging/package-setup-payload.ps1" -OutputPath "${SNAKE_SETUP_PAYLOAD_PATH}"
    DEPENDS SNK SnakeIDE ${SNAKE_SETUP_CONTENT}
            "${CMAKE_SOURCE_DIR}/packaging/package-setup-payload.ps1"
            "${CMAKE_SOURCE_DIR}/tools/vscode-snake/package-vsix.ps1"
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
    target_include_directories(SnakeSetup PRIVATE "${CMAKE_BINARY_DIR}/generated")
    target_link_libraries(SnakeSetup PRIVATE user32 shell32 ole32 uuid advapi32)
endif()
set_target_properties(SnakeSetup PROPERTIES OUTPUT_NAME "Snake-Setup-${SNAKE_VERSION}-Windows-x64")

add_executable(snk_tests tests/test_runner.cpp)
target_link_libraries(snk_tests PRIVATE snake_core monocypher)
if(WIN32)
    target_compile_definitions(snk_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(snk_tests PRIVATE ws2_32 bcrypt)
endif()

add_executable(phase3_visual_smoke WIN32 tests/phase3_visual_smoke.cpp)
target_link_libraries(phase3_visual_smoke PRIVATE snake_core)

enable_testing()
add_test(NAME snake_core_tests COMMAND snk_tests)
add_test(NAME render2d_smoke COMMAND SNK run ${CMAKE_SOURCE_DIR}/tests/render2d_smoke.snk)
add_test(NAME render3d_smoke COMMAND SNK run ${CMAKE_SOURCE_DIR}/tests/render3d_smoke.snk)
add_test(NAME phase1_core_example COMMAND SNK run ${CMAKE_SOURCE_DIR}/examples/phase1_core.snk)
add_test(NAME phase1_native_tests COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase1_language.snk)
add_test(NAME phase2_native_tests COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase2_language.snk)
add_test(NAME phase2_error_handling_example COMMAND SNK run ${CMAKE_SOURCE_DIR}/examples/error_handling.snk)
add_test(NAME phase3_native_tests COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase3_language.snk)
add_test(NAME phase3_render_assets COMMAND SNK run ${CMAKE_SOURCE_DIR}/tests/phase3_render_assets.snk)
add_test(NAME phase4_native_tests COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase4_language.snk)
add_test(NAME phase4_project_check COMMAND SNK check ${CMAKE_SOURCE_DIR}/examples/project/snake.project)
add_test(NAME phase4_project_run COMMAND SNK run ${CMAKE_SOURCE_DIR}/examples/project/snake.project)
add_test(NAME phase4_project_build COMMAND SNK build ${CMAKE_SOURCE_DIR}/examples/project/snake.project
                     --output ${CMAKE_BINARY_DIR}/phase4-ctest-bundle)
add_test(NAME phase5_native_tests COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase5_language.snk --headless)
add_test(NAME phase5_headless_example COMMAND SNK run ${CMAKE_SOURCE_DIR}/examples/phase5_headless_bot.snk
                     --headless -- "Codex bot")
set_tests_properties(phase5_headless_example PROPERTIES PASS_REGULAR_EXPRESSION "Codex bot running in headless mode")
add_test(NAME phase5_headless_visual_failure COMMAND SNK check ${CMAKE_SOURCE_DIR}/tests/render2d_smoke.snk --headless)
set_tests_properties(phase5_headless_visual_failure PROPERTIES WILL_FAIL TRUE)
add_test(NAME phase6_protocol_smoke COMMAND node ${CMAKE_SOURCE_DIR}/tests/protocol_smoke.js
                     $<TARGET_FILE:SNK> ${CMAKE_SOURCE_DIR}/tests/phase6_debug.snk)
add_test(NAME phase7_async_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase7_async.snk --headless)
add_test(NAME phase7_top_level_await_failure COMMAND SNK check ${CMAKE_SOURCE_DIR}/tests/phase7_top_level_await_failure.snk --headless)
set_tests_properties(phase7_top_level_await_failure PROPERTIES WILL_FAIL TRUE)
add_test(NAME phase8_network_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase8_network.snk --headless)
add_test(NAME phase9_storage_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase9_storage.snk --headless)
add_test(NAME phase10_discord_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase10_discord.snk --headless)
add_test(NAME discord_feature_bot_example COMMAND SNK run ${CMAKE_SOURCE_DIR}/examples/discord_bot.snk --headless -- --self-test)
set_tests_properties(phase9_storage_runtime phase10_discord_runtime discord_feature_bot_example
                     PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_test(NAME phase11_operations_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase11_operations.snk --headless)
add_test(NAME phase12_automation_runtime COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase12_automation.snk --headless)
add_test(NAME phase1_native_failure_exit COMMAND SNK test ${CMAKE_SOURCE_DIR}/tests/phase1_failure.snk)
set_tests_properties(phase1_native_failure_exit PROPERTIES WILL_FAIL TRUE)
add_test(NAME cli_help COMMAND SNK --help)
add_test(NAME cli_version COMMAND SNK --version)
add_test(NAME cli_documentation COMMAND SNK documentation)
set_tests_properties(cli_documentation PROPERTIES ENVIRONMENT "SNAKE_DOCUMENTATION_DRY_RUN=1;SNAKE_DOCS_PATH=${CMAKE_SOURCE_DIR}/docs/site")
add_test(NAME phase11_doc_comments COMMAND SNK documentation ${CMAKE_SOURCE_DIR}/tests/doc_comments.snk --stdout)
set_tests_properties(phase11_doc_comments PROPERTIES PASS_REGULAR_EXPRESSION "Adds two whole numbers")
add_test(NAME cli_update_check COMMAND SNK --update check)
set_tests_properties(cli_update_check PROPERTIES ENVIRONMENT "SNAKE_UPDATE_METADATA=${CMAKE_SOURCE_DIR}/updater/latest-windows-x64.metadata")
add_test(NAME cli_format_check COMMAND SNK format ${CMAKE_SOURCE_DIR}/tests/formatted_sample.snk --check)
set_tests_properties(render2d_smoke render3d_smoke phase1_core_example phase1_native_tests phase2_native_tests
                     phase2_error_handling_example phase3_native_tests phase3_render_assets phase1_native_failure_exit
                     phase4_native_tests phase4_project_check phase4_project_run phase4_project_build
                     phase5_native_tests phase5_headless_example phase5_headless_visual_failure
                     phase6_protocol_smoke
                     phase7_async_runtime phase7_top_level_await_failure
                     phase8_network_runtime
                     phase9_storage_runtime
                     phase10_discord_runtime
                     phase11_operations_runtime
                     cli_format_check PROPERTIES ENVIRONMENT "SNAKE_NO_UPDATE_CHECK=1")
set_property(TEST phase11_operations_runtime APPEND PROPERTY ENVIRONMENT "SNAKE_TEST_PORT=9090")

install(TARGETS SNK SnakeIDE RUNTIME DESTINATION .)
install(DIRECTORY docs examples installer assets tools/vscode-snake updater DESTINATION .)
