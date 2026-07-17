#include "diagnostics/Error.h"
#include "formatter/Formatter.h"
#include "interpreter/Interpreter.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "updater/Updater.h"
#include "version/Version.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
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
    expect(output.find("Snake expected an int.") != std::string::npos, "input should retry after wrong type");
    expect(output.ends_with("42\n"), "input conversion should return int");
}

void testCombineAndConcatRule() {
    expect(run("age = int(16)\nconsole.print(combine(\"Age \" ++ age))\n") == "Age 16\n", "combine should join values");
    try {
        (void)run("console.print(\"a\" ++ \"b\")\n");
    } catch (const SnakeError& error) {
        expect(error.kind() == ErrorKind::Type, "++ outside combine should be type error");
        return;
    }
    throw TestFailure("++ outside combine should fail");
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
        "\tconsole.print(combine(\"score~~\"++score))~~ keep\n";
    const auto formatted = formatSource(messy);
    const std::string expected =
        "score = int(1)\n"
        "if score >= 1 then:\n"
        "    console.print(combine(\"score~~\" ++ score))  ~~ keep\n";
    expect(formatted.text == expected, "formatter should normalize spacing, indentation, and preserve comments/strings");
}

void testVersionText() {
    const std::string text = longVersionText();
    expect(text.find("Snake 0.1.1") != std::string::npos, "version text should include Snake version");
    expect(text.find("Interpreter: 0.1.1") != std::string::npos, "version text should include interpreter version");
    expect(text.find("Language Server: 0.1.1") != std::string::npos, "version text should include language server version");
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
        {"combine concat rule", testCombineAndConcatRule},
        {"ranges random", testRangesAndRandom},
        {"file operations", testFiles},
        {"missing name suggestion", testMissingNameSuggestion},
        {"syntax error", testSyntaxError},
        {"runtime error", testRuntimeError},
        {"formatter", testFormatter},
        {"version text", testVersionText},
        {"update metadata", testUpdateMetadata},
        {"invalid update metadata", testInvalidUpdateMetadata},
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
