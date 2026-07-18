#include "dap/DebugAdapter.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "project/Project.h"
#include "protocol/JsonRpc.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace snake {

namespace {

using protocol::dictionary;

struct DebugTermination {};

Program parseFile(const std::filesystem::path& path, std::string& source) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not open debug program.");
    std::ostringstream buffer;
    buffer << input.rdbuf();
    source = buffer.str();
    Lexer lexer(path.string(), source);
    Parser parser(lexer.tokenize(), source);
    return parser.parse();
}

std::string sourceForError(const SnakeError& error) {
    std::ifstream input(error.location().file, std::ios::binary);
    std::ostringstream buffer;
    if (input) buffer << input.rdbuf();
    return buffer.str();
}

std::filesystem::path normalizedPath(const std::string& path) {
    std::error_code error;
    const auto result = std::filesystem::weakly_canonical(std::filesystem::path(path), error);
    return error ? std::filesystem::absolute(path).lexically_normal() : result;
}

class Adapter final : public DebugObserver {
public:
    Adapter(std::istream& input, std::ostream& output) : input_(input), output_(output) {}

    ~Adapter() override {
        requestTermination();
        if (debugThread_.joinable()) debugThread_.join();
    }

    int run() {
        while (const auto request = protocol::readMessage(input_)) {
            if (protocol::stringProperty(*request, "type") != "request") continue;
            const std::string command = protocol::stringProperty(*request, "command");
            if (command == "initialize") initialize(*request);
            else if (command == "launch") launch(*request);
            else if (command == "setBreakpoints") setBreakpoints(*request);
            else if (command == "configurationDone") configurationDone(*request);
            else if (command == "threads") threads(*request);
            else if (command == "stackTrace") stackTrace(*request);
            else if (command == "scopes") scopes(*request);
            else if (command == "variables") variables(*request);
            else if (command == "continue") resume(*request, StepMode::Continue);
            else if (command == "next") resume(*request, StepMode::Over);
            else if (command == "stepIn") resume(*request, StepMode::Into);
            else if (command == "stepOut") resume(*request, StepMode::Out);
            else if (command == "pause") pause(*request);
            else if (command == "disconnect" || command == "terminate") {
                requestTermination();
                response(*request);
                if (!terminatedEventSent_.load()) event("terminated");
                return 0;
            } else {
                response(*request, dictionary(), false, "Unsupported DAP command '" + command + "'.");
            }
        }
        return 0;
    }

    void beforeStatement(const SourceLocation& location, Interpreter& interpreter) override {
        std::unique_lock lock(stateMutex_);
        if (terminateRequested_) throw DebugTermination{};
        const auto file = normalizedPath(location.file).string();
        const std::size_t depth = interpreter.debugCallDepth();
        bool shouldStop = false;
        std::string reason = "step";
        if (entryPending_) {
            entryPending_ = false;
            shouldStop = true;
            reason = "entry";
        } else if (pauseRequested_) {
            pauseRequested_ = false;
            shouldStop = true;
            reason = "pause";
        } else if (const auto found = breakpoints_.find(file);
                   found != breakpoints_.end() && found->second.contains(location.line)) {
            shouldStop = true;
            reason = "breakpoint";
        } else if (stepMode_ == StepMode::Into) {
            shouldStop = true;
        } else if (stepMode_ == StepMode::Over && depth <= stepDepth_) {
            shouldStop = true;
        } else if (stepMode_ == StepMode::Out && depth < stepDepth_) {
            shouldStop = true;
        }
        if (!shouldStop) return;

        stepMode_ = StepMode::Continue;
        stoppedLocation_ = location;
        stoppedFrames_ = interpreter.debugFrames();
        stoppedScopes_ = interpreter.debugScopes();
        references_.clear();
        stopped_ = true;
        lock.unlock();
        event("stopped", dictionary({{"reason", Value::string(reason)},
                                      {"threadId", Value::integer(1)},
                                      {"allThreadsStopped", Value::boolean(true)}}));
        lock.lock();
        stateCondition_.wait(lock, [&] { return !stopped_ || terminateRequested_; });
        if (terminateRequested_) throw DebugTermination{};
    }

private:
    enum class StepMode { Continue, Into, Over, Out };

    void initialize(const Value& request) {
        response(request, dictionary({
            {"supportsConfigurationDoneRequest", Value::boolean(true)},
            {"supportsTerminateRequest", Value::boolean(true)},
            {"supportsPauseRequest", Value::boolean(true)},
            {"supportsSetVariable", Value::boolean(false)}
        }));
        event("initialized");
    }

    void launch(const Value& request) {
        const Value* arguments = protocol::property(request, "arguments");
        const std::string programPath = arguments ? protocol::stringProperty(*arguments, "program") : std::string{};
        if (programPath.empty()) {
            response(request, dictionary(), false, "launch requires a program path.");
            return;
        }
        try {
            programPath_ = normalizedPath(programPath);
            const bool project = programPath_.filename() == "snake.project" || std::filesystem::is_directory(programPath_);
            if (project) {
                project_ = std::make_unique<LoadedProject>(loadProject(programPath_));
                program_ = &project_->program;
                programPath_ = project_->config.entry;
            } else {
                singleProgram_ = std::make_unique<Program>(parseFile(programPath_, source_));
                program_ = singleProgram_.get();
            }
            const bool headless = arguments && protocol::boolProperty(*arguments, "headless");
            SemanticAnalyzer analyzer(headless);
            analyzer.analyze(*program_);
            headless_ = headless;
            stopOnEntry_ = arguments && protocol::boolProperty(*arguments, "stopOnEntry");
            if (arguments) {
                if (const Value* values = protocol::property(*arguments, "args"); values && values->type == ValueType::List) {
                    for (const auto& value : *std::get<std::shared_ptr<ValueList>>(values->data)) {
                        if (value.type == ValueType::Str) arguments_.push_back(std::get<std::string>(value.data));
                    }
                }
            }
            response(request);
        } catch (const SnakeError& error) {
            response(request, dictionary(), false, error.what());
        }
    }

    void setBreakpoints(const Value& request) {
        const Value* arguments = protocol::property(request, "arguments");
        const Value* source = arguments ? protocol::property(*arguments, "source") : nullptr;
        const std::string path = source ? protocol::stringProperty(*source, "path") : std::string{};
        const std::string canonical = normalizedPath(path).string();
        std::set<std::size_t> lines;
        ValueList result;
        if (arguments) {
            if (const Value* requested = protocol::property(*arguments, "breakpoints"); requested && requested->type == ValueType::List) {
                for (const auto& item : *std::get<std::shared_ptr<ValueList>>(requested->data)) {
                    const auto line = static_cast<std::size_t>(protocol::intProperty(item, "line"));
                    if (line > 0) lines.insert(line);
                    result.push_back(dictionary({{"verified", Value::boolean(line > 0 && std::filesystem::is_regular_file(canonical))},
                                                 {"line", Value::integer(static_cast<std::int64_t>(line))}}));
                }
            }
        }
        {
            std::lock_guard lock(stateMutex_);
            breakpoints_[canonical] = std::move(lines);
        }
        response(request, dictionary({{"breakpoints", Value::list(std::move(result))}}));
    }

    void configurationDone(const Value& request) {
        response(request);
        if (!program_ || debugThread_.joinable()) return;
        entryPending_ = stopOnEntry_;
        debugThread_ = std::thread([this] { runDebuggee(); });
    }

    void runDebuggee() {
        std::istringstream input;
        std::ostringstream output;
        std::ostringstream errors;
        try {
            interpreter_ = std::make_unique<Interpreter>(input, output, errors);
            interpreter_->setDebugObserver(this);
            interpreter_->setHeadless(headless_);
            interpreter_->setScriptArguments(arguments_);
            if (project_) interpreter_->setProjectContext(project_->config.root, project_->config.assetRoot);
            interpreter_->execute(*program_, source_);
            sendProgramOutput(output.str(), "stdout");
            sendProgramOutput(errors.str(), "stderr");
            event("exited", dictionary({{"exitCode", Value::integer(0)}}));
        } catch (const DebugTermination&) {
        } catch (const SnakeError& error) {
            sendProgramOutput(formatSnakeError(error, sourceForError(error)), "stderr");
            event("stopped", dictionary({{"reason", Value::string("exception")},
                                          {"description", Value::string(error.what())},
                                          {"threadId", Value::integer(1)},
                                          {"allThreadsStopped", Value::boolean(true)}}));
            event("exited", dictionary({{"exitCode", Value::integer(1)}}));
        } catch (const std::exception& error) {
            sendProgramOutput(std::string("Snake debugger internal error: ") + error.what() + "\n", "stderr");
            event("exited", dictionary({{"exitCode", Value::integer(1)}}));
        }
        interpreter_.reset();
        event("terminated");
    }

    void threads(const Value& request) {
        response(request, dictionary({{"threads", Value::list({dictionary({
            {"id", Value::integer(1)}, {"name", Value::string("Snake main thread")}})})}}));
    }

    void stackTrace(const Value& request) {
        std::lock_guard lock(stateMutex_);
        ValueList frames;
        const std::string currentName = stoppedFrames_.empty() ? "<main>" : stoppedFrames_.back().name;
        frames.push_back(frame(1, currentName, stoppedLocation_));
        int id = 2;
        if (stoppedFrames_.size() > 1) {
            for (auto it = stoppedFrames_.rbegin() + 1; it != stoppedFrames_.rend(); ++it) {
                frames.push_back(frame(id++, it->name, it->location));
            }
        }
        response(request, dictionary({{"stackFrames", Value::list(std::move(frames))},
                                      {"totalFrames", Value::integer(id - 1)}}));
    }

    Value frame(int id, const std::string& name, const SourceLocation& location) const {
        return dictionary({{"id", Value::integer(id)}, {"name", Value::string(name)},
                           {"line", Value::integer(static_cast<std::int64_t>(location.line))},
                           {"column", Value::integer(static_cast<std::int64_t>(location.column))},
                           {"source", dictionary({{"name", Value::string(std::filesystem::path(location.file).filename().string())},
                                                   {"path", Value::string(normalizedPath(location.file).string())}})}});
    }

    void scopes(const Value& request) {
        response(request, dictionary({{"scopes", Value::list({
            dictionary({{"name", Value::string("Locals")}, {"variablesReference", Value::integer(2)},
                        {"expensive", Value::boolean(false)}}),
            dictionary({{"name", Value::string("Globals")}, {"variablesReference", Value::integer(1)},
                        {"expensive", Value::boolean(false)}})
        })}}));
    }

    void variables(const Value& request) {
        const Value* arguments = protocol::property(request, "arguments");
        const auto reference = arguments ? protocol::intProperty(*arguments, "variablesReference") : 0;
        std::lock_guard lock(stateMutex_);
        ValueList result;
        if (reference == 1 && !stoppedScopes_.empty()) {
            appendVariables(result, stoppedScopes_.front());
        } else if (reference == 2 && stoppedScopes_.size() > 1) {
            appendVariables(result, stoppedScopes_.back());
        } else if (const auto found = references_.find(reference); found != references_.end()) {
            appendChildren(result, found->second);
        }
        response(request, dictionary({{"variables", Value::list(std::move(result))}}));
    }

    void appendVariables(ValueList& output, const std::unordered_map<std::string, Variable>& variables) {
        std::vector<std::string> names;
        for (const auto& [name, value] : variables) { (void)value; names.push_back(name); }
        std::sort(names.begin(), names.end());
        for (const auto& name : names) output.push_back(variable(name, variables.at(name).value));
    }

    Value variable(const std::string& name, const Value& value) {
        std::int64_t reference = 0;
        if (value.type == ValueType::List || value.type == ValueType::Dict || value.type == ValueType::Object ||
            value.type == ValueType::Tuple || value.type == ValueType::Error) {
            reference = nextReference_++;
            references_[reference] = value;
        }
        return dictionary({{"name", Value::string(name)}, {"value", Value::string(value.display())},
                           {"type", Value::string(value.typeName())},
                           {"variablesReference", Value::integer(reference)}});
    }

    void appendChildren(ValueList& output, const Value& value) {
        if (value.type == ValueType::List) {
            const auto list = std::get<std::shared_ptr<ValueList>>(value.data);
            for (std::size_t i = 0; i < list->size(); ++i) output.push_back(variable("[" + std::to_string(i) + "]", (*list)[i]));
        } else if (value.type == ValueType::Tuple) {
            const auto tuple = std::get<std::shared_ptr<TupleValue>>(value.data);
            for (std::size_t i = 0; i < tuple->values.size(); ++i) output.push_back(variable("[" + std::to_string(i) + "]", tuple->values[i]));
        } else if (value.type == ValueType::Dict) {
            for (const auto& [key, item] : std::get<std::shared_ptr<ValueDictionary>>(value.data)->entries) output.push_back(variable(key, item));
        } else if (value.type == ValueType::Object) {
            for (const auto& [key, item] : *std::get<std::shared_ptr<ValueObject>>(value.data)) output.push_back(variable(key, item));
        } else if (value.type == ValueType::Error) {
            const auto& error = std::get<ErrorValue>(value.data);
            output.push_back(variable("message", Value::string(error.message)));
            output.push_back(variable("category", Value::string(error.category)));
            output.push_back(variable("file", Value::string(error.file)));
            output.push_back(variable("line", Value::integer(error.line)));
            output.push_back(variable("column", Value::integer(error.column)));
        }
    }

    void resume(const Value& request, StepMode mode) {
        {
            std::lock_guard lock(stateMutex_);
            stepMode_ = mode;
            stepDepth_ = stoppedFrames_.size();
            stopped_ = false;
        }
        stateCondition_.notify_all();
        response(request, mode == StepMode::Continue
            ? dictionary({{"allThreadsContinued", Value::boolean(true)}}) : dictionary());
    }

    void pause(const Value& request) {
        {
            std::lock_guard lock(stateMutex_);
            pauseRequested_ = true;
        }
        response(request);
    }

    void requestTermination() {
        {
            std::lock_guard lock(stateMutex_);
            terminateRequested_ = true;
            stopped_ = false;
        }
        stateCondition_.notify_all();
    }

    void sendProgramOutput(const std::string& text, const std::string& category) {
        if (text.empty()) return;
        event("output", dictionary({{"category", Value::string(category)},
                                    {"output", Value::string(text)}}));
    }

    void response(const Value& request, Value body = dictionary(), bool success = true,
                  const std::string& message = {}) {
        Value result = dictionary({{"seq", Value::integer(nextSequence_++)},
                                   {"type", Value::string("response")},
                                   {"request_seq", Value::integer(protocol::intProperty(request, "seq"))},
                                   {"success", Value::boolean(success)},
                                   {"command", Value::string(protocol::stringProperty(request, "command"))},
                                   {"body", std::move(body)}});
        if (!message.empty()) {
            std::get<std::shared_ptr<ValueDictionary>>(result.data)->entries.emplace_back("message", Value::string(message));
        }
        protocol::writeMessage(output_, result, &outputMutex_);
    }

    void event(const std::string& name, Value body = dictionary()) {
        if (name == "terminated" && terminatedEventSent_.exchange(true)) return;
        protocol::writeMessage(output_, dictionary({{"seq", Value::integer(nextSequence_++)},
            {"type", Value::string("event")}, {"event", Value::string(name)}, {"body", std::move(body)}}),
            &outputMutex_);
    }

    std::istream& input_;
    std::ostream& output_;
    std::mutex outputMutex_;
    std::atomic<std::int64_t> nextSequence_{1};

    std::filesystem::path programPath_;
    std::unique_ptr<LoadedProject> project_;
    std::unique_ptr<Program> singleProgram_;
    Program* program_ = nullptr;
    std::string source_;
    std::vector<std::string> arguments_;
    bool headless_ = false;
    bool stopOnEntry_ = false;
    std::unique_ptr<Interpreter> interpreter_;
    std::thread debugThread_;

    std::mutex stateMutex_;
    std::condition_variable stateCondition_;
    std::unordered_map<std::string, std::set<std::size_t>> breakpoints_;
    bool entryPending_ = false;
    bool pauseRequested_ = false;
    bool terminateRequested_ = false;
    bool stopped_ = false;
    std::atomic_bool terminatedEventSent_{false};
    StepMode stepMode_ = StepMode::Continue;
    std::size_t stepDepth_ = 0;
    SourceLocation stoppedLocation_;
    std::vector<RuntimeDebugFrame> stoppedFrames_;
    std::vector<std::unordered_map<std::string, Variable>> stoppedScopes_;
    std::unordered_map<std::int64_t, Value> references_;
    std::int64_t nextReference_ = 10;
};

} // namespace

int runDebugAdapter(std::istream& input, std::ostream& output) {
    try {
        return Adapter(input, output).run();
    } catch (const SnakeError&) {
        return 1;
    }
}

} // namespace snake
