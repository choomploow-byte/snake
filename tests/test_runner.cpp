#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#endif

#include "audio/Audio.h"
#include "dap/DebugAdapter.h"
#include "diagnostics/Error.h"
#include "engine/FrameRuntime.h"
#include "formatter/Formatter.h"
#include "interpreter/Interpreter.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "json/Json.h"
#include "lsp/LanguageServer.h"
#include "network/Network.h"
#include "network/HttpRuntime.h"
#include "network/WebSocketRuntime.h"
#include "parser/Parser.h"
#include "project/Project.h"
#include "protocol/JsonRpc.h"
#include "rendering2d/Render2D.h"
#include "rendering3d/ObjLoader.h"
#include "runtime/AsyncRuntime.h"
#include "server/HttpServerRuntime.h"
#include "monocypher-ed25519.h"
#include "updater/Updater.h"
#include "version/Version.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace snake;

namespace {

struct TestFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void expect(bool condition, const std::string& message) {
    if (!condition) {
        throw TestFailure(message);
    }
}

Program parse(const std::string& source, const std::string& name = "test.snk") {
    Lexer lexer(name, source);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), source);
    Program program = parser.parse();
    SemanticAnalyzer analyzer;
    analyzer.analyze(program);
    return program;
}

Program parseOnly(const std::string& source, const std::string& name = "test.snk") {
    Lexer lexer(name, source);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), source);
    return parser.parse();
}

std::string run(const std::string& source, const std::string& input = "") {
    Program program = parse(source);
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream err;
    Interpreter interpreter(in, out, err);
    interpreter.execute(program, source);
    return out.str();
}

void testLexerBasics() {
    Lexer lexer("test.snk", "~~ comment\nname = str(\"a ~~ b\")\nif true then:\n    console.print(name)\n");
    auto tokens = lexer.tokenize();
    bool sawIndent = false;
    bool sawString = false;
    for (const auto& token : tokens) {
        if (token.kind == TokenKind::Indent) sawIndent = true;
        if (token.kind == TokenKind::StringLiteral && token.lexeme == "a ~~ b") sawString = true;
    }
    expect(sawIndent, "lexer should emit indent");
    expect(sawString, "lexer should keep ~~ inside strings");
}

void testInvalidIndentation() {
    try {
        Lexer lexer("bad.snk", "if true then:\n \tconsole.print(\"bad\")\n");
        (void)lexer.tokenize();
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Syntax, "invalid indentation should be syntax error");
        return;
    }
    throw TestFailure("invalid indentation should fail");
}

void testAdditionAndPrecedence() {
    const std::string output = run("value = int(2) + 3 * 4\nconsole.print(value)\n");
    expect(output == "14\n", "operator precedence should multiply before add");
}

void testTypePreservation() {
    try {
        (void)run("score = int(10)\nscore = str(\"ten\")\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "invalid reassignment should be type error");
        return;
    }
    throw TestFailure("invalid reassignment should fail");
}

void testConditionsLoopsBreakContinue() {
    const std::string source =
        "i = int(0)\n"
        "sum = int(0)\n"
        "while i < 6 then:\n"
        "    i = i + 1\n"
        "    if i == 2 then:\n"
        "        continue\n"
        "    if i == 5 then:\n"
        "        break\n"
        "    sum = sum + i\n"
        "console.print(sum)\n";
    expect(run(source) == "8\n", "loop with break/continue should produce 8");
}

void testFunctionsAndScopes() {
    const std::string source =
        "fn fib(n: int) -> int then:\n"
        "    if n <= 1 then:\n"
        "        return n\n"
        "    return fib(n - 1) + fib(n - 2)\n"
        "\n"
        "console.print(fib(int(6)))\n";
    expect(run(source) == "8\n", "recursive function should work");
}

void testInputConversion() {
    const std::string source =
        "age = console.input(\"Age\", lf(int))\n"
        "console.print(age + 1)\n";
    const std::string output = run(source, "hello\n41\n");
    expect(output.find("Expected an int.") != std::string::npos, "input should retry after wrong type");
    expect(output.ends_with("42\n"), "input conversion should return int");
}

void testLfRangesAndRetries() {
    const std::string intSource =
        "roll = console.input(\"Roll a dice from 1 through 6: \", lf(int, 1 t 6))\n"
        "console.print(\"You rolled \" ++ roll)\n";
    const std::string intOutput = run(intSource, "7\n6\n");
    expect(intOutput.find("Expected an int from 1 through 6.\n") != std::string::npos,
           "int range input should explain inclusive bounds");
    expect(intOutput.ends_with("You rolled 6\n"), "int range should include its upper endpoint");

    const std::string floatSource =
        "value = console.input(\"Unit\", lf(float, 0.0 t 1.0))\n"
        "console.print(value)\n";
    const std::string floatOutput = run(floatSource, "-0.1\n1.0\n");
    expect(floatOutput.find("Expected a float from 0.0 through 1.0.\n") != std::string::npos,
           "float range input should report float bounds");
    expect(floatOutput.ends_with("1.0\n"), "float range should include its upper endpoint");
}

void testLfCustomValidatorAndCombinedOrder() {
    const std::string source =
        "fn valid_level(level: int) -> bool then:\n"
        "    return level != int(13)\n"
        "level = console.input(\"Level\", lf(int, 1 t 100, valid_level))\n"
        "console.print(level)\n";
    const std::string output = run(source, "101\n13\n12\n");
    expect(output.find("Expected an int from 1 through 100.") != std::string::npos,
           "range validation should run before the validator");
    expect(output.ends_with("12\n"), "custom validator should retry after false and accept true");
}

void testLfMultilineAndUnicodeValidator() {
    const std::string source =
        "fn long_enough(value: str) -> bool then:\n"
        "    return str.len(value) >= int(2)\n"
        "name = console.input(\n"
        "    \"Name\",\n"
        "    lf(str, long_enough, fallback=str(\"ok\"))\n"
        ")\n"
        "console.print(name)\n"
        "console.print(str.len(str(\"\xC3\xA9\xF0\x9F\x90\x8D\")))\n";
    expect(run(source, "x\n").ends_with("ok\n2\n"),
           "multiline lf calls should parse and str.len should count UTF-8 code points");
}

void testLfLazyFallback() {
    const std::string source =
        "calls = int(0)\n"
        "fn fallback_value() -> int then:\n"
        "    calls += int(1)\n"
        "    return int(4)\n"
        "value = console.input(\"Value\", lf(int, 1 t 10, fallback=fallback_value()))\n"
        "console.print(value)\n"
        "console.print(calls)\n";
    expect(run(source, "8\n").ends_with("8\n0\n"),
           "fallback expression should not run after valid input");
    expect(run(source, "99\n").ends_with("4\n1\n"),
           "fallback expression should run once after invalid input");

    const std::string combined =
        "fn valid_level(level: int) -> bool then:\n"
        "    return level != int(13)\n"
        "level = console.input(\"Level\", lf(int, 1 t 100, valid_level, fallback=int(1)))\n"
        "console.print(level)\n";
    expect(run(combined, "13\n").ends_with("1\n"),
           "combined validation should use fallback after validator rejection");
}

void testLfStaticErrorsAndValidatorFailure() {
    const std::vector<std::string> invalid = {
        "value = console.input(\"Value\", lf(str, 1 t 10))\n",
        "value = console.input(\"Value\", lf(int, 10 t 1))\n",
        "value = console.input(\"Value\", lf(int, fallback=str(\"bad\")))\n",
        "fn wrong(value: int) -> str then:\n    return str(\"yes\")\nvalue = console.input(\"Value\", lf(int, wrong))\n",
        "fn wrong(value: str) -> bool then:\n    return true\nvalue = console.input(\"Value\", lf(int, wrong))\n",
        "fn wrong(a: int, b: int) -> bool then:\n    return true\nvalue = console.input(\"Value\", lf(int, wrong))\n"
    };
    for (const auto& source : invalid) {
        bool failed = false;
        try {
            (void)parse(source);
        } catch (const SnakeError& error) {
            expect(error.kind() == ErrorKind::Type || error.kind() == ErrorKind::Syntax,
                   "invalid lf contract should be a static type/syntax error");
            failed = true;
        }
        expect(failed, "invalid lf contract should fail SNK check");
    }

    const std::string failingValidator =
        "fn explodes(value: int) -> bool then:\n"
        "    fail(str(\"validator failed\"))\n"
        "    return true\n"
        "value = console.input(\"Value\", lf(int, explodes))\n";
    try {
        (void)run(failingValidator, "1\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::ExplicitFailure,
               "validator errors should propagate instead of becoming input rejection");
        expect(std::string(error.what()).find("validator failed") != std::string::npos,
               "validator failure should retain its Snake message");
        return;
    }
    throw TestFailure("failing validator should propagate its error");
}

void testTryCatchAndErrorValues() {
    const std::string source =
        "category = str(\"\")\n"
        "message = str(\"\")\n"
        "line = int()\n"
        "try then:\n"
        "    fail(str(\"planned failure\"))\n"
        "catch err then:\n"
        "    category = err.category\n"
        "    message = err.message\n"
        "    line = err.line\n"
        "console.print(category)\n"
        "console.print(message)\n"
        "console.print(line > int(0))\n";
    expect(run(source) == "explicit_failure\nplanned failure\ntrue\n",
           "try/catch should expose error category, message, and source location");

    const std::filesystem::path missing = std::filesystem::temp_directory_path() / "snake_missing_phase2_file.txt";
    std::string path = missing.string();
    std::string escaped;
    for (char ch : path) escaped += ch == '\\' ? "\\\\" : std::string(1, ch);
    const std::string fileSource =
        "category = str(\"\")\n"
        "try then:\n"
        "    file.read(str(\"" + escaped + "\"))\n"
        "catch err then:\n"
        "    category = err.category\n"
        "console.print(category)\n";
    expect(run(fileSource) == "file_io\n", "file I/O failures should be catchable");
}

void testUncatchableErrorsStillHalt() {
    const std::string source =
        "caught = bool(false)\n"
        "try then:\n"
        "    value = int(1) / int(0)\n"
        "catch err then:\n"
        "    caught = bool(true)\n"
        "console.print(caught)\n";
    try {
        (void)run(source);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Runtime,
               "ordinary runtime errors should not be catchable by Phase 2 try/catch");
        return;
    }
    throw TestFailure("division by zero should escape try/catch");
}

void testPhase3StandardLibraryAndCollision() {
    const std::string source =
        "values = [int(3), int(1), int(2)]\n"
        "list.append(values, int(4))\n"
        "list.insert(values, int(0), int(5))\n"
        "list.remove(values, int(5))\n"
        "list.sort(values)\n"
        "console.print(values)\n"
        "list.reverse(values)\n"
        "console.print(list.slice(values, int(1), int(3)))\n"
        "console.print(str.upper(str(\"Snake\")))\n"
        "console.print(str.lower(str(\"LANG\")))\n"
        "console.print(str.trim(str(\"  ready  \")))\n"
        "console.print(str.split(str(\"a,b,c\"), str(\",\")))\n"
        "console.print(str.contains(str(\"hello world\"), str(\"world\")))\n"
        "console.print(str.replace(str(\"a-b-a\"), str(\"a\"), str(\"x\")))\n"
        "console.print(str.slice(str(\"h\xC3\xA9llo\"), int(1), int(3)))\n"
        "console.print(str.index_of(str(\"h\xC3\xA9llo\"), str(\"llo\")))\n"
        "console.print(math.clamp(int(12), int(0), int(10)))\n"
        "console.print(math.pow(float(2.0), float(3.0)))\n"
        "console.print(render2d.rectangles_overlap(float(0.0), float(0.0), float(10.0), float(10.0), float(10.0), float(2.0), float(3.0), float(3.0)))\n"
        "console.print(render2d.circle_overlap(float(0.0), float(0.0), float(2.0), float(5.0), float(0.0), float(3.0)))\n";
    const std::string expected =
        "[1, 2, 3, 4]\n[3, 2]\nSNAKE\nlang\nready\n[a, b, c]\ntrue\nx-b-x\n\xC3\xA9l\n2\n10\n8.0\ntrue\ntrue\n";
    const auto actual = run(source);
    expect(actual == expected, "Phase 3 standard-library and collision functions should follow their documented semantics; got:\n" + actual);
}

void testPhase3InputAndDeltaValidation() {
    (void)parse("down = input.is_key_down(Key.Space)\nmouse = input.is_mouse_down(MouseButton.Left)\n");
    try {
        (void)run("down = input.is_key_down(str(\"Spce\"))\n");
        throw TestFailure("invalid key name should fail");
    } catch (const SnakeError& error) {
        expect(std::string(error.what()).find("Valid names") != std::string::npos,
               "invalid key errors should list valid names");
    }
    engine::setMaximumDelta(0.01);
    engine::resetFrameState(nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    engine::updateFrame(nullptr);
    expect(engine::deltaTime() > 0.0 && engine::deltaTime() <= 0.010001,
           "frame delta should use a monotonic clock and clamp long frames");
    engine::setMaximumDelta(0.1);
}

void testPhase3TextureFontAndObjAssets() {
    const auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
    const auto texture = root / "assets" / "icons" / "snake-16.png";
    const auto firstTexture = render2d::loadTexture(texture.string());
    const auto secondTexture = render2d::loadTexture(texture.string());
    expect(firstTexture != 0 && firstTexture == secondTexture, "texture decoding should support PNG and reuse the cache");
    const std::filesystem::path font = "C:/Windows/Fonts/segoeui.ttf";
    if (std::filesystem::exists(font)) {
        const auto firstFont = render2d::loadFont(font.string(), 18);
        const auto secondFont = render2d::loadFont(font.string(), 18);
        expect(firstFont != 0 && firstFont == secondFont, "TTF loading should reuse matching path/size resources");
        const auto measured = render2d::measureText(firstFont, "Snake");
        expect(measured.first > 0.0 && measured.second > 0.0, "loaded TTF fonts should measure text");
    }
    render2d::close();

    const auto obj = std::filesystem::temp_directory_path() / "snake_phase3_quad.obj";
    {
        std::ofstream out(obj);
        out << "v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\n"
               "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
               "f 1/1 2/2 3/3 4/4\n";
    }
    const auto mesh = render3d::loadObjMesh(obj);
    expect(mesh.vertices.size() == 6 && mesh.indices.size() == 6, "OBJ quads should triangulate into two triangles");
    expect(std::abs(mesh.vertices[0].nz) > 0.9f, "OBJ loader should generate normals when absent");

    const auto invalid = std::filesystem::temp_directory_path() / "snake_phase3_invalid.obj";
    {
        std::ofstream out(invalid);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n";
    }
    bool rejected = false;
    try { (void)render3d::loadObjMesh(invalid); }
    catch (const std::runtime_error&) { rejected = true; }
    expect(rejected, "OBJ loader should reject out-of-bounds indices");
    std::filesystem::remove(obj);
    std::filesystem::remove(invalid);
}

void testPhase3WaveDecoding() {
    const auto wave = std::filesystem::temp_directory_path() / "snake_phase3_sound.wav";
    std::vector<unsigned char> bytes(44 + 16, 0);
    const auto write16 = [&](std::size_t offset, std::uint16_t value) {
        bytes[offset] = static_cast<unsigned char>(value & 0xffu);
        bytes[offset + 1] = static_cast<unsigned char>((value >> 8) & 0xffu);
    };
    const auto write32 = [&](std::size_t offset, std::uint32_t value) {
        for (int byte = 0; byte < 4; ++byte) bytes[offset + byte] = static_cast<unsigned char>((value >> (byte * 8)) & 0xffu);
    };
    std::memcpy(bytes.data(), "RIFF", 4); write32(4, static_cast<std::uint32_t>(bytes.size() - 8));
    std::memcpy(bytes.data() + 8, "WAVEfmt ", 8); write32(16, 16); write16(20, 1); write16(22, 1);
    write32(24, 8000); write32(28, 8000); write16(32, 1); write16(34, 8);
    std::memcpy(bytes.data() + 36, "data", 4); write32(40, 16);
    std::fill(bytes.begin() + 44, bytes.end(), 128);
    {
        std::ofstream out(wave, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    const auto sound = audio::loadSound(wave.string());
    expect(sound != 0 && audio::isSound(sound), "audio.load_sound should decode PCM WAV data into a sound resource");
    audio::shutdown();
    std::filesystem::remove(wave);
}

void testGeneralConcatAndCombineCompatibility() {
    expect(run("age = int(16)\nconsole.print(combine(\"Age \" ++ age))\n") == "Age 16\n", "combine should join values");
    expect(run("score = int(25)\nconsole.print(\"Score: \" ++ score)\n") == "Score: 25\n",
           "++ should join values outside combine");
    expect(run("console.print(\"result \" ++ 2 + 3 * 4)\n") == "result 14\n",
           "arithmetic should bind more tightly than string joining");
}

void testCompoundAssignmentsAndTargetOnce() {
    const std::string source =
        "calls = int(0)\n"
        "player = object()\n"
        "player.hp = int(10)\n"
        "fn get_player() -> object then:\n"
        "    calls += int(1)\n"
        "    return player\n"
        "value = int(10)\n"
        "value += int(5)\n"
        "value -= int(2)\n"
        "value *= int(3)\n"
        "value %= int(20)\n"
        "distance = float(8.0)\n"
        "distance /= int(2)\n"
        "get_player().hp += int(5)\n"
        "console.print(value)\n"
        "console.print(distance)\n"
        "console.print(player.hp)\n"
        "console.print(calls)\n";
    expect(run(source) == "19\n4.0\n15\n1\n",
           "compound assignments should preserve types and evaluate member targets once");

    try {
        (void)run("count = int(8)\ncount /= int(2)\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "int /= should reject the float result");
        return;
    }
    throw TestFailure("compound assignment should preserve the target type");
}

void testCompoundDivisionAndModuloByZero() {
    for (const std::string source : {
             std::string("value = float(1.0)\nvalue /= int(0)\n"),
             std::string("value = int(1)\nvalue %= int(0)\n")}) {
        try {
            (void)run(source);
        } catch (const SnakeError& error) {
            expect(error.kind() == ErrorKind::Runtime, "zero divisor should be a runtime error");
            continue;
        }
        throw TestFailure("compound division/modulo by zero should fail");
    }
}

void testObjectsNestedFunctionsAndIdentity() {
    const std::string source =
        "fn damage(target: object) -> void then:\n"
        "    target.hp -= int(10)\n"
        "fn identity(target: object) -> object then:\n"
        "    return target\n"
        "player = object()\n"
        "player.name = str(\"Nova\")\n"
        "player.hp = int(100)\n"
        "player.position = object()\n"
        "player.position.x = float(10.0)\n"
        "damage(player)\n"
        "same = identity(player)\n"
        "other = object()\n"
        "party = list(player, other)\n"
        "console.print(player.name ++ \" has \" ++ player.hp ++ \" health at \" ++ player.position.x)\n"
        "console.print(player == same)\n"
        "console.print(player == other)\n";
    expect(run(source) == "Nova has 90 health at 10.0\ntrue\nfalse\n",
           "objects should nest, retain identity, live in lists, and pass by reference");
}

void testObjectPropertyErrorsAndCycles() {
    bool sawTypeError = false;
    try {
        (void)parse("player = object()\nplayer.hp = int(100)\nplayer.hp = str(\"full\")\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "property type changes should be type errors");
        expect(std::string(error.what()).find("player.hp") != std::string::npos,
               "property type error should name the property");
        sawTypeError = true;
    }
    expect(sawTypeError, "property type changes should fail");

    bool sawNameError = false;
    try {
        (void)parse("player = object()\nplayer.health = int(100)\nconsole.print(player.helth)\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Name, "unknown property should be a name error");
        expect(std::string(error.what()).find("health") != std::string::npos,
               "unknown property should suggest a close match");
        sawNameError = true;
    }
    expect(sawNameError, "unknown properties should fail");

    try {
        (void)parse("first = object()\nsecond = object()\nfirst.other = second\nsecond.other = first\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "cyclic object graphs should be rejected");
        expect(std::string(error.what()).find("cyclic") != std::string::npos,
               "cycle error should explain the ownership rule");
        return;
    }
    throw TestFailure("cyclic object graph should fail");
}

void testForListRangeBreakContinueAndScope() {
    const std::string source =
        "values = list(int(10), int(20), int(30))\n"
        "total = int()\n"
        "for value in values then:\n"
        "    total += value\n"
        "for outer in 1 t 3 then:\n"
        "    for inner in 1 t 4 then:\n"
        "        if inner == 2 then:\n"
        "            continue\n"
        "        if inner == 4 then:\n"
        "            break\n"
        "        total += outer\n"
        "console.print(total)\n";
    expect(run(source) == "72\n", "for loops should support lists, inclusive ranges, nesting, break, and continue");

    try {
        (void)parse("for local in 1 t 1 then:\n    console.print(local)\nconsole.print(local)\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Name, "loop variables should be lexically scoped");
        return;
    }
    throw TestFailure("loop variable should not escape its loop");
}

void testEnumsAndConstants() {
    const std::string source =
        "enum Direction then:\n"
        "    Up\n"
        "    Down\n"
        "    Left\n"
        "    Right\n"
        "fn choose(direction: Direction) -> Direction then:\n"
        "    return direction\n"
        "const START = Direction.Up\n"
        "facing = choose(START)\n"
        "if facing == Direction.Up then:\n"
        "    console.print(facing)\n";
    expect(run(source) == "Direction.Up\n", "enum values should be comparable and usable in conditions");

    bool sawEnumError = false;
    try {
        (void)parse("enum Direction then:\n    Left\n    Right\nvalue = Direction.Rigth\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Name, "unknown enum members should fail during checking");
        expect(std::string(error.what()).find("Right") != std::string::npos,
               "unknown enum member should suggest a close member");
        sawEnumError = true;
    }
    expect(sawEnumError, "unknown enum members should fail");

    try {
        (void)parse("const LIMIT = int(10)\nLIMIT = int(20)\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "constant reassignment should fail during checking");
        return;
    }
    throw TestFailure("constant reassignment should fail");
}

void testNativeAssertions() {
    const std::string source =
        "fn expected_failure() -> void then:\n"
        "    value = int(1) / int(0)\n"
        "assert(int(2) + int(3) == int(5))\n"
        "assert.raises(expected_failure)\n";
    expect(run(source).empty(), "native assertions should pass silently");
}

void testMultipleDiagnosticsAndSourceSpans() {
    const std::string source =
        "first = int(1)\n"
        "first = str(\"bad\")\n"
        "second = float(1.0)\n"
        "second = bool(true)\n";
    Program program = parseOnly(source, "multi.snk");
    SemanticAnalyzer analyzer;
    const auto errors = analyzer.analyzeAll(program);
    expect(errors.size() == 2, "semantic checking should recover and report independent top-level errors");
    const std::string formatted = formatSnakeError(errors.front(), source);
    expect(formatted.find("Snake Type Error in multi.snk at line 2") != std::string::npos,
           "diagnostic should include category, file, line, and column");
    expect(formatted.find("^~~") != std::string::npos,
           "diagnostic should underline a multi-token source span");
    expect(formatted.find("Expected:") != std::string::npos,
           "reliable type diagnostics should suggest a correction");
}

void testObjectListStringStress() {
    const std::string source =
        "total = int()\n"
        "for number in 1 t 2000 then:\n"
        "    item = object()\n"
        "    item.value = number\n"
        "    values = list(str(\"temporary\"), item)\n"
        "    total += item.value\n"
        "console.print(total)\n";
    expect(run(source) == "2001000\n", "repeated object, list, and string allocation should remain stable");
}

void testRangesAndRandom() {
    const std::string source =
        "n = cpu.random.number(1 t 1)\n"
        "console.print(n)\n";
    expect(run(source) == "1\n", "inclusive random range should include endpoints");
}

void testFiles() {
    const auto path = std::filesystem::temp_directory_path() / "snake_test_file.txt";
    std::string escaped = path.string();
    std::string doubled;
    for (char ch : escaped) {
        if (ch == '\\') {
            doubled += "\\\\";
        } else {
            doubled.push_back(ch);
        }
    }
    const std::string source =
        "path = str(\"" + doubled + "\")\n"
        "file.write(path, str(\"one\"))\n"
        "file.append(path, str(\" two\"))\n"
        "console.print(file.exists(path))\n"
        "console.print(file.read(path))\n"
        "file.delete(path)\n";
    const std::string output = run(source);
    expect(output == "true\none two\n", "file operations should work");
}

void testMissingNameSuggestion() {
    try {
        (void)run("consol.print(\"x\")\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Name, "missing name should be name error");
        expect(std::string(error.what()).find("console") != std::string::npos, "missing name should suggest console");
        return;
    }
    throw TestFailure("unknown name should fail");
}

void testSyntaxError() {
    try {
        (void)parse("if age >= then:\n    console.print(\"bad\")\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Syntax || error.kind() == ErrorKind::Name, "bad syntax should fail");
        return;
    }
    throw TestFailure("bad syntax should fail");
}

void testRuntimeError() {
    try {
        (void)run("console.print(1 / 0)\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Runtime, "division by zero should be runtime error");
        return;
    }
    throw TestFailure("division by zero should fail");
}

void testFormatter() {
    const std::string messy =
        "score=int(1)\n"
        "if score>=1 then:\n"
        "\tconsole.print(combine(\"score~~\"++score))~~ keep\n"
        "score+=int(2)\n";
    const auto formatted = formatSource(messy);
    const std::string expected =
        "score = int(1)\n"
        "if score >= 1 then:\n"
        "    console.print(combine(\"score~~\" ++ score))  ~~ keep\n"
        "score += int(2)\n";
    expect(formatted.text == expected, "formatter should normalize spacing, indentation, and preserve comments/strings");
}

void testVersionText() {
    const std::string text = longVersionText();
    expect(text.find("Snake 0.1.3") != std::string::npos, "version text should include Snake version");
    expect(text.find("Interpreter: 0.1.3") != std::string::npos, "version text should include interpreter version");
    expect(text.find("Language Server: 0.1.3") != std::string::npos, "version text should include language server version");
}

void testUpdateMetadata() {
    const std::string metadata =
        "format=snake-release-v1\n"
        "version=0.1.1\n"
        "platform=Windows\n"
        "architecture=x64\n"
        "installer_url=https://example.com/Snake-Setup-0.1.1-Windows-x64.exe\n"
        "installer_sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n";
    const auto parsed = parseReleaseMetadata(metadata);
    expect(parsed.version == "0.1.1", "metadata parser should read newest version");
    expect(compareSemanticVersions("0.1.0", "0.1.1") < 0, "version comparison should detect newer versions");
}

void testInvalidUpdateMetadata() {
    try {
        (void)parseReleaseMetadata("format=snake-release-v1\nversion=bad\nplatform=Windows\narchitecture=x64\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Runtime, "invalid update metadata should be rejected");
        return;
    }
    throw TestFailure("invalid update metadata should fail");
}

void testDictionariesAndTupleDestructuring() {
    const std::string source =
        "fn bounds(low: int, high: int) -> tuple then:\n"
        "    return tuple(low, high)\n"
        "inventory = dict()\n"
        "inventory.set(str(\"sword\"), int(1))\n"
        "inventory.set(str(\"potion\"), int(3))\n"
        "inventory.set(str(\"sword\"), int(2))\n"
        "console.print(inventory.keys())\n"
        "console.print(inventory.values())\n"
        "console.print(inventory.contains(str(\"potion\")))\n"
        "console.print(inventory.remove(str(\"potion\")))\n"
        "low, high = bounds(int(2), int(9))\n"
        "console.print(low ++ str(\":\") ++ high)\n";
    expect(run(source) == "[sword, potion]\n[2, 3]\ntrue\ntrue\n2:9\n",
           "dictionaries should preserve insertion order and tuples should destructure");

    try {
        (void)parse(
            "fn pair() -> tuple then:\n"
            "    return tuple(int(1), int(2))\n"
            "first, second, third = pair()\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "tuple arity mismatch should be a type error");
        return;
    }
    throw TestFailure("tuple destructuring arity mismatch should fail during checking");
}

void testProjectLoadingAndBuildBundle() {
    const auto unique = std::to_string(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / ("snake-phase4-" + unique);
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup{root};
    std::filesystem::create_directories(root / "src");
    {
        std::ofstream manifest(root / "snake.project");
        manifest << "format=snake-project-v1\n"
                 << "name=Phase 4 Test\n"
                 << "entry=src/main.snk\n"
                 << "sources=src/**/*.snk\n"
                 << "assets=assets/**\n"
                 << "build=release\n"
                 << "snake_version=0.1.1\n";
        std::ofstream library(root / "src" / "math.snk");
        library << "fn doubled(value: int) -> int then:\n"
                << "    return value * int(2)\n";
        std::ofstream entry(root / "src" / "main.snk");
        entry << "console.print(doubled(int(6)))\n";
    }

    LoadedProject project = loadProject(root);
    expect(project.config.sources.size() == 2, "project glob should discover two deterministic sources");
    SemanticAnalyzer analyzer;
    analyzer.analyze(project.program);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream errors;
    Interpreter interpreter(input, output, errors);
    interpreter.setProjectContext(project.config.root, project.config.assetRoot);
    interpreter.execute(project.program, {});
    expect(output.str() == "12\n", "project entry should call a cross-file function");

    {
        std::ofstream manifest(root / "snake.project");
        manifest << "format=snake-project-v1\nname=Phase 4 Test\nentry=src/main.snk\n"
                 << "sources=src/**/*.snk\nassets=assets/**\nbuild=release\nsnake_version=0.1.2\n";
    }
    expect(loadProject(root).config.requiredVersion == "0.1.2",
           "0.1.2 project manifests should remain compatible");
    {
        std::ofstream manifest(root / "snake.project");
        manifest << "format=snake-project-v1\nname=Phase 4 Test\nentry=src/main.snk\n"
                 << "sources=src/**/*.snk\nassets=assets/**\nbuild=release\nsnake_version=9.0.0\n";
    }
    bool rejectedNewer = false;
    try { (void)loadProject(root); }
    catch (const SnakeError&) { rejectedNewer = true; }
    expect(rejectedNewer, "projects requiring a newer incompatible runtime should be rejected");
    {
        std::ofstream manifest(root / "snake.project");
        manifest << "format=snake-project-v1\nname=Phase 4 Test\nentry=src/main.snk\n"
                 << "sources=src/**/*.snk\nassets=assets/**\nbuild=release\nsnake_version=0.1.1\n";
    }

    const auto runtime = root / "test-runtime.exe";
    {
        std::ofstream file(runtime, std::ios::binary);
        file << "runtime";
    }
    const auto bundle = buildProjectBundle(project.config, runtime, root / "dist");
    expect(std::filesystem::is_regular_file(bundle / "SNK.exe"), "project build should contain the runtime");
    expect(std::filesystem::is_regular_file(bundle / "run.cmd"), "project build should contain a launcher");
    expect(std::filesystem::is_regular_file(bundle / "src" / "math.snk"),
           "project build should preserve source layout");
}

void testJsonCodecAndLimits() {
    const SourceLocation location("json-test.snk", 1, 1);
    const Value parsed = json::parse(
        "{\"name\":\"Snake\",\"emoji\":\"\\ud83d\\udc0d\",\"values\":[1,2.5,true,null]}",
        location);
    expect(parsed.type == ValueType::Dict, "JSON objects should use Snake dictionaries");
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(parsed.data);
    expect(dictionary->entries.size() == 3 && dictionary->entries[0].first == "name" &&
               dictionary->entries[1].first == "emoji",
           "JSON dictionaries should preserve property order");
    const std::string encoded = json::stringify(parsed, location);
    expect(encoded.find("\"name\":\"Snake\"") != std::string::npos,
           "JSON stringify should preserve string properties");
    expect(json::stringify(json::parse(encoded, location), location) == encoded,
           "JSON parse/stringify should round-trip deterministically");

    try {
        (void)json::parse("{\"same\":1,\"same\":2}", location);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Json, "duplicate JSON properties should be JSON errors");
        return;
    }
    throw TestFailure("duplicate JSON properties should fail");
}

void testTasksArgumentsEnvironmentAndHeadless() {
#ifdef _WIN32
    _putenv_s("SNAKE_PHASE5_TEST", "configured");
#endif
    const std::string source =
        "fn delayed() -> void then:\n"
        "    console.print(str(\"first-start\"))\n"
        "    task.wait(float(0.01))\n"
        "    console.print(str(\"first-end\"))\n"
        "fn yielding() -> void then:\n"
        "    console.print(str(\"second-start\"))\n"
        "    task.yield()\n"
        "    console.print(str(\"second-end\"))\n"
        "first = task.start(delayed)\n"
        "second = task.start(yielding)\n"
        "task.run()\n"
        "assert(task.is_done(first))\n"
        "assert(task.is_done(second))\n"
        "console.print(args.get(int(0), fallback=str(\"missing\")))\n"
        "console.print(args.get(int(4), fallback=str(\"fallback\")))\n"
        "console.print(args.count())\n"
        "console.print(env.get(str(\"SNAKE_PHASE5_TEST\"), fallback=str(\"unset\")))\n";
    Program program = parse(source);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream errors;
    Interpreter interpreter(input, output, errors);
    interpreter.setScriptArguments({"alpha", "beta"});
    interpreter.execute(program, source);
    expect(output.str() ==
               "first-start\nsecond-start\nsecond-end\nfirst-end\nalpha\nfallback\n2\nconfigured\n",
           "tasks should interleave cooperatively and process inputs should use lazy fallbacks");

    const std::string visual = "render2d.open(int(10), int(10), str(\"hidden\"))\n";
    Program visualProgram = parseOnly(visual);
    try {
        SemanticAnalyzer analyzer(true);
        analyzer.analyze(visualProgram);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "headless visual calls should fail during checking");
        return;
    }
    throw TestFailure("headless checking should reject visual functions");
}

#ifdef _WIN32
class LocalHttpServer {
public:
    explicit LocalHttpServer(int requests) : requestCount_(requests) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw TestFailure("WSAStartup failed");
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener_ == INVALID_SOCKET) throw TestFailure("local server socket failed");
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
            listen(listener_, SOMAXCONN) == SOCKET_ERROR) {
            throw TestFailure("local server bind/listen failed");
        }
        int size = sizeof(address);
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        worker_ = std::thread([this] { serve(); });
    }

    ~LocalHttpServer() {
        if (listener_ != INVALID_SOCKET) {
            closesocket(listener_);
            listener_ = INVALID_SOCKET;
        }
        if (worker_.joinable()) worker_.join();
        WSACleanup();
    }

    std::uint16_t port() const { return port_; }

private:
    void serve() {
        for (int index = 0; index < requestCount_; ++index) {
            SOCKET client = accept(listener_, nullptr, nullptr);
            if (client == INVALID_SOCKET) return;
            std::string request;
            std::array<char, 4096> buffer{};
            while (request.find("\r\n\r\n") == std::string::npos) {
                const int count = recv(client, buffer.data(), static_cast<int>(buffer.size()), 0);
                if (count <= 0) break;
                request.append(buffer.data(), static_cast<std::size_t>(count));
            }
            const bool slow = request.find(" /slow ") != std::string::npos;
            const bool large = request.find(" /large ") != std::string::npos;
            const bool drop = request.find(" /drop ") != std::string::npos;
            const auto methodEnd = request.find(' ');
            const std::string method = request.substr(0, methodEnd);
            const bool post = method == "POST";
            if (slow) std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            if (drop) {
                shutdown(client, SD_BOTH);
                closesocket(client);
                continue;
            }
            const std::string body = large ? std::string(2048, 'x')
                                           : "{\"method\":\"" + method + "\"}";
            const std::string response =
                "HTTP/1.1 " + std::string(post ? "201 Created" : "200 OK") + "\r\n"
                "Content-Type: application/json\r\n"
                "X-Snake-Test: loopback\r\n"
                "Content-Length: " + std::to_string(body.size()) + "\r\n"
                "Connection: close\r\n\r\n" + body;
            send(client, response.data(), static_cast<int>(response.size()), 0);
            shutdown(client, SD_BOTH);
            closesocket(client);
        }
    }

    SOCKET listener_ = INVALID_SOCKET;
    std::uint16_t port_ = 0;
    int requestCount_ = 0;
    std::thread worker_;
};

std::string base64(const std::vector<unsigned char>& input) {
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (std::size_t i = 0; i < input.size(); i += 3) {
        const unsigned value = (static_cast<unsigned>(input[i]) << 16) |
            (i + 1 < input.size() ? static_cast<unsigned>(input[i + 1]) << 8 : 0) |
            (i + 2 < input.size() ? static_cast<unsigned>(input[i + 2]) : 0);
        result.push_back(alphabet[(value >> 18) & 63]);
        result.push_back(alphabet[(value >> 12) & 63]);
        result.push_back(i + 1 < input.size() ? alphabet[(value >> 6) & 63] : '=');
        result.push_back(i + 2 < input.size() ? alphabet[value & 63] : '=');
    }
    return result;
}

std::string websocketAccept(const std::string& key) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD objectBytes = 0;
    DWORD resultBytes = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0) < 0 ||
        BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                          reinterpret_cast<PUCHAR>(&objectBytes), sizeof(objectBytes), &resultBytes, 0) < 0) {
        throw TestFailure("could not initialize WebSocket SHA-1");
    }
    std::vector<unsigned char> object(objectBytes);
    std::vector<unsigned char> digest(20);
    const std::string source = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    const bool failed = BCryptCreateHash(algorithm, &hash, object.data(), objectBytes,
                                          nullptr, 0, 0) < 0 ||
        BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(source.data())),
                       static_cast<ULONG>(source.size()), 0) < 0 ||
        BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (failed) throw TestFailure("could not hash WebSocket key");
    return base64(digest);
}

class LocalWebSocketServer {
public:
    explicit LocalWebSocketServer(std::int64_t closeCode = 0, std::string closeReason = {})
        : closeCode_(closeCode), closeReason_(std::move(closeReason)) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw TestFailure("WSAStartup failed");
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (listener_ == INVALID_SOCKET ||
            bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
            listen(listener_, 1) == SOCKET_ERROR) {
            throw TestFailure("WebSocket test server could not listen");
        }
        int size = sizeof(address);
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        worker_ = std::thread([this] { serve(); });
    }

    ~LocalWebSocketServer() {
        if (listener_ != INVALID_SOCKET) closesocket(listener_);
        if (worker_.joinable()) worker_.join();
        WSACleanup();
    }

    std::uint16_t port() const { return port_; }

private:
    static bool readExact(SOCKET socketValue, unsigned char* output, std::size_t count) {
        std::size_t used = 0;
        while (used < count) {
            const int received = recv(socketValue, reinterpret_cast<char*>(output + used),
                                      static_cast<int>(count - used), 0);
            if (received <= 0) return false;
            used += static_cast<std::size_t>(received);
        }
        return true;
    }

    static std::string receiveFrame(SOCKET client, unsigned char& opcode) {
        std::array<unsigned char, 2> header{};
        if (!readExact(client, header.data(), header.size())) return {};
        opcode = header[0] & 0x0F;
        std::uint64_t length = header[1] & 0x7F;
        if (length == 126) {
            std::array<unsigned char, 2> extended{};
            if (!readExact(client, extended.data(), extended.size())) return {};
            length = (static_cast<std::uint64_t>(extended[0]) << 8) | extended[1];
        } else if (length == 127) {
            std::array<unsigned char, 8> extended{};
            if (!readExact(client, extended.data(), extended.size())) return {};
            length = 0;
            for (unsigned char byte : extended) length = (length << 8) | byte;
        }
        std::array<unsigned char, 4> mask{};
        const bool masked = (header[1] & 0x80) != 0;
        if (masked && !readExact(client, mask.data(), mask.size())) return {};
        std::string payload(static_cast<std::size_t>(length), '\0');
        if (length && !readExact(client, reinterpret_cast<unsigned char*>(payload.data()), payload.size())) return {};
        if (masked) {
            for (std::size_t i = 0; i < payload.size(); ++i) payload[i] ^= static_cast<char>(mask[i % 4]);
        }
        return payload;
    }

    static void sendFrame(SOCKET client, unsigned char opcode, const std::string& payload) {
        std::vector<unsigned char> frame{static_cast<unsigned char>(0x80 | opcode)};
        if (payload.size() < 126) {
            frame.push_back(static_cast<unsigned char>(payload.size()));
        } else {
            frame.push_back(126);
            frame.push_back(static_cast<unsigned char>((payload.size() >> 8) & 0xFF));
            frame.push_back(static_cast<unsigned char>(payload.size() & 0xFF));
        }
        frame.insert(frame.end(), payload.begin(), payload.end());
        send(client, reinterpret_cast<const char*>(frame.data()), static_cast<int>(frame.size()), 0);
    }

    void serve() {
        SOCKET client = accept(listener_, nullptr, nullptr);
        if (client == INVALID_SOCKET) return;
        std::string request;
        std::array<char, 4096> buffer{};
        while (request.find("\r\n\r\n") == std::string::npos) {
            const int count = recv(client, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (count <= 0) break;
            request.append(buffer.data(), static_cast<std::size_t>(count));
        }
        const std::string headerName = "Sec-WebSocket-Key:";
        const auto keyStartRaw = request.find(headerName);
        if (keyStartRaw == std::string::npos) { closesocket(client); return; }
        std::size_t keyStart = keyStartRaw + headerName.size();
        while (keyStart < request.size() && request[keyStart] == ' ') ++keyStart;
        const auto keyEnd = request.find("\r\n", keyStart);
        const std::string accept = websocketAccept(request.substr(keyStart, keyEnd - keyStart));
        const std::string response =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
        send(client, response.data(), static_cast<int>(response.size()), 0);

        if (closeCode_ > 0) {
            std::string payload;
            payload.push_back(static_cast<char>((closeCode_ >> 8) & 0xFF));
            payload.push_back(static_cast<char>(closeCode_ & 0xFF));
            payload += closeReason_;
            sendFrame(client, 8, payload);
            shutdown(client, SD_BOTH);
            closesocket(client);
            return;
        }

        unsigned char opcode = 0;
        const std::string text = receiveFrame(client, opcode);
        if (opcode == 1) sendFrame(client, 1, "echo:" + text);
        (void)receiveFrame(client, opcode);
        if (opcode == 8) sendFrame(client, 8, "");
        shutdown(client, SD_BOTH);
        closesocket(client);
    }

    SOCKET listener_ = INVALID_SOCKET;
    std::uint16_t port_ = 0;
    std::int64_t closeCode_ = 0;
    std::string closeReason_;
    std::thread worker_;
};
#endif

void testNativeHttpAndAsyncRuntime() {
#ifdef _WIN32
    LocalHttpServer server(12);
    const SourceLocation location("network-test.snk", 1, 1);
    const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
    network::HttpOptions options;
    const Value response = network::httpRequest("GET", base + "/data", "", options, location);
    const auto object = std::get<std::shared_ptr<ValueObject>>(response.data);
    expect(std::get<std::int64_t>(object->at("status").data) == 200,
           "loopback HTTP GET should return status 200");
    expect(std::get<std::string>(object->at("body").data) == "{\"method\":\"GET\"}",
           "loopback HTTP GET should return the real response body");

    const auto handle = network::startHttpRequest("POST", base + "/echo", "payload", options, location);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!network::httpRequestDone(handle, location) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const Value asyncResponse = network::takeHttpResult(handle, location);
    const auto asyncObject = std::get<std::shared_ptr<ValueObject>>(asyncResponse.data);
    expect(std::get<std::int64_t>(asyncObject->at("status").data) == 201,
           "bounded asynchronous HTTP POST should complete through the worker runtime");

    for (const std::string method : {"PUT", "PATCH", "DELETE"}) {
        const Value crud = network::httpRequest(method, base + "/crud", "payload", options, location);
        const auto crudObject = std::get<std::shared_ptr<ValueObject>>(crud.data);
        expect(std::get<std::string>(crudObject->at("body").data) ==
                   "{\"method\":\"" + method + "\"}",
               "HTTP client should support " + method);
    }

    network::HttpOptions timeout;
    timeout.timeoutMilliseconds = 100;
    bool timedOut = false;
    try {
        (void)network::httpRequest("GET", base + "/slow", "", timeout, location);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Network, "HTTP timeout should be a catchable network error");
        expect(error.category() == "timeout", "HTTP timeout should use the shared timeout category");
        timedOut = true;
    }
    expect(timedOut, "HTTP timeout should fail");

    network::HttpOptions smallPayload;
    smallPayload.maxResponseBytes = 128;
    bool rejectedLarge = false;
    try {
        (void)network::httpRequest("GET", base + "/large", "", smallPayload, location);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Network, "large HTTP payload should be a network error");
        rejectedLarge = true;
    }
    expect(rejectedLarge, "HTTP payload limits should be enforced");

    bool rejectedDrop = false;
    try {
        (void)network::httpRequest("GET", base + "/drop", "", options, location);
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Network, "interrupted HTTP response should be a network error");
        rejectedDrop = true;
    }
    expect(rejectedDrop, "interrupted HTTP connection should fail");

    std::vector<std::int64_t> concurrent;
    for (int i = 0; i < 4; ++i) {
        concurrent.push_back(network::startHttpRequest("GET", base + "/concurrent", "", options, location));
    }
    for (const auto request : concurrent) {
        const auto requestDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (!network::httpRequestDone(request, location) &&
               std::chrono::steady_clock::now() < requestDeadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const Value concurrentResponse = network::takeHttpResult(request, location);
        const auto responseObject = std::get<std::shared_ptr<ValueObject>>(concurrentResponse.data);
        expect(std::get<std::int64_t>(responseObject->at("status").data) == 200,
               "concurrent bounded HTTP requests should all complete");
    }
    network::shutdown();
#else
    return;
#endif
}

void testNativeWebSocketRuntime() {
#ifdef _WIN32
    LocalWebSocketServer server;
    const SourceLocation location("websocket-test.snk", 1, 1);
    const auto handle = network::websocketConnect(
        "ws://127.0.0.1:" + std::to_string(server.port()) + "/echo", 3000, location);
    expect(network::websocketIsOpen(handle), "WebSocket should be open after a real upgrade handshake");
    network::websocketSendText(handle, "hello", location);
    const Value message = network::websocketReceive(handle, 1024, location);
    const auto object = std::get<std::shared_ptr<ValueObject>>(message.data);
    expect(std::get<std::string>(object->at("kind").data) == "text" &&
               std::get<std::string>(object->at("text").data) == "echo:hello",
           "WebSocket should exchange a real masked text frame and echo response");
    network::websocketClose(handle, location);
    expect(!network::websocketIsOpen(handle), "WebSocket close should update resource state");

    LocalWebSocketServer closingServer(4014, "disallowed intents");
    const auto closingHandle = network::websocketConnect(
        "ws://127.0.0.1:" + std::to_string(closingServer.port()) + "/close", 3000, location);
    const Value closeMessage = network::websocketReceive(closingHandle, 1024, location);
    const auto closeObject = std::get<std::shared_ptr<ValueObject>>(closeMessage.data);
    expect(std::get<std::string>(closeObject->at("kind").data) == "close" &&
               std::get<std::int64_t>(closeObject->at("code").data) == 4014 &&
               std::get<std::string>(closeObject->at("reason").data) == "disallowed intents",
           "WebSocket close frames should preserve status codes and UTF-8 reasons");
    network::shutdown();
#endif
}

void testAwaitableWebSocketCallbacks() {
#ifdef _WIN32
    LocalWebSocketServer server;
    const SourceLocation location("websocket-awaitable-test.snk", 1, 1);
    const std::string source =
        "fn receive_message(message: object) -> void then:\n"
        "    console.print(message.text)\n";
    Program program = parse(source);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream errors;
    Interpreter interpreter(input, output, errors);
    interpreter.execute(program, source);

    const Value connect = websocket_runtime::startConnect(
        "ws://127.0.0.1:" + std::to_string(server.port()) + "/echo", 3000, location);
    const Value socket = async::await(connect, location);
    expect(socket.type == ValueType::Native, "async WebSocket connect should return a native socket resource");
    const auto resource = std::get<std::shared_ptr<NativeResource>>(socket.data);
    (void)resource->invoke(interpreter, "on_message", {Value::function("receive_message")}, {}, location);
    (void)resource->invoke(interpreter, "set_max_payload", {Value::integer(4096)}, {}, location);
    (void)resource->invoke(interpreter, "send_text", {Value::string("callback")}, {}, location);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (output.str().empty() && std::chrono::steady_clock::now() < deadline) {
        websocket_runtime::pump(interpreter, location);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    expect(output.str() == "echo:callback\n",
           "WebSocket message callbacks should fire on the Snake event-loop thread");
    (void)resource->invoke(interpreter, "close", {Value::integer(1000), Value::string("done")}, {}, location);
    websocket_runtime::shutdown();
    async::shutdown();
    network::shutdown();
#endif
}

#ifdef _WIN32
std::string hexadecimal(const std::uint8_t* data, std::size_t size) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(size * 2);
    for (std::size_t index = 0; index < size; ++index) {
        result.push_back(digits[data[index] >> 4]);
        result.push_back(digits[data[index] & 15]);
    }
    return result;
}

Value requestSnakeServer(Interpreter& interpreter, std::int64_t port,
                         const std::string& method, const std::string& path,
                         const std::string& body, const Value& headers,
                         const SourceLocation& location) {
    network::HttpOptions options;
    options.headers = headers;
    options.timeoutMilliseconds = 5000;
    const auto handle = network::startHttpRequest(
        method, "http://127.0.0.1:" + std::to_string(port) + path, body, options, location);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!network::httpRequestDone(handle, location) && std::chrono::steady_clock::now() < deadline) {
        server_runtime::pump(interpreter, location);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(network::httpRequestDone(handle, location), "Snake HTTP server request should complete before timeout");
    return network::takeHttpResult(handle, location);
}
#endif

void testHttpServerWebhookSseAndStress() {
#ifdef _WIN32
    const SourceLocation location("phase12-server-test.snk", 1, 1);
    std::array<std::uint8_t, 32> seed{};
    for (std::size_t index = 0; index < seed.size(); ++index) seed[index] = static_cast<std::uint8_t>(index + 1);
    std::array<std::uint8_t, 64> secret{};
    std::array<std::uint8_t, 32> publicKey{};
    crypto_ed25519_key_pair(secret.data(), publicKey.data(), seed.data());
    const std::string publicKeyText = hexadecimal(publicKey.data(), publicKey.size());

    const std::string source =
        "fn health_route(request: native) -> native then:\n"
        "    result = dict()\n"
        "    result.set(str(\"ok\"), bool(true))\n"
        "    return http_server.json_response(int(200), result)\n"
        "fn user_route(request: native) -> native then:\n"
        "    return http_server.text_response(int(200), request.param(str(\"id\")))\n"
        "fn echo_route(request: native) -> native then:\n"
        "    return http_server.json_response(int(201), request.json())\n"
        "fn stream_route(request: native) -> native then:\n"
        "    response = http_server.stream_response(int(200))\n"
        "    response.write_event(str(\"ready\"), str(\"hello\"))\n"
        "    response.write_event(str(\"count\"), int(2))\n"
        "    return response\n"
        "fn webhook_route(request: native) -> native then:\n"
        "    if discord.verify_interaction(request, str(\"" + publicKeyText + "\")) then:\n"
        "        return http_server.text_response(int(200), str(\"verified\"))\n"
        "    return http_server.text_response(int(401), str(\"bad signature\"))\n";
    Program program = parse(source);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream errors;
    Interpreter interpreter(input, output, errors);
    interpreter.execute(program, source);

    const Value serverValue = server_runtime::create(location);
    const auto server = std::get<std::shared_ptr<NativeResource>>(serverValue.data);
    (void)server->invoke(interpreter, "route", {Value::string("GET"), Value::string("/health"), Value::function("health_route")}, {}, location);
    const Value api = server->invoke(interpreter, "group", {Value::string("/api")}, {}, location);
    const auto group = std::get<std::shared_ptr<NativeResource>>(api.data);
    (void)group->invoke(interpreter, "route", {Value::string("GET"), Value::string("/users/:id"), Value::function("user_route")}, {}, location);
    (void)server->invoke(interpreter, "route", {Value::string("POST"), Value::string("/echo"), Value::function("echo_route")}, {}, location);
    (void)server->invoke(interpreter, "route", {Value::string("GET"), Value::string("/events"), Value::function("stream_route")}, {}, location);
    (void)server->invoke(interpreter, "route", {Value::string("POST"), Value::string("/webhook"), Value::function("webhook_route")}, {}, location);
    (void)server->invoke(interpreter, "listen", {Value::integer(0)}, {}, location);
    const auto port = std::get<std::int64_t>(server->property("port", location)->data);

    const Value emptyHeaders = Value::dictionary();
    Value health = requestSnakeServer(interpreter, port, "GET", "/health", "", emptyHeaders, location);
    auto healthObject = std::get<std::shared_ptr<ValueObject>>(health.data);
    expect(std::get<std::int64_t>(healthObject->at("status").data) == 200 &&
           std::get<std::string>(healthObject->at("body").data).find("true") != std::string::npos,
           "HTTP server should dispatch a JSON health route");

    Value user = requestSnakeServer(interpreter, port, "GET", "/api/users/42", "", emptyHeaders, location);
    expect(std::get<std::string>(std::get<std::shared_ptr<ValueObject>>(user.data)->at("body").data) == "42",
           "grouped routes should expose path parameters");

    Value jsonHeaders = Value::dictionary();
    std::get<std::shared_ptr<ValueDictionary>>(jsonHeaders.data)->entries.emplace_back("content-type", Value::string("application/json"));
    Value echoed = requestSnakeServer(interpreter, port, "POST", "/echo", "{\"name\":\"Snake\"}", jsonHeaders, location);
    expect(std::get<std::int64_t>(std::get<std::shared_ptr<ValueObject>>(echoed.data)->at("status").data) == 201,
           "HTTP server should decode JSON request bodies");

    Value streamed = requestSnakeServer(interpreter, port, "GET", "/events", "", emptyHeaders, location);
    Value response = http_runtime::response(streamed, location);
    const auto responseResource = std::get<std::shared_ptr<NativeResource>>(response.data);
    const Value events = responseResource->invoke(interpreter, "events", {}, {}, location);
    expect(events.type == ValueType::List && std::get<std::shared_ptr<ValueList>>(events.data)->size() == 2,
           "SSE client should parse named events from a server stream");

    const std::string timestamp = "1700000000";
    const std::string body = "{\"type\":1}";
    const std::string signedMessage = timestamp + body;
    std::array<std::uint8_t, 64> signature{};
    crypto_ed25519_sign(signature.data(), secret.data(),
                        reinterpret_cast<const std::uint8_t*>(signedMessage.data()), signedMessage.size());
    Value signedHeaders = Value::dictionary();
    auto signedDictionary = std::get<std::shared_ptr<ValueDictionary>>(signedHeaders.data);
    signedDictionary->entries.emplace_back("x-signature-ed25519", Value::string(hexadecimal(signature.data(), signature.size())));
    signedDictionary->entries.emplace_back("x-signature-timestamp", Value::string(timestamp));
    Value accepted = requestSnakeServer(interpreter, port, "POST", "/webhook", body, signedHeaders, location);
    expect(std::get<std::int64_t>(std::get<std::shared_ptr<ValueObject>>(accepted.data)->at("status").data) == 200,
           "Discord webhook verifier should accept a valid Ed25519 signature");
    signature[0] ^= 1;
    signedDictionary->entries[0].second = Value::string(hexadecimal(signature.data(), signature.size()));
    Value rejected = requestSnakeServer(interpreter, port, "POST", "/webhook", body, signedHeaders, location);
    expect(std::get<std::int64_t>(std::get<std::shared_ptr<ValueObject>>(rejected.data)->at("status").data) == 401,
           "Discord webhook verifier should reject a modified signature");

    std::vector<std::int64_t> concurrent;
    network::HttpOptions options;
    options.timeoutMilliseconds = 5000;
    for (int index = 0; index < 8; ++index) {
        concurrent.push_back(network::startHttpRequest(
            "GET", "http://127.0.0.1:" + std::to_string(port) + "/health", "", options, location));
    }
    const auto concurrentDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::any_of(concurrent.begin(), concurrent.end(), [&](auto handle) { return !network::httpRequestDone(handle, location); }) &&
           std::chrono::steady_clock::now() < concurrentDeadline) {
        server_runtime::pump(interpreter, location);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (const auto handle : concurrent) {
        expect(network::httpRequestDone(handle, location), "concurrent server requests should finish");
        const Value result = network::takeHttpResult(handle, location);
        const auto resultObject = std::get<std::shared_ptr<ValueObject>>(result.data);
        const auto status = std::get<std::int64_t>(resultObject->at("status").data);
        expect(status == 200, "concurrent server requests should return 200, got " +
               std::to_string(status) + ": " + std::get<std::string>(resultObject->at("body").data) +
               "; server errors: " + errors.str());
    }
    (void)server->invoke(interpreter, "stop", {}, {}, location);

    for (int cycle = 0; cycle < 50; ++cycle) {
        const Value resourceValue = server_runtime::create(location);
        const auto resource = std::get<std::shared_ptr<NativeResource>>(resourceValue.data);
        (void)resource->invoke(interpreter, "listen", {Value::integer(0)}, {}, location);
        (void)resource->invoke(interpreter, "stop", {}, {}, location);
    }
    server_runtime::shutdown();
    network::shutdown();
#endif
}

void testAutomationRuntime() {
    const std::string source =
        "event_order = str(\"\")\n"
        "ticks = int(0)\n"
        "sleep_state = object()\n"
        "sleep_state.order = str(\"\")\n"
        "fn first_event(payload: str) -> void then:\n"
        "    event_order = event_order ++ str(\"first:\") ++ payload\n"
        "fn second_event(payload: str) -> void then:\n"
        "    event_order = event_order ++ str(\",second:\") ++ payload\n"
        "fn scheduled_tick() -> void then:\n"
        "    ticks += int(1)\n"
        "    if ticks >= int(3) then:\n"
        "        scheduler.clear()\n"
        "fn unused_job() -> void then:\n"
        "    fail(str(\"cancelled scheduler job ran\"))\n"
        "fn slow_sleeper() -> void then:\n"
        "    task.sleep(float(0.03))\n"
        "    sleep_state.order = sleep_state.order ++ str(\"slow\")\n"
        "fn fast_sleeper() -> void then:\n"
        "    task.sleep(float(0.005))\n"
        "    sleep_state.order = sleep_state.order ++ str(\"fast,\")\n"
        "fn test_events() -> void then:\n"
        "    events.on(str(\"ready\"), first_event)\n"
        "    events.on(str(\"ready\"), second_event)\n"
        "    assert(events.emit(str(\"ready\"), str(\"ok\")) == int(2))\n"
        "    assert(event_order == str(\"first:ok,second:ok\"))\n"
        "fn test_scheduler() -> void then:\n"
        "    cancelled = scheduler.every(float(60.0), unused_job)\n"
        "    assert(scheduler.cancel(cancelled))\n"
        "    scheduler.every(float(0.01), scheduled_tick)\n"
        "    task.run()\n"
        "    assert(ticks == int(3))\n"
        "fn test_sibling_sleep() -> void then:\n"
        "    task.start(slow_sleeper)\n"
        "    task.start(fast_sleeper)\n"
        "    task.run()\n"
        "    console.print(sleep_state.order)\n"
        "fn test_cron() -> void then:\n"
        "    handle = scheduler.cron(str(\"* * * * *\"), unused_job)\n"
        "    assert(scheduler.cancel(handle))\n"
        "    rejected = bool(false)\n"
        "    try then:\n"
        "        scheduler.cron(str(\"0 0 L * *\"), unused_job)\n"
        "    catch err then:\n"
        "        rejected = bool(true)\n"
        "    assert(rejected)\n";
    Program program = parse(source);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream errors;
    Interpreter interpreter(input, output, errors);
    interpreter.setTestMode(true);
    interpreter.execute(program, source);
    (void)interpreter.runTestFunction("test_events", SourceLocation("automation-test.snk", 1, 1));
    (void)interpreter.runTestFunction("test_scheduler", SourceLocation("automation-test.snk", 1, 1));
    (void)interpreter.runTestFunction("test_sibling_sleep", SourceLocation("automation-test.snk", 1, 1));
    expect(output.str().ends_with("fast,slow\n"),
           "task.sleep should let the faster sibling task complete first, got: " + output.str());
    (void)interpreter.runTestFunction("test_cron", SourceLocation("automation-test.snk", 1, 1));
}

std::string protocolFrame(const Value& value) {
    const std::string body = json::stringify(value, SourceLocation("protocol-test", 1, 1));
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

void testLanguageServerProtocol() {
    using protocol::dictionary;
    const std::string uri = "file:///C:/snake/lsp-test.snk";
    const std::string source =
        "fn add(left: int, right: int) -> int then:\n"
        "    return left + right\n"
        "value = int(2)\n"
        "answer = add(value, missing)\n";
    std::string messages;
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")}, {"id", Value::integer(1)},
        {"method", Value::string("initialize")}, {"params", dictionary()}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")},
        {"method", Value::string("textDocument/didOpen")},
        {"params", dictionary({{"textDocument", dictionary({{"uri", Value::string(uri)},
            {"languageId", Value::string("snake")}, {"version", Value::integer(1)},
            {"text", Value::string(source)}})}})}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")}, {"id", Value::integer(2)},
        {"method", Value::string("textDocument/completion")},
        {"params", dictionary({{"textDocument", dictionary({{"uri", Value::string(uri)}})},
                                {"position", dictionary({{"line", Value::integer(3)}, {"character", Value::integer(10)}})}})}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")}, {"id", Value::integer(3)},
        {"method", Value::string("textDocument/hover")},
        {"params", dictionary({{"textDocument", dictionary({{"uri", Value::string(uri)}})},
                                {"position", dictionary({{"line", Value::integer(2)}, {"character", Value::integer(2)}})}})}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")}, {"id", Value::integer(4)},
        {"method", Value::string("textDocument/definition")},
        {"params", dictionary({{"textDocument", dictionary({{"uri", Value::string(uri)}})},
                                {"position", dictionary({{"line", Value::integer(3)}, {"character", Value::integer(11)}})}})}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")}, {"id", Value::integer(5)},
        {"method", Value::string("shutdown")}, {"params", dictionary()}}));
    messages += protocolFrame(dictionary({{"jsonrpc", Value::string("2.0")},
        {"method", Value::string("exit")}, {"params", dictionary()}}));

    std::istringstream input(messages);
    std::ostringstream output;
    expect(runLanguageServer(input, output) == 0, "language server should complete a valid shutdown session");
    std::istringstream responses(output.str());
    bool initialized = false;
    bool diagnostics = false;
    bool completion = false;
    bool hover = false;
    bool definition = false;
    while (const auto message = protocol::readMessage(responses)) {
        if (protocol::intProperty(*message, "id") == 1 && protocol::property(*message, "result")) initialized = true;
        if (protocol::stringProperty(*message, "method") == "textDocument/publishDiagnostics") {
            const Value* params = protocol::property(*message, "params");
            const Value* values = params ? protocol::property(*params, "diagnostics") : nullptr;
            diagnostics = values && values->type == ValueType::List &&
                          !std::get<std::shared_ptr<ValueList>>(values->data)->empty();
        }
        const auto id = protocol::intProperty(*message, "id");
        const Value* result = protocol::property(*message, "result");
        if (id == 2 && result && result->type == ValueType::List &&
            !std::get<std::shared_ptr<ValueList>>(result->data)->empty()) completion = true;
        if (id == 3 && result && result->type == ValueType::Dict) hover = true;
        if (id == 4 && result && result->type == ValueType::Dict) definition = true;
    }
    expect(initialized && diagnostics && completion && hover && definition,
           "LSP should provide capabilities, diagnostics, completion, hover, and definition");
}

class CaptureDebugObserver final : public DebugObserver {
public:
    void beforeStatement(const SourceLocation&, Interpreter& interpreter) override {
        ++statements;
        const auto frames = interpreter.debugFrames();
        if (!frames.empty()) sawFunctionFrame = true;
        const auto scopes = interpreter.debugScopes();
        if (scopes.size() > 1 && scopes.back().contains("value")) sawLocal = true;
    }
    int statements = 0;
    bool sawFunctionFrame = false;
    bool sawLocal = false;
};

void testRuntimeInspectionAndDapProtocol() {
    const std::string source =
        "fn inspect(value: int) -> int then:\n"
        "    doubled = value * int(2)\n"
        "    return doubled\n"
        "console.print(inspect(int(4)))\n";
    Program program = parse(source);
    std::istringstream runtimeInput;
    std::ostringstream runtimeOutput;
    std::ostringstream runtimeErrors;
    Interpreter interpreter(runtimeInput, runtimeOutput, runtimeErrors);
    CaptureDebugObserver observer;
    interpreter.setDebugObserver(&observer);
    interpreter.execute(program, source);
    expect(observer.statements >= 3 && observer.sawFunctionFrame && observer.sawLocal,
           "runtime inspection should expose statement boundaries, function frames, and locals");

    using protocol::dictionary;
    std::string messages;
    messages += protocolFrame(dictionary({{"seq", Value::integer(1)}, {"type", Value::string("request")},
        {"command", Value::string("initialize")}, {"arguments", dictionary()}}));
    messages += protocolFrame(dictionary({{"seq", Value::integer(2)}, {"type", Value::string("request")},
        {"command", Value::string("disconnect")}, {"arguments", dictionary()}}));
    std::istringstream dapInput(messages);
    std::ostringstream dapOutput;
    expect(runDebugAdapter(dapInput, dapOutput) == 0, "debug adapter should complete initialize/disconnect");
    std::istringstream dapResponses(dapOutput.str());
    bool capabilities = false;
    bool initializedEvent = false;
    bool terminatedEvent = false;
    while (const auto message = protocol::readMessage(dapResponses)) {
        if (protocol::stringProperty(*message, "type") == "response" &&
            protocol::stringProperty(*message, "command") == "initialize" &&
            protocol::boolProperty(*message, "success")) capabilities = true;
        if (protocol::stringProperty(*message, "event") == "initialized") initializedEvent = true;
        if (protocol::stringProperty(*message, "event") == "terminated") terminatedEvent = true;
    }
    expect(capabilities && initializedEvent && terminatedEvent,
           "DAP should advertise capabilities and emit lifecycle events");
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, void (*)()>> tests = {
        {"lexer basics", testLexerBasics},
        {"invalid indentation", testInvalidIndentation},
        {"addition precedence", testAdditionAndPrecedence},
        {"type preservation", testTypePreservation},
        {"conditions loops break continue", testConditionsLoopsBreakContinue},
        {"functions scopes recursion", testFunctionsAndScopes},
        {"input conversion", testInputConversion},
        {"lf ranges retries", testLfRangesAndRetries},
        {"lf custom validator combined order", testLfCustomValidatorAndCombinedOrder},
        {"lf multiline unicode validator", testLfMultilineAndUnicodeValidator},
        {"lf lazy fallback", testLfLazyFallback},
        {"lf static errors validator failure", testLfStaticErrorsAndValidatorFailure},
        {"try catch error values", testTryCatchAndErrorValues},
        {"uncatchable errors halt", testUncatchableErrorsStillHalt},
        {"phase3 stdlib collision", testPhase3StandardLibraryAndCollision},
        {"phase3 input delta validation", testPhase3InputAndDeltaValidation},
        {"phase3 texture font obj assets", testPhase3TextureFontAndObjAssets},
        {"phase3 wave decoding", testPhase3WaveDecoding},
        {"general concat and combine compatibility", testGeneralConcatAndCombineCompatibility},
        {"compound assignments target once", testCompoundAssignmentsAndTargetOnce},
        {"compound division modulo zero", testCompoundDivisionAndModuloByZero},
        {"objects nested functions identity", testObjectsNestedFunctionsAndIdentity},
        {"object property errors cycles", testObjectPropertyErrorsAndCycles},
        {"for list range break continue scope", testForListRangeBreakContinueAndScope},
        {"enums constants", testEnumsAndConstants},
        {"native assertions", testNativeAssertions},
        {"multiple diagnostics source spans", testMultipleDiagnosticsAndSourceSpans},
        {"object list string stress", testObjectListStringStress},
        {"ranges random", testRangesAndRandom},
        {"file operations", testFiles},
        {"missing name suggestion", testMissingNameSuggestion},
        {"syntax error", testSyntaxError},
        {"runtime error", testRuntimeError},
        {"formatter", testFormatter},
        {"version text", testVersionText},
        {"update metadata", testUpdateMetadata},
        {"invalid update metadata", testInvalidUpdateMetadata},
        {"dictionaries tuple destructuring", testDictionariesAndTupleDestructuring},
        {"project loading build bundle", testProjectLoadingAndBuildBundle},
        {"json codec limits", testJsonCodecAndLimits},
        {"tasks args env headless", testTasksArgumentsEnvironmentAndHeadless},
        {"native HTTP async runtime", testNativeHttpAndAsyncRuntime},
        {"native WebSocket runtime", testNativeWebSocketRuntime},
        {"awaitable WebSocket callbacks", testAwaitableWebSocketCallbacks},
        {"HTTP server webhook SSE stress", testHttpServerWebhookSseAndStress},
        {"automation event scheduler runtime", testAutomationRuntime},
        {"language server protocol", testLanguageServerProtocol},
        {"runtime inspection DAP protocol", testRuntimeInspectionAndDapProtocol},
    };

    int failures = 0;
    for (const auto& [name, fn] : tests) {
        try {
            fn();
            std::cout << "[pass] " << name << "\n";
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "[fail] " << name << ": " << error.what() << "\n";
        }
    }
    return failures == 0 ? 0 : 1;
}
