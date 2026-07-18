#include "lsp/LanguageServer.h"

#include "builtins/Builtins.h"
#include "diagnostics/Error.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "protocol/JsonRpc.h"
#include "version/Version.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <regex>
#include <sstream>
#include <unordered_map>

namespace snake {

namespace {

using protocol::dictionary;

Value position(std::size_t line, std::size_t character) {
    return dictionary({{"line", Value::integer(static_cast<std::int64_t>(line))},
                       {"character", Value::integer(static_cast<std::int64_t>(character))}});
}

Value range(std::size_t line, std::size_t start, std::size_t end) {
    return dictionary({{"start", position(line, start)}, {"end", position(line, end)}});
}

std::string uriToPath(std::string uri) {
    constexpr std::string_view prefix = "file:///";
    if (uri.starts_with(prefix)) uri.erase(0, prefix.size());
    std::string decoded;
    for (std::size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            const auto hex = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const int high = hex(uri[i + 1]);
            const int low = hex(uri[i + 2]);
            if (high >= 0 && low >= 0) {
                decoded.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        decoded.push_back(uri[i] == '/' ? std::filesystem::path::preferred_separator : uri[i]);
    }
    return decoded;
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        result.push_back(std::move(line));
    }
    if (result.empty()) result.emplace_back();
    return result;
}

std::string wordAt(const std::string& text, std::size_t line, std::size_t character) {
    const auto sourceLines = lines(text);
    if (line >= sourceLines.size()) return {};
    const std::string& current = sourceLines[line];
    character = std::min(character, current.size());
    std::size_t start = character;
    std::size_t end = character;
    const auto part = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '.'; };
    while (start > 0 && part(current[start - 1])) --start;
    while (end < current.size() && part(current[end])) ++end;
    return current.substr(start, end - start);
}

class Server {
public:
    Server(std::istream& input, std::ostream& output) : input_(input), output_(output) {}

    int run() {
        while (const auto message = protocol::readMessage(input_)) {
            const std::string method = protocol::stringProperty(*message, "method");
            const Value* id = protocol::property(*message, "id");
            const Value* params = protocol::property(*message, "params");
            if (method == "initialize") {
                respond(id, initializeResult());
            } else if (method == "initialized") {
            } else if (method == "shutdown") {
                shutdown_ = true;
                respond(id, Value::none());
            } else if (method == "exit") {
                return shutdown_ ? 0 : 1;
            } else if (method == "textDocument/didOpen" && params) {
                const Value* document = protocol::property(*params, "textDocument");
                if (document) {
                    const std::string uri = protocol::stringProperty(*document, "uri");
                    documents_[uri] = protocol::stringProperty(*document, "text");
                    publishDiagnostics(uri);
                }
            } else if (method == "textDocument/didChange" && params) {
                didChange(*params);
            } else if (method == "textDocument/didClose" && params) {
                const Value* document = protocol::property(*params, "textDocument");
                const std::string uri = document ? protocol::stringProperty(*document, "uri") : std::string{};
                documents_.erase(uri);
                send("textDocument/publishDiagnostics",
                     dictionary({{"uri", Value::string(uri)}, {"diagnostics", Value::list({})}}));
            } else if (method == "textDocument/completion" && params) {
                respond(id, completion(*params));
            } else if (method == "textDocument/hover" && params) {
                respond(id, hover(*params));
            } else if (method == "textDocument/definition" && params) {
                respond(id, definition(*params));
            } else if (id) {
                error(id, -32601, "Method not found: " + method);
            }
        }
        return 0;
    }

private:
    Value initializeResult() {
        return dictionary({
            {"capabilities", dictionary({
                {"textDocumentSync", Value::integer(1)},
                {"completionProvider", dictionary({{"triggerCharacters", Value::list({Value::string(".")})}})},
                {"hoverProvider", Value::boolean(true)},
                {"definitionProvider", Value::boolean(true)}
            })},
            {"serverInfo", dictionary({{"name", Value::string("Snake Language Server")},
                                        {"version", Value::string(componentVersions().languageServer)}})}
        });
    }

    void didChange(const Value& params) {
        const Value* document = protocol::property(params, "textDocument");
        const Value* changes = protocol::property(params, "contentChanges");
        if (!document || !changes || changes->type != ValueType::List) return;
        const std::string uri = protocol::stringProperty(*document, "uri");
        const auto values = std::get<std::shared_ptr<ValueList>>(changes->data);
        if (!values->empty()) documents_[uri] = protocol::stringProperty(values->back(), "text");
        publishDiagnostics(uri);
    }

    void publishDiagnostics(const std::string& uri) {
        ValueList diagnostics;
        const auto found = documents_.find(uri);
        if (found != documents_.end()) {
            const std::string path = uriToPath(uri);
            std::vector<SnakeError> errors;
            try {
                Lexer lexer(path, found->second);
                Parser parser(lexer.tokenize(), found->second);
                Program program = parser.parse();
                SemanticAnalyzer analyzer;
                errors = analyzer.analyzeAll(program);
            } catch (const SnakeError& error) {
                errors.push_back(error);
            }
            for (const auto& error : errors) {
                const auto& location = error.location();
                diagnostics.push_back(dictionary({
                    {"range", range(location.line > 0 ? location.line - 1 : 0,
                                    location.column > 0 ? location.column - 1 : 0,
                                    location.endColumn > 0 ? location.endColumn - 1 : location.column)},
                    {"severity", Value::integer(1)},
                    {"source", Value::string("Snake")},
                    {"code", Value::string(errorKindCategory(error.kind()))},
                    {"message", Value::string(error.what())}
                }));
            }
        }
        send("textDocument/publishDiagnostics",
             dictionary({{"uri", Value::string(uri)}, {"diagnostics", Value::list(std::move(diagnostics))}}));
    }

    Value completion(const Value&) {
        static const std::vector<std::string> keywords = {
            "fn", "enum", "const", "if", "else", "while", "for", "in", "try", "catch",
            "return", "break", "continue", "then", "true", "false", "and", "or", "not"
        };
        BuiltinRegistry registry;
        std::vector<std::string> names = registry.names();
        names.insert(names.end(), keywords.begin(), keywords.end());
        names.insert(names.end(), {"dict", "tuple", "json", "net", "task", "args", "env"});
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        ValueList items;
        for (const auto& name : names) {
            items.push_back(dictionary({{"label", Value::string(name)},
                                        {"kind", Value::integer(name.find('.') == std::string::npos ? 6 : 3)},
                                        {"detail", Value::string("Snake symbol")}}));
        }
        return Value::list(std::move(items));
    }

    Value hover(const Value& params) {
        const auto [uri, line, character] = documentPosition(params);
        const auto found = documents_.find(uri);
        if (found == documents_.end()) return Value::none();
        const std::string word = wordAt(found->second, line, character);
        if (word.empty()) return Value::none();
        std::string detail;
        if (word == "dict") detail = "`dict` - insertion-ordered string-keyed collection";
        else if (word == "tuple") detail = "`tuple` - immutable return/destructuring group";
        else if (word.starts_with("net.")) detail = "`" + word + "` - native Snake networking API";
        else if (word.starts_with("render2d.") || word.starts_with("render3d.")) detail = "`" + word + "` - Snake rendering API";
        else {
            const std::regex declaration("(?:const\\s+)?" + word + "\\s*=\\s*(bool|int|float|str|list|dict|object)\\s*\\(");
            std::smatch match;
            if (std::regex_search(found->second, match, declaration)) detail = "`" + word + ": " + match[1].str() + "`";
            else detail = "`" + word + "` - Snake symbol";
        }
        return dictionary({{"contents", dictionary({{"kind", Value::string("markdown")},
                                                       {"value", Value::string(detail)}})}});
    }

    Value definition(const Value& params) {
        const auto [uri, line, character] = documentPosition(params);
        const auto found = documents_.find(uri);
        if (found == documents_.end()) return Value::none();
        const std::string word = wordAt(found->second, line, character);
        const auto sourceLines = lines(found->second);
        const std::regex declaration("^\\s*(?:fn\\s+|enum\\s+|const\\s+)?" + word + "(?:\\s*\\(|\\s*=|\\s+then)");
        for (std::size_t index = 0; index < sourceLines.size(); ++index) {
            if (std::regex_search(sourceLines[index], declaration)) {
                const auto column = sourceLines[index].find(word);
                return dictionary({{"uri", Value::string(uri)},
                                   {"range", range(index, column, column + word.size())}});
            }
        }
        return Value::none();
    }

    std::tuple<std::string, std::size_t, std::size_t> documentPosition(const Value& params) const {
        const Value* document = protocol::property(params, "textDocument");
        const Value* point = protocol::property(params, "position");
        return {document ? protocol::stringProperty(*document, "uri") : std::string{},
                point ? static_cast<std::size_t>(protocol::intProperty(*point, "line")) : 0,
                point ? static_cast<std::size_t>(protocol::intProperty(*point, "character")) : 0};
    }

    void respond(const Value* id, Value result) {
        if (!id) return;
        protocol::writeMessage(output_, dictionary({{"jsonrpc", Value::string("2.0")},
                                                     {"id", *id}, {"result", std::move(result)}}));
    }

    void error(const Value* id, std::int64_t code, const std::string& message) {
        if (!id) return;
        protocol::writeMessage(output_, dictionary({{"jsonrpc", Value::string("2.0")}, {"id", *id},
            {"error", dictionary({{"code", Value::integer(code)}, {"message", Value::string(message)}})}}));
    }

    void send(const std::string& method, Value params) {
        protocol::writeMessage(output_, dictionary({{"jsonrpc", Value::string("2.0")},
                                                     {"method", Value::string(method)},
                                                     {"params", std::move(params)}}));
    }

    std::istream& input_;
    std::ostream& output_;
    std::unordered_map<std::string, std::string> documents_;
    bool shutdown_ = false;
};

} // namespace

int runLanguageServer(std::istream& input, std::ostream& output) {
    try {
        return Server(input, output).run();
    } catch (const SnakeError&) {
        return 1;
    }
}

} // namespace snake
