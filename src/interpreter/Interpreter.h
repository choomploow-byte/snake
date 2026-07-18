#pragma once

#include "ast/Stmt.h"
#include "automation/AutomationRuntime.h"
#include "builtins/Builtins.h"
#include "runtime/Environment.h"

#include <iosfwd>
#include <filesystem>
#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

class Interpreter;

class DebugObserver {
public:
    virtual ~DebugObserver() = default;
    virtual void beforeStatement(const SourceLocation& location, Interpreter& interpreter) = 0;
};

struct RuntimeDebugFrame {
    std::string name;
    SourceLocation location;
};

struct LookingForSpec {
    ValueType target = ValueType::None;
    std::optional<RangeValue> range;
    std::string validator;
    const Expr* fallback = nullptr;
    SourceLocation location;
};

class Interpreter {
public:
    Interpreter(std::istream& input, std::ostream& output, std::ostream& errorOutput);
    ~Interpreter();

    void execute(const Program& program, const std::string& source);
    Value evaluate(const Expr& expr);

    std::istream& input() { return input_; }
    std::ostream& output() { return output_; }
    std::ostream& errors() { return errorOutput_; }

    Value callUserFunction(const std::string& name, const std::vector<Value>& args, const SourceLocation& location);
    Value callFunctionValue(const Value& function, const std::vector<Value>& args,
                            const SourceLocation& location);
    Value runTestFunction(const std::string& name, const SourceLocation& location);
    std::vector<std::string> knownNames() const;
    bool interrupted() const;
    void setProjectContext(std::filesystem::path root, std::filesystem::path assetRoot);
    void setScriptArguments(std::vector<std::string> arguments);
    void setHeadless(bool headless, bool allowAudio = false);
    void setTestMode(bool enabled) { testMode_ = enabled; }
    bool testMode() const { return testMode_; }
    bool headless() const { return headless_; }
    bool headlessAudioAllowed() const { return headlessAudioAllowed_; }
    bool executingTask() const { return executingTask_; }
    void setDebugObserver(DebugObserver* observer) { debugObserver_ = observer; }
    std::vector<std::unordered_map<std::string, Variable>> debugScopes() const;
    std::vector<RuntimeDebugFrame> debugFrames() const;
    std::size_t debugCallDepth() const { return callFrames_.size(); }
    std::filesystem::path resolveAssetPath(const std::filesystem::path& path,
                                           const SourceLocation& location) const;
    std::filesystem::path resolveDataPath(const std::filesystem::path& path,
                                          const SourceLocation& location) const;

private:
    void executeStmt(const Stmt& stmt);
    void executeBlock(const Block& block);
    void executeBlockInNewScope(const Block& block);
    void executeAssign(const AssignStmt& stmt);
    void executeDestructure(const DestructureStmt& stmt);
    void executeIf(const IfStmt& stmt);
    void executeWhile(const WhileStmt& stmt);
    void executeFor(const ForStmt& stmt);
    void executeTryCatch(const TryCatchStmt& stmt);
    void executeFunctionDeclaration(const FunctionStmt& stmt);
    void checkInterrupted(const SourceLocation& location);
    void runShutdownHandlers(const SourceLocation& location);

    Value evaluateUnary(const UnaryExpr& expr);
    Value evaluateBinary(const BinaryExpr& expr);
    Value applyBinary(BinaryOp op, const Value& left, const Value& right, const SourceLocation& location) const;
    Value evaluateCall(const CallExpr& expr);
    Value evaluateDictionaryCall(const MemberExpr& member, const CallExpr& expr, Value receiver);
    Value evaluateNativeCall(const MemberExpr& member, const CallExpr& expr, Value receiver);
    Value evaluateProcessLookup(const CallExpr& expr, bool environmentVariable);
    Value evaluateConfigLoad(const CallExpr& expr);
    Value evaluateOperationsCall(const std::string& path, const CallExpr& expr);
    Value evaluateAutomationCall(const std::string& path, const CallExpr& expr);
    Value evaluateTaskCall(const std::string& path, const CallExpr& expr);
    bool pumpScheduledJobs(const SourceLocation& location);
    bool pollTasks(const SourceLocation& location, bool drain);
    Value evaluateConsoleInput(const CallExpr& expr);
    LookingForSpec parseLookingForSpec(const CallExpr& expr);
    Value evaluateMember(const MemberExpr& expr);
    Value constructValue(const std::string& typeName, const std::vector<Value>& args, const SourceLocation& location);
    Value evaluateLookingFor(const CallExpr& expr);
    Value evaluateCombine(const CallExpr& expr);
    std::string callablePath(const Expr& expr) const;
    void ensureType(ValueType expected, const Value& actual, const SourceLocation& location, const std::string& context) const;

    std::istream& input_;
    std::ostream& output_;
    std::ostream& errorOutput_;
    Environment environment_;
    BuiltinRegistry builtins_;
    std::unordered_map<std::string, const FunctionStmt*> functions_;
    std::unordered_map<std::string, std::vector<std::string>> enums_;
    std::vector<std::string> callStack_;
    std::string source_;
    int callDepth_ = 0;
    int maxCallDepth_ = 256;
    bool allowConcat_ = false;
    std::filesystem::path projectRoot_;
    std::filesystem::path assetRoot_;
    std::vector<std::string> scriptArguments_;
    bool headless_ = false;
    bool headlessAudioAllowed_ = false;
    bool testMode_ = false;
    std::vector<Value> shutdownHandlers_;
    std::unordered_map<std::string, std::vector<Value>> signalHandlers_;
    std::unordered_map<std::string, Value> healthChecks_;
    std::unordered_map<std::string, std::vector<Value>> eventHandlers_;
    struct ScheduledJob {
        std::int64_t id = 0;
        Value function;
        bool cron = false;
        double intervalSeconds = 0.0;
        std::chrono::steady_clock::time_point next;
        automation::CronSchedule schedule;
        std::int64_t lastCronMinute = -1;
    };
    std::vector<ScheduledJob> scheduledJobs_;
    std::int64_t nextScheduledJobId_ = 1;
    bool shutdownRequested_ = false;
    bool shutdownHandlersRan_ = false;
    struct CooperativeTask {
        std::int64_t id = 0;
        const FunctionStmt* function = nullptr;
        std::size_t statement = 0;
        std::chrono::steady_clock::time_point wake;
        Environment environment;
        Environment initialEnvironment;
        std::vector<std::string> cancelHandlers;
        int maxRestarts = 0;
        int restartCount = 0;
        double backoffSeconds = 0.0;
        bool done = false;
        bool cancelled = false;
    };
    std::unordered_map<std::int64_t, CooperativeTask> tasks_;
    std::int64_t nextTaskId_ = 1;
    bool executingTask_ = false;
    std::int64_t currentTaskId_ = 0;
    std::vector<std::int64_t> activeTaskIds_;
    DebugObserver* debugObserver_ = nullptr;
    std::vector<RuntimeDebugFrame> callFrames_;
};

} // namespace snake
