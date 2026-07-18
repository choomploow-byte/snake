#include "interpreter/Interpreter.h"

#include "audio/Audio.h"
#include "diagnostics/Error.h"
#include "discord/DiscordRuntime.h"
#include "parser/Parser.h"
#include "network/Network.h"
#include "network/HttpRuntime.h"
#include "network/WebSocketRuntime.h"
#include "operations/OperationsRuntime.h"
#include "platform/windows/ConsoleControl.h"
#include "rendering2d/Render2D.h"
#include "rendering3d/Render3D.h"
#include "runtime/AsyncRuntime.h"
#include "server/HttpServerRuntime.h"

#include <cmath>
#include <algorithm>
#include <optional>
#include <sstream>
#include <thread>
#include <utility>

namespace snake {

namespace {

struct BreakSignal {};
struct ContinueSignal {};

struct ReturnSignal {
    Value value;
    SourceLocation location;
};

bool isConstructorName(const std::string& name) {
    return name == "bool" || name == "int" || name == "float" || name == "str" || name == "list" ||
           name == "dict" || name == "tuple" || name == "object";
}

bool isNamespaceName(const std::string& name) {
    return name == "console" || name == "cpu" || name == "math" || name == "file" || name == "time" ||
           name == "system" || name == "input" || name == "audio" || name == "render2d" || name == "render3d" ||
           name == "json" || name == "net" || name == "task" || name == "args" || name == "env" ||
           name == "sqlite" || name == "storage" || name == "cache" || name == "discord" ||
           name == "config" || name == "log" || name == "runtime" || name == "health" ||
           name == "metrics" || name == "process" || name == "events" || name == "scheduler" ||
           name == "http_server" ||
           name == "assert" || name == "Key" || name == "MouseButton" || name == "GamepadButton";
}

BinaryOp binaryForAssignment(AssignmentOp op, const SourceLocation& location) {
    switch (op) {
    case AssignmentOp::Add: return BinaryOp::Add;
    case AssignmentOp::Subtract: return BinaryOp::Subtract;
    case AssignmentOp::Multiply: return BinaryOp::Multiply;
    case AssignmentOp::Divide: return BinaryOp::Divide;
    case AssignmentOp::Modulo: return BinaryOp::Modulo;
    case AssignmentOp::Assign:
        break;
    }
    throw SnakeError(ErrorKind::Internal, location, "Invalid compound assignment operator.");
}

std::string stackText(const std::vector<std::string>& callStack) {
    if (callStack.empty()) {
        return {};
    }
    std::ostringstream out;
    out << "\n\nStack trace:";
    for (auto it = callStack.rbegin(); it != callStack.rend(); ++it) {
        out << "\n  in " << *it << "()";
    }
    return out.str();
}

std::optional<Value> convertInputText(const std::string& text, ValueType target) {
    try {
        switch (target) {
        case ValueType::Str:
            return Value::string(text);
        case ValueType::Int: {
            std::size_t used = 0;
            const long long value = std::stoll(text, &used);
            if (used != text.size()) return std::nullopt;
            return Value::integer(value);
        }
        case ValueType::Float: {
            std::size_t used = 0;
            const double value = std::stod(text, &used);
            if (used != text.size()) return std::nullopt;
            return Value::floating(value);
        }
        case ValueType::Bool:
            if (text == "true") return Value::boolean(true);
            if (text == "false") return Value::boolean(false);
            return std::nullopt;
        default:
            return std::nullopt;
        }
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::string expectedInputMessage(const LookingForSpec& spec) {
    const std::string article = spec.target == ValueType::Int ? "an " : "a ";
    std::string message = "Expected " + article + typeName(spec.target);
    if (spec.range) {
        const Value range = Value::numericRange(spec.range->start, spec.range->end, spec.range->integer);
        message += " from " + range.display().substr(0, range.display().find(" t ")) + " through " +
                   range.display().substr(range.display().find(" t ") + 3);
    }
    return message + ".";
}

} // namespace

Interpreter::Interpreter(std::istream& input, std::ostream& output, std::ostream& errorOutput)
    : input_(input), output_(output), errorOutput_(errorOutput) {}

void Interpreter::execute(const Program& program, const std::string& source) {
    source_ = source;
    for (const auto& stmt : program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(stmt.get())) {
            executeFunctionDeclaration(*function);
        } else if (const auto* enumeration = dynamic_cast<const EnumStmt*>(stmt.get())) {
            enums_[enumeration->name] = enumeration->members;
        }
    }

    for (const auto& stmt : program.statements) {
        if (dynamic_cast<const FunctionStmt*>(stmt.get()) || dynamic_cast<const EnumStmt*>(stmt.get())) {
            continue;
        }
        executeStmt(*stmt);
    }
}

Interpreter::~Interpreter() {
    try {
        runShutdownHandlers(SourceLocation("<shutdown>", 1, 1));
    } catch (...) {
    }
    tasks_.clear();
    http_runtime::clearMocks();
    server_runtime::shutdown();
    discord_runtime::shutdown();
    websocket_runtime::shutdown();
    async::shutdown();
    network::shutdown();
    audio::shutdown();
    render3d::close();
    render2d::close();
    operations::reset();
}

void Interpreter::setProjectContext(std::filesystem::path root, std::filesystem::path assetRoot) {
    projectRoot_ = std::filesystem::absolute(std::move(root)).lexically_normal();
    assetRoot_ = std::filesystem::absolute(std::move(assetRoot)).lexically_normal();
}

void Interpreter::setScriptArguments(std::vector<std::string> arguments) {
    scriptArguments_ = std::move(arguments);
}

void Interpreter::setHeadless(bool headless, bool allowAudio) {
    headless_ = headless;
    headlessAudioAllowed_ = headless && allowAudio;
}

std::filesystem::path Interpreter::resolveAssetPath(const std::filesystem::path& path,
                                                    const SourceLocation& location) const {
    if (path.is_absolute()) return path.lexically_normal();
    if (!assetRoot_.empty()) {
        const auto assetCandidate = (assetRoot_ / path).lexically_normal();
        if (std::filesystem::exists(assetCandidate)) return assetCandidate;
        const auto projectCandidate = (projectRoot_ / path).lexically_normal();
        if (std::filesystem::exists(projectCandidate)) return projectCandidate;
        return assetCandidate;
    }
    const std::filesystem::path source(location.file);
    const auto base = source.has_parent_path() ? std::filesystem::absolute(source).parent_path()
                                               : std::filesystem::current_path();
    return (base / path).lexically_normal();
}

std::filesystem::path Interpreter::resolveDataPath(const std::filesystem::path& path,
                                                   const SourceLocation& location) const {
    if (path == std::filesystem::path(":memory:")) return path;
    if (path.is_absolute()) return path.lexically_normal();
    if (!projectRoot_.empty()) return (projectRoot_ / path).lexically_normal();
    const std::filesystem::path source(location.file);
    const auto base = source.has_parent_path() ? std::filesystem::absolute(source).parent_path()
                                               : std::filesystem::current_path();
    return (base / path).lexically_normal();
}

Value Interpreter::evaluate(const Expr& expr) {
    checkInterrupted(expr.location);
    if (const auto* literal = dynamic_cast<const LiteralExpr*>(&expr)) {
        return literal->value;
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        if (auto* variable = environment_.find(name->name)) {
            return variable->value;
        }
        if (functions_.contains(name->name)) {
            return Value::function(name->name);
        }
        if (enums_.contains(name->name)) {
            throw SnakeError(ErrorKind::Name, expr.location,
                             "'" + name->name + "' is an enum type. Select a member such as '" +
                                 name->name + "." + enums_.at(name->name).front() + "'.");
        }
        if (isNamespaceName(name->name)) {
            throw SnakeError(ErrorKind::Name, expr.location, "'" + name->name + "' is a namespace. Use one of its built-ins.");
        }
        std::string suggestion = closestName(name->name, knownNames());
        std::string message = "Unknown name '" + name->name + "'.";
        if (!suggestion.empty()) {
            message += "\n\nDid you mean '" + suggestion + "'?";
        }
        throw SnakeError(ErrorKind::Name, expr.location, message);
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        return evaluateUnary(*unary);
    }
    if (const auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        return evaluateBinary(*binary);
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        return evaluateMember(*member);
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        return evaluateCall(*call);
    }
    if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(&expr)) {
        throw SnakeError(ErrorKind::Syntax, named->location,
                         "Named argument '" + named->name + "' cannot be evaluated outside its declaring call.");
    }
    if (const auto* list = dynamic_cast<const ListExpr*>(&expr)) {
        ValueList values;
        values.reserve(list->elements.size());
        for (const auto& element : list->elements) {
            Value value = evaluate(*element);
            if (value.type == ValueType::Tuple) {
                throw SnakeError(ErrorKind::Type, element->location,
                                 "A tuple cannot be stored in a list.");
            }
            values.push_back(std::move(value));
        }
        return Value::list(std::move(values));
    }
    if (const auto* object = dynamic_cast<const ObjectExpr*>(&expr)) {
        ValueObject values;
        for (const auto& field : object->fields) {
            Value value = evaluate(*field.value);
            if (value.type == ValueType::Tuple) {
                throw SnakeError(ErrorKind::Type, field.value->location,
                                 "A tuple cannot be stored in an object.");
            }
            values[field.key] = std::move(value);
        }
        return Value::object(std::move(values));
    }
    throw SnakeError(ErrorKind::Internal, expr.location, "Unknown expression node.");
}

void Interpreter::executeStmt(const Stmt& stmt) {
    if (debugObserver_) debugObserver_->beforeStatement(stmt.location, *this);
    checkInterrupted(stmt.location);
    if (const auto* exprStmt = dynamic_cast<const ExprStmt*>(&stmt)) {
        (void)evaluate(*exprStmt->expr);
        return;
    }
    if (const auto* assign = dynamic_cast<const AssignStmt*>(&stmt)) {
        executeAssign(*assign);
        return;
    }
    if (const auto* destructure = dynamic_cast<const DestructureStmt*>(&stmt)) {
        executeDestructure(*destructure);
        return;
    }
    if (const auto* ifStmt = dynamic_cast<const IfStmt*>(&stmt)) {
        executeIf(*ifStmt);
        return;
    }
    if (const auto* whileStmt = dynamic_cast<const WhileStmt*>(&stmt)) {
        executeWhile(*whileStmt);
        return;
    }
    if (const auto* forStmt = dynamic_cast<const ForStmt*>(&stmt)) {
        executeFor(*forStmt);
        return;
    }
    if (const auto* tryCatch = dynamic_cast<const TryCatchStmt*>(&stmt)) {
        executeTryCatch(*tryCatch);
        return;
    }
    if (dynamic_cast<const BreakStmt*>(&stmt)) {
        throw BreakSignal{};
    }
    if (dynamic_cast<const ContinueStmt*>(&stmt)) {
        throw ContinueSignal{};
    }
    if (const auto* function = dynamic_cast<const FunctionStmt*>(&stmt)) {
        executeFunctionDeclaration(*function);
        return;
    }
    if (dynamic_cast<const EnumStmt*>(&stmt)) {
        return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(&stmt)) {
        Value value = ret->value ? evaluate(*ret->value) : Value::none();
        throw ReturnSignal{std::move(value), ret->location};
    }
    throw SnakeError(ErrorKind::Internal, stmt.location, "Unknown statement node.");
}

void Interpreter::executeBlock(const Block& block) {
    for (const auto& stmt : block.statements) {
        executeStmt(*stmt);
    }
}

void Interpreter::executeBlockInNewScope(const Block& block) {
    ScopeGuard guard(environment_);
    executeBlock(block);
}

void Interpreter::executeAssign(const AssignStmt& stmt) {
    if (const auto* name = dynamic_cast<const NameExpr*>(stmt.target.get())) {
        if (auto* existing = environment_.find(name->name)) {
            if (existing->isConstant) {
                throw SnakeError(ErrorKind::Type, name->location,
                                 "Constant '" + name->name + "' cannot be reassigned.");
            }
            Value value = evaluate(*stmt.value);
            if (stmt.op != AssignmentOp::Assign) {
                value = applyBinary(binaryForAssignment(stmt.op, stmt.location), existing->value, value, stmt.location);
            }
            if (!canAssign(existing->declaredType, value.type)) {
                throw SnakeError(ErrorKind::Type, stmt.value->location,
                                 "'" + name->name + "' was defined as " + typeName(existing->declaredType) +
                                     ", but this value is " + value.typeName() + ".\n\nExpected:\n    " +
                                     name->name + " = " + typeName(existing->declaredType) + "(...)");
            }
            if (existing->declaredType == ValueType::Enum) {
                const auto& expected = std::get<EnumValue>(existing->value.data);
                const auto& incoming = std::get<EnumValue>(value.data);
                if (expected.enumName != incoming.enumName) {
                    throw SnakeError(ErrorKind::Type, stmt.value->location,
                                     "'" + name->name + "' was defined as enum " + expected.enumName +
                                         ", but this value belongs to " + incoming.enumName + ".");
                }
            }
            environment_.assign(name->name, std::move(value));
            return;
        }

        if (stmt.op != AssignmentOp::Assign) {
            throw SnakeError(ErrorKind::Name, name->location,
                             "Compound assignment requires an existing variable, but '" + name->name + "' is undefined.");
        }
        Value value = evaluate(*stmt.value);
        if (!environment_.define(name->name, std::move(value), name->location, stmt.isConstant)) {
            throw SnakeError(ErrorKind::Runtime, name->location, "Could not define variable '" + name->name + "'.");
        }
        return;
    }

    const auto* member = dynamic_cast<const MemberExpr*>(stmt.target.get());
    if (!member) {
        throw SnakeError(ErrorKind::Internal, stmt.location, "Unknown assignment target.");
    }

    Value objectValue = evaluate(*member->object);
    if (objectValue.type != ValueType::Object) {
        throw SnakeError(ErrorKind::Type, member->object->location,
                         "Property assignment expects object, got " + objectValue.typeName() + ".");
    }
    const auto object = std::get<std::shared_ptr<ValueObject>>(objectValue.data);
    auto property = object->find(member->member);
    if (stmt.op != AssignmentOp::Assign && property == object->end()) {
        throw SnakeError(ErrorKind::Name, member->location,
                         "Property '" + member->member + "' must be assigned before compound assignment.");
    }

    Value value = evaluate(*stmt.value);
    if (stmt.op != AssignmentOp::Assign) {
        value = applyBinary(binaryForAssignment(stmt.op, stmt.location), property->second, value, stmt.location);
    }
    if (valueReferencesObject(value, object.get())) {
        throw SnakeError(ErrorKind::Runtime, stmt.value->location,
                         "This property assignment would create a cyclic object graph. Snake currently rejects cycles.");
    }
    if (property != object->end()) {
        if (!canAssign(property->second.type, value.type)) {
            const std::string path = pathFromExpr(*stmt.target);
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             "'" + path + "' was defined as " + property->second.typeName() +
                                 ", but this value is " + value.typeName() + ".\n\nExpected:\n    " + path +
                                 " = " + property->second.typeName() + "(...)");
        }
        if (property->second.type == ValueType::Enum) {
            const auto& expected = std::get<EnumValue>(property->second.data);
            const auto& incoming = std::get<EnumValue>(value.data);
            if (expected.enumName != incoming.enumName) {
                throw SnakeError(ErrorKind::Type, stmt.value->location,
                                 "Property '" + pathFromExpr(*stmt.target) + "' was defined as enum " +
                                     expected.enumName + ", but this value belongs to " + incoming.enumName + ".");
            }
        }
        property->second = std::move(value);
    } else {
        object->emplace(member->member, std::move(value));
    }
}

void Interpreter::executeDestructure(const DestructureStmt& stmt) {
    const Value result = evaluate(*stmt.value);
    if (result.type != ValueType::Tuple) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         "Destructuring expects tuple, got " + result.typeName() + ".");
    }
    const auto& values = std::get<std::shared_ptr<TupleValue>>(result.data)->values;
    if (values.size() != stmt.targets.size()) {
        throw SnakeError(ErrorKind::Type, stmt.location,
                         "Tuple destructuring expected " + std::to_string(values.size()) +
                             " target(s), but got " + std::to_string(stmt.targets.size()) + ".");
    }

    for (std::size_t i = 0; i < stmt.targets.size(); ++i) {
        if (const auto* existing = environment_.find(stmt.targets[i].name)) {
            if (existing->isConstant) {
                throw SnakeError(ErrorKind::Type, stmt.targets[i].location,
                                 "Constant '" + stmt.targets[i].name + "' cannot be reassigned.");
            }
            if (!canAssign(existing->declaredType, values[i].type)) {
                throw SnakeError(ErrorKind::Type, stmt.targets[i].location,
                                 "Destructuring target '" + stmt.targets[i].name + "' expected " +
                                     typeName(existing->declaredType) + ", got " + values[i].typeName() + ".");
            }
            if (existing->declaredType == ValueType::Enum) {
                const auto& expected = std::get<EnumValue>(existing->value.data);
                const auto& incoming = std::get<EnumValue>(values[i].data);
                if (expected.enumName != incoming.enumName) {
                    throw SnakeError(ErrorKind::Type, stmt.targets[i].location,
                                     "Destructuring target '" + stmt.targets[i].name + "' expected enum " +
                                         expected.enumName + ", got " + incoming.enumName + ".");
                }
            }
        }
    }

    for (std::size_t i = 0; i < stmt.targets.size(); ++i) {
        if (environment_.find(stmt.targets[i].name)) {
            environment_.assign(stmt.targets[i].name, values[i]);
        } else if (!environment_.define(stmt.targets[i].name, values[i], stmt.targets[i].location)) {
            throw SnakeError(ErrorKind::Runtime, stmt.targets[i].location,
                             "Could not define destructuring target '" + stmt.targets[i].name + "'.");
        }
    }
}

void Interpreter::executeIf(const IfStmt& stmt) {
    for (const auto& branch : stmt.branches) {
        if (evaluate(*branch.condition).isTruthy()) {
            executeBlockInNewScope(branch.body);
            return;
        }
    }
    if (stmt.elseBody.has_value()) {
        executeBlockInNewScope(*stmt.elseBody);
    }
}

void Interpreter::executeWhile(const WhileStmt& stmt) {
    while (evaluate(*stmt.condition).isTruthy()) {
        checkInterrupted(stmt.location);
        try {
            executeBlockInNewScope(stmt.body);
        } catch (const ContinueSignal&) {
            continue;
        } catch (const BreakSignal&) {
            break;
        }
    }
}

void Interpreter::executeFor(const ForStmt& stmt) {
    const Value iterable = evaluate(*stmt.iterable);
    ScopeGuard loopScope(environment_);
    environment_.define(stmt.variable, Value::none(), stmt.location);

    auto executeIteration = [&](const Value& value) {
        environment_.assign(stmt.variable, value);
        try {
            executeBlockInNewScope(stmt.body);
            return true;
        } catch (const ContinueSignal&) {
            return true;
        } catch (const BreakSignal&) {
            return false;
        }
    };

    if (iterable.type == ValueType::Range) {
        const auto range = std::get<RangeValue>(iterable.data);
        if (!range.integer) {
            throw SnakeError(ErrorKind::Type, stmt.iterable->location,
                             "A for-loop range must use int endpoints.");
        }
        if (range.start > range.end) {
            throw SnakeError(ErrorKind::Runtime, stmt.iterable->location,
                             "A for-loop range must start at or below its end.");
        }
        const auto start = static_cast<std::int64_t>(range.start);
        const auto end = static_cast<std::int64_t>(range.end);
        for (std::int64_t value = start; value <= end; ++value) {
            checkInterrupted(stmt.location);
            if (!executeIteration(Value::integer(value))) {
                break;
            }
            if (value == INT64_MAX) {
                break;
            }
        }
        return;
    }
    if (iterable.type == ValueType::List) {
        const ValueList snapshot = *std::get<std::shared_ptr<ValueList>>(iterable.data);
        for (const auto& value : snapshot) {
            checkInterrupted(stmt.location);
            if (!executeIteration(value)) {
                break;
            }
        }
        return;
    }
    throw SnakeError(ErrorKind::Type, stmt.iterable->location,
                     "A for loop expects a list or inclusive range, got " + iterable.typeName() + ".");
}

void Interpreter::executeTryCatch(const TryCatchStmt& stmt) {
    try {
        executeBlockInNewScope(stmt.tryBody);
    } catch (const SnakeError& error) {
        if (!isCatchableError(error.kind())) {
            throw;
        }
        ScopeGuard handlerScope(environment_);
        const auto& location = error.location();
        environment_.define(
            stmt.catchName,
            Value::error(error.what(), error.category(), location.file,
                         static_cast<std::int64_t>(location.line), static_cast<std::int64_t>(location.column)),
            stmt.catchLocation, true);
        executeBlock(stmt.catchBody);
    }
}

void Interpreter::executeFunctionDeclaration(const FunctionStmt& stmt) {
    if (functions_.contains(stmt.name)) {
        throw SnakeError(ErrorKind::Name, stmt.location, "Function '" + stmt.name + "' is already defined.");
    }
    functions_[stmt.name] = &stmt;
}

void Interpreter::checkInterrupted(const SourceLocation& location) {
    if (interrupted()) {
        const auto invokeSignals = [&](const std::string& name) {
            const auto found = signalHandlers_.find(name);
            if (found == signalHandlers_.end()) return;
            for (const auto& handler : found->second) (void)callFunctionValue(handler, {}, location);
        };
        invokeSignals("SIGINT");
        invokeSignals("CTRL_C");
        runShutdownHandlers(location);
        throw SnakeError(ErrorKind::Runtime, location, "Execution was interrupted.");
    }
}

Value Interpreter::evaluateUnary(const UnaryExpr& expr) {
    const Value right = evaluate(*expr.right);
    switch (expr.op) {
    case UnaryOp::Negate:
        if (right.type == ValueType::Int) {
            return Value::integer(-std::get<std::int64_t>(right.data));
        }
        if (right.type == ValueType::Float) {
            return Value::floating(-std::get<double>(right.data));
        }
        throw SnakeError(ErrorKind::Type, expr.location, "Unary '-' expects int or float, got " + right.typeName() + ".");
    case UnaryOp::Not:
        return Value::boolean(!right.isTruthy());
    }
    throw SnakeError(ErrorKind::Internal, expr.location, "Unknown unary operator.");
}

Value Interpreter::evaluateBinary(const BinaryExpr& expr) {
    if (expr.op == BinaryOp::And) {
        const Value left = evaluate(*expr.left);
        return left.isTruthy() ? Value::boolean(evaluate(*expr.right).isTruthy()) : Value::boolean(false);
    }
    if (expr.op == BinaryOp::Or) {
        const Value left = evaluate(*expr.left);
        return left.isTruthy() ? Value::boolean(true) : Value::boolean(evaluate(*expr.right).isTruthy());
    }

    const Value left = evaluate(*expr.left);
    const Value right = evaluate(*expr.right);
    return applyBinary(expr.op, left, right, expr.location);
}

Value Interpreter::applyBinary(BinaryOp op, const Value& left, const Value& right,
                               const SourceLocation& location) const {
    switch (op) {
    case BinaryOp::Add:
    case BinaryOp::Subtract:
    case BinaryOp::Multiply: {
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, location, "Arithmetic expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        if (left.type == ValueType::Float || right.type == ValueType::Float) {
            const double l = numericAsDouble(left);
            const double r = numericAsDouble(right);
            if (op == BinaryOp::Add) return Value::floating(l + r);
            if (op == BinaryOp::Subtract) return Value::floating(l - r);
            return Value::floating(l * r);
        }
        const auto l = std::get<std::int64_t>(left.data);
        const auto r = std::get<std::int64_t>(right.data);
        if (op == BinaryOp::Add) return Value::integer(l + r);
        if (op == BinaryOp::Subtract) return Value::integer(l - r);
        return Value::integer(l * r);
    }
    case BinaryOp::Divide: {
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, location, "Division expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        const double denominator = numericAsDouble(right);
        if (denominator == 0.0) {
            throw SnakeError(ErrorKind::Runtime, location, "Division by zero.");
        }
        return Value::floating(numericAsDouble(left) / denominator);
    }
    case BinaryOp::Modulo: {
        if (left.type != ValueType::Int || right.type != ValueType::Int) {
            throw SnakeError(ErrorKind::Type, location, "'%' expects int values.");
        }
        const auto denominator = std::get<std::int64_t>(right.data);
        if (denominator == 0) {
            throw SnakeError(ErrorKind::Runtime, location, "Modulo by zero.");
        }
        return Value::integer(std::get<std::int64_t>(left.data) % denominator);
    }
    case BinaryOp::Equal:
        return Value::boolean(valuesEqual(left, right));
    case BinaryOp::NotEqual:
        return Value::boolean(!valuesEqual(left, right));
    case BinaryOp::Less:
    case BinaryOp::LessEqual:
    case BinaryOp::Greater:
    case BinaryOp::GreaterEqual: {
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, location, "Comparison expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        const double l = numericAsDouble(left);
        const double r = numericAsDouble(right);
        if (op == BinaryOp::Less) return Value::boolean(l < r);
        if (op == BinaryOp::LessEqual) return Value::boolean(l <= r);
        if (op == BinaryOp::Greater) return Value::boolean(l > r);
        return Value::boolean(l >= r);
    }
    case BinaryOp::Concat:
        return Value::string(left.display() + right.display());
    case BinaryOp::Through:
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, location, "'t' ranges expect numeric values.");
        }
        return Value::numericRange(numericAsDouble(left), numericAsDouble(right),
                                   left.type == ValueType::Int && right.type == ValueType::Int);
    case BinaryOp::And:
    case BinaryOp::Or:
        break;
    }
    throw SnakeError(ErrorKind::Internal, location, "Unknown binary operator.");
}

Value Interpreter::evaluateCall(const CallExpr& expr) {
    if (const auto* member = dynamic_cast<const MemberExpr*>(expr.callee.get())) {
        const std::string candidate = callablePath(*expr.callee);
        const auto* namespaceName = dynamic_cast<const NameExpr*>(member->object.get());
        const bool namespaceCall = namespaceName && isNamespaceName(namespaceName->name);
        if (!builtins_.has(candidate) && !namespaceCall) {
            Value receiver = evaluate(*member->object);
            if (receiver.type == ValueType::Dict) {
                return evaluateDictionaryCall(*member, expr, std::move(receiver));
            }
            if (receiver.type == ValueType::Native) {
                return evaluateNativeCall(*member, expr, std::move(receiver));
            }
        }
    }
    const std::string path = callablePath(*expr.callee);
    if (path.starts_with("task.")) return evaluateTaskCall(path, expr);
    if (path == "args.get") return evaluateProcessLookup(expr, false);
    if (path == "env.get") return evaluateProcessLookup(expr, true);
    if (path == "config.load") return evaluateConfigLoad(expr);
    if (path == "runtime.on_shutdown" || path == "runtime.shutdown" ||
        path == "process.on_signal" || path == "health.set_check" ||
        path == "health.status") {
        return evaluateOperationsCall(path, expr);
    }
    if (path == "events.on" || path == "events.emit" || path == "scheduler.every" ||
        path == "scheduler.cron" || path == "scheduler.cancel" || path == "scheduler.clear") {
        return evaluateAutomationCall(path, expr);
    }
    if (path == "args.count") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "args.count expected 0 arguments.");
        return Value::integer(static_cast<std::int64_t>(scriptArguments_.size()));
    }
    if (path == "env.has") {
        if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "env.has expected 1 argument.");
        const Value nameValue = evaluate(*expr.args[0]);
        ensureType(ValueType::Str, nameValue, expr.args[0]->location, "env.has name");
        return Value::boolean(std::getenv(std::get<std::string>(nameValue.data).c_str()) != nullptr);
    }
    if (path == "console.input") {
        return evaluateConsoleInput(expr);
    }
    if (path == "combine") {
        return evaluateCombine(expr);
    }
    if (path == "lf") {
        return evaluateLookingFor(expr);
    }
    if (isConstructorName(path)) {
        std::vector<Value> args;
        args.reserve(expr.args.size());
        for (const auto& arg : expr.args) {
            args.push_back(evaluate(*arg));
        }
        return constructValue(path, args, expr.location);
    }
    if (functions_.contains(path)) {
        std::vector<Value> args;
        args.reserve(expr.args.size());
        for (const auto& arg : expr.args) {
            args.push_back(evaluate(*arg));
        }
        return callUserFunction(path, args, expr.location);
    }
    if (builtins_.has(path)) {
        std::vector<Value> args;
        args.reserve(expr.args.size());
        for (const auto& arg : expr.args) {
            if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(arg.get())) {
                if ((path == "audio.play" || path == "audio.play_music") && named->name == "loop") {
                    args.push_back(evaluate(*named->value));
                    continue;
                }
                throw SnakeError(ErrorKind::Syntax, named->location,
                                 "Built-in '" + path + "' has no named argument '" + named->name + "'.");
            }
            args.push_back(evaluate(*arg));
        }
        return builtins_.call(path, *this, args, expr.location);
    }

    std::string misspelled = path;
    const auto dot = path.find('.');
    if (dot != std::string::npos) {
        misspelled = path.substr(0, dot);
    }
    std::string suggestion = closestName(misspelled, knownNames());
    std::string message = "Unknown function '" + path + "'.";
    if (!suggestion.empty()) {
        message += "\n\nDid you mean '" + suggestion + "'?";
    }
    throw SnakeError(ErrorKind::Name, expr.location, message);
}

Value Interpreter::evaluateProcessLookup(const CallExpr& expr, bool environmentVariable) {
    const std::string function = environmentVariable ? "env.get" : "args.get";
    if (expr.args.empty() || expr.args.size() > 2) {
        throw SnakeError(ErrorKind::Runtime, expr.location, function + " expected a key and optional fallback= value.");
    }
    const NamedArgumentExpr* fallback = nullptr;
    if (expr.args.size() == 2) {
        fallback = dynamic_cast<const NamedArgumentExpr*>(expr.args[1].get());
        if (!fallback || fallback->name != "fallback") {
            throw SnakeError(ErrorKind::Syntax, expr.args[1]->location,
                             function + " accepts its second argument as fallback=.");
        }
    }

    std::optional<std::string> result;
    if (environmentVariable) {
        const Value nameValue = evaluate(*expr.args[0]);
        ensureType(ValueType::Str, nameValue, expr.args[0]->location, "env.get name");
        if (const char* value = std::getenv(std::get<std::string>(nameValue.data).c_str())) {
            result = value;
        }
    } else {
        const Value indexValue = evaluate(*expr.args[0]);
        ensureType(ValueType::Int, indexValue, expr.args[0]->location, "args.get index");
        const auto index = std::get<std::int64_t>(indexValue.data);
        if (index < 0) {
            throw SnakeError(ErrorKind::Runtime, expr.args[0]->location,
                             "args.get index cannot be negative.");
        }
        if (static_cast<std::size_t>(index) < scriptArguments_.size()) {
            result = scriptArguments_[static_cast<std::size_t>(index)];
        }
    }
    if (result) return Value::string(std::move(*result));
    if (fallback) return evaluate(*fallback->value);
    return Value::none();
}

Value Interpreter::evaluateConfigLoad(const CallExpr& expr) {
    if (expr.args.empty() || expr.args.size() > 2) {
        throw SnakeError(ErrorKind::Runtime, expr.location,
                         "config.load expected a path and optional fallback= value.");
    }
    const Value pathValue = evaluate(*expr.args[0]);
    ensureType(ValueType::Str, pathValue, expr.args[0]->location, "config.load path");
    const auto path = resolveDataPath(std::get<std::string>(pathValue.data), expr.location);
    std::optional<Value> fallback;
    if (expr.args.size() == 2) {
        const auto* named = dynamic_cast<const NamedArgumentExpr*>(expr.args[1].get());
        if (!named || named->name != "fallback") {
            throw SnakeError(ErrorKind::Syntax, expr.args[1]->location,
                             "config.load accepts its second argument as fallback=.");
        }
        if (!std::filesystem::exists(path)) fallback = evaluate(*named->value);
    }
    return operations::loadConfig(path, std::move(fallback), expr.location);
}

Value Interpreter::evaluateOperationsCall(const std::string& path, const CallExpr& expr) {
    if (path == "runtime.shutdown" || path == "health.status") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 0 arguments.");
        if (path == "runtime.shutdown") {
            shutdownRequested_ = true;
            runShutdownHandlers(expr.location);
            for (auto& [id, task] : tasks_) {
                (void)id;
                task.cancelled = true;
                task.done = true;
            }
            return Value::none();
        }
        Value result = Value::dictionary();
        auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(result.data);
        for (const auto& [name, function] : healthChecks_) {
            const Value healthy = callFunctionValue(function, {}, expr.location);
            if (healthy.type != ValueType::Bool) {
                throw SnakeError(ErrorKind::Type, expr.location,
                                 "Health check '" + name + "' returned " + healthy.typeName() + ", expected bool.");
            }
            dictionary->entries.emplace_back(name, healthy);
        }
        return result;
    }

    if (path == "runtime.on_shutdown") {
        if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "runtime.on_shutdown expected 1 argument.");
        const Value function = evaluate(*expr.args[0]);
        ensureType(ValueType::Function, function, expr.args[0]->location, "runtime.on_shutdown");
        shutdownHandlers_.push_back(function);
        return Value::none();
    }
    if (path == "process.on_signal") {
        if (expr.args.size() != 2) throw SnakeError(ErrorKind::Runtime, expr.location, "process.on_signal expected 2 arguments.");
        const Value name = evaluate(*expr.args[0]);
        const Value function = evaluate(*expr.args[1]);
        ensureType(ValueType::Str, name, expr.args[0]->location, "process.on_signal name");
        ensureType(ValueType::Function, function, expr.args[1]->location, "process.on_signal callback");
        signalHandlers_[std::get<std::string>(name.data)].push_back(function);
        return Value::none();
    }
    if (path == "health.set_check") {
        if (expr.args.size() != 2) throw SnakeError(ErrorKind::Runtime, expr.location, "health.set_check expected 2 arguments.");
        const Value name = evaluate(*expr.args[0]);
        const Value function = evaluate(*expr.args[1]);
        ensureType(ValueType::Str, name, expr.args[0]->location, "health.set_check name");
        ensureType(ValueType::Function, function, expr.args[1]->location, "health.set_check callback");
        healthChecks_[std::get<std::string>(name.data)] = function;
        return Value::none();
    }
    throw SnakeError(ErrorKind::Name, expr.location, "Unknown operations function '" + path + "'.");
}

Value Interpreter::evaluateAutomationCall(const std::string& path, const CallExpr& expr) {
    if (path == "events.on") {
        if (expr.args.size() != 2) throw SnakeError(ErrorKind::Runtime, expr.location, "events.on expected name and callback.");
        const Value name = evaluate(*expr.args[0]);
        const Value function = evaluate(*expr.args[1]);
        ensureType(ValueType::Str, name, expr.args[0]->location, "events.on name");
        ensureType(ValueType::Function, function, expr.args[1]->location, "events.on callback");
        eventHandlers_[std::get<std::string>(name.data)].push_back(function);
        return Value::none();
    }
    if (path == "events.emit") {
        if (expr.args.size() != 2) throw SnakeError(ErrorKind::Runtime, expr.location, "events.emit expected name and payload.");
        const Value name = evaluate(*expr.args[0]);
        const Value payload = evaluate(*expr.args[1]);
        ensureType(ValueType::Str, name, expr.args[0]->location, "events.emit name");
        const auto found = eventHandlers_.find(std::get<std::string>(name.data));
        if (found == eventHandlers_.end()) return Value::integer(0);
        const auto handlers = found->second;
        for (const auto& handler : handlers) (void)callFunctionValue(handler, {payload}, expr.location);
        return Value::integer(static_cast<std::int64_t>(handlers.size()));
    }
    if (path == "scheduler.cancel") {
        if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "scheduler.cancel expected one job handle.");
        const Value handle = evaluate(*expr.args[0]);
        ensureType(ValueType::Int, handle, expr.args[0]->location, "scheduler.cancel handle");
        const auto id = std::get<std::int64_t>(handle.data);
        const auto before = scheduledJobs_.size();
        std::erase_if(scheduledJobs_, [&](const ScheduledJob& job) { return job.id == id; });
        return Value::boolean(before != scheduledJobs_.size());
    }
    if (path == "scheduler.clear") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "scheduler.clear expected no arguments.");
        scheduledJobs_.clear();
        return Value::none();
    }
    if (expr.args.size() != 2) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected schedule and callback.");
    const Value schedule = evaluate(*expr.args[0]);
    const Value function = evaluate(*expr.args[1]);
    ensureType(ValueType::Function, function, expr.args[1]->location, path + " callback");
    ScheduledJob job;
    job.id = nextScheduledJobId_++;
    job.function = function;
    if (path == "scheduler.every") {
        if (!schedule.isNumeric()) throw SnakeError(ErrorKind::Type, expr.args[0]->location, "scheduler.every interval expected int or float.");
        job.intervalSeconds = numericAsDouble(schedule);
        if (job.intervalSeconds <= 0.0 || job.intervalSeconds > 31536000.0) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location, "scheduler.every interval must be greater than 0 and no more than one year.");
        }
        job.next = std::chrono::steady_clock::now() +
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(job.intervalSeconds));
    } else {
        ensureType(ValueType::Str, schedule, expr.args[0]->location, "scheduler.cron expression");
        job.cron = true;
        job.schedule = automation::parseCron(std::get<std::string>(schedule.data), expr.args[0]->location);
    }
    scheduledJobs_.push_back(job);
    return Value::integer(job.id);
}

bool Interpreter::pumpScheduledJobs(const SourceLocation& location) {
    if (scheduledJobs_.empty()) return false;
    const auto steadyNow = std::chrono::steady_clock::now();
    const auto systemNow = std::chrono::system_clock::now();
    const auto minute = automation::cronMinute(systemNow);
    std::vector<Value> due;
    for (auto& job : scheduledJobs_) {
        if (job.cron) {
            if (job.lastCronMinute != minute && automation::cronMatches(job.schedule, systemNow)) {
                job.lastCronMinute = minute;
                due.push_back(job.function);
            }
        } else if (steadyNow >= job.next) {
            job.next = steadyNow + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(job.intervalSeconds));
            due.push_back(job.function);
        }
    }
    const bool previousTask = executingTask_;
    const auto previousTaskId = currentTaskId_;
    executingTask_ = true;
    currentTaskId_ = 0;
    try {
        for (const auto& function : due) (void)callFunctionValue(function, {}, location);
    } catch (...) {
        executingTask_ = previousTask;
        currentTaskId_ = previousTaskId;
        throw;
    }
    executingTask_ = previousTask;
    currentTaskId_ = previousTaskId;
    return true;
}

Value Interpreter::evaluateTaskCall(const std::string& path, const CallExpr& expr) {
    const auto integerArgument = [&](const std::string& context) {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, context + " expected 1 argument.");
        }
        Value value = evaluate(*expr.args[0]);
        ensureType(ValueType::Int, value, expr.args[0]->location, context + " handle");
        return std::get<std::int64_t>(value.data);
    };
    if (path == "task.start" || path == "task.supervise") {
        const std::size_t expected = path == "task.start" ? 1 : 3;
        if (expr.args.size() != expected) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             path + " expected " + std::to_string(expected) + " arguments.");
        }
        Value functionValue = evaluate(*expr.args[0]);
        ensureType(ValueType::Function, functionValue, expr.args[0]->location, path);
        const std::string name = std::get<FunctionValue>(functionValue.data).name;
        const auto found = functions_.find(name);
        if (found == functions_.end()) {
            throw SnakeError(ErrorKind::Name, expr.args[0]->location, "Unknown task function '" + name + "'.");
        }
        if (!found->second->params.empty() || (found->second->returnType != "void" && found->second->returnType != "none")) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "Task functions accept no parameters and return void.");
        }
        CooperativeTask task;
        task.id = nextTaskId_++;
        task.function = found->second;
        task.wake = std::chrono::steady_clock::now();
        task.environment = environment_;
        task.initialEnvironment = environment_;
        if (path == "task.supervise") {
            const Value restarts = evaluate(*expr.args[1]);
            const Value backoff = evaluate(*expr.args[2]);
            ensureType(ValueType::Int, restarts, expr.args[1]->location,
                       "task.supervise max_restarts");
            if (!backoff.isNumeric()) {
                throw SnakeError(ErrorKind::Type, expr.args[2]->location,
                                 "task.supervise backoff_seconds expected int or float.");
            }
            task.maxRestarts = static_cast<int>(std::get<std::int64_t>(restarts.data));
            task.backoffSeconds = numericAsDouble(backoff);
            if (task.maxRestarts < 0 || task.maxRestarts > 1000 ||
                task.backoffSeconds < 0.0 || task.backoffSeconds > 86400.0) {
                throw SnakeError(ErrorKind::Runtime, expr.location,
                                 "task.supervise expects 0..1000 restarts and 0..86400 seconds of backoff.");
            }
        }
        const auto id = task.id;
        tasks_.emplace(id, std::move(task));
        return Value::integer(id);
    }
    if (path == "task.cancel") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.cancel expected 1 argument.");
        }
        Value target = evaluate(*expr.args[0]);
        if (target.type == ValueType::Native) {
            async::cancel(target, expr.args[0]->location);
            return Value::none();
        }
        ensureType(ValueType::Int, target, expr.args[0]->location, "task.cancel handle");
        const auto id = std::get<std::int64_t>(target.data);
        const auto found = tasks_.find(id);
        if (found == tasks_.end()) throw SnakeError(ErrorKind::Runtime, expr.location, "Unknown task handle.");
        std::swap(environment_, found->second.environment);
        try {
            for (const auto& handler : found->second.cancelHandlers) {
                (void)callUserFunction(handler, {}, expr.location);
            }
        } catch (...) {
            std::swap(environment_, found->second.environment);
            throw;
        }
        std::swap(environment_, found->second.environment);
        found->second.cancelled = true;
        found->second.done = true;
        return Value::none();
    }
    if (path == "task.await" || path == "task.await_http") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 1 argument.");
        }
        if (!executingTask_) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             path + " can only be used inside a task.");
        }
        const Value awaitable = evaluate(*expr.args[0]);
        if (awaitable.type == ValueType::Native) {
            const auto pending = async::requireAwaitable(awaitable, expr.args[0]->location, path);
            while (!pending->isDone()) {
                (void)pollTasks(expr.location, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            const Value result = pending->await(expr.args[0]->location);
            return path == "task.await_http" ? Value::none() : result;
        }
        if (awaitable.type == ValueType::Int) {
            const auto handle = std::get<std::int64_t>(awaitable.data);
            while (!network::httpRequestDone(handle, expr.args[0]->location)) {
                (void)pollTasks(expr.location, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return path == "task.await_http" ? Value::none()
                                              : network::takeHttpResult(handle, expr.args[0]->location);
        }
        throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                         path + " expected an awaitable handle, got " + awaitable.typeName() + ".");
    }
    if (path == "task.await_all" || path == "task.await_any") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 1 argument.");
        }
        if (!executingTask_) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             path + " can only be used inside a task.");
        }
        const Value values = evaluate(*expr.args[0]);
        if (values.type != ValueType::List) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             path + " expected list, got " + values.typeName() + ".");
        }
        const auto list = std::get<std::shared_ptr<ValueList>>(values.data);
        if (path == "task.await_any" && list->empty()) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.await_any requires at least one awaitable.");
        }
        std::vector<std::shared_ptr<async::Awaitable>> pending;
        pending.reserve(list->size());
        for (const auto& value : *list) pending.push_back(async::requireAwaitable(value, expr.location, path));
        if (path == "task.await_any") {
            while (true) {
                for (const auto& item : pending) if (item->isDone()) return item->await(expr.location);
                (void)pollTasks(expr.location, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        ValueList results;
        results.reserve(pending.size());
        for (const auto& item : pending) {
            while (!item->isDone()) {
                (void)pollTasks(expr.location, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            results.push_back(item->await(expr.location));
        }
        return Value::list(std::move(results));
    }
    if (path == "task.sleep") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.sleep expected 1 argument.");
        }
        if (!executingTask_) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "task.sleep can only be used inside a task; time.wait is the blocking top-level API.");
        }
        const Value duration = evaluate(*expr.args[0]);
        if (!duration.isNumeric()) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "task.sleep seconds expected int or float.");
        }
        const double seconds = numericAsDouble(duration);
        if (seconds < 0.0 || seconds > 86400.0) {
            throw SnakeError(ErrorKind::Runtime, expr.args[0]->location,
                             "task.sleep seconds must be from 0 through 86400.");
        }
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(seconds));
        do {
            (void)pollTasks(expr.location, false);
            const auto remaining = deadline - std::chrono::steady_clock::now();
            if (remaining <= std::chrono::steady_clock::duration::zero()) break;
            std::this_thread::sleep_for(std::min(remaining,
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::milliseconds(10))));
        } while (true);
        return Value::none();
    }
    if (path == "task.on_cancel") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.on_cancel expected 1 function argument.");
        }
        if (!executingTask_ || currentTaskId_ == 0) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "task.on_cancel can only be registered inside a running task.");
        }
        const Value function = evaluate(*expr.args[0]);
        ensureType(ValueType::Function, function, expr.args[0]->location, "task.on_cancel");
        const std::string name = std::get<FunctionValue>(function.data).name;
        const auto found = functions_.find(name);
        if (found == functions_.end() || !found->second->params.empty()) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "task.on_cancel handler must be a zero-argument function.");
        }
        tasks_.at(currentTaskId_).cancelHandlers.push_back(name);
        return Value::none();
    }
    if (path == "task.is_done") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.is_done expected 1 argument.");
        }
        const Value target = evaluate(*expr.args[0]);
        if (target.type == ValueType::Native) {
            return Value::boolean(async::requireAwaitable(target, expr.args[0]->location,
                                                          "task.is_done")->isDone());
        }
        ensureType(ValueType::Int, target, expr.args[0]->location, "task.is_done handle");
        const auto id = std::get<std::int64_t>(target.data);
        const auto found = tasks_.find(id);
        if (found == tasks_.end()) throw SnakeError(ErrorKind::Runtime, expr.location, "Unknown task handle.");
        return Value::boolean(found->second.done);
    }
    if (path == "task.poll" || path == "task.run") {
        if (!expr.args.empty()) {
            throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 0 arguments.");
        }
        const bool active = pollTasks(expr.location, path == "task.run");
        return path == "task.poll" ? Value::boolean(active) : Value::none();
    }
    if (path == "task.worker_count") {
        if (!expr.args.empty()) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "task.worker_count expected 0 arguments.");
        }
        return Value::integer(static_cast<std::int64_t>(async::workerCount()));
    }
    if (path == "task.timer") {
        if (expr.args.empty() || expr.args.size() > 2) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "task.timer expected seconds and an optional result value.");
        }
        const Value duration = evaluate(*expr.args[0]);
        if (!duration.isNumeric()) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "task.timer seconds expected int or float.");
        }
        const double seconds = numericAsDouble(duration);
        if (seconds < 0.0 || seconds > 86400.0) {
            throw SnakeError(ErrorKind::Runtime, expr.args[0]->location,
                             "task.timer seconds must be from 0 through 86400.");
        }
        const Value result = expr.args.size() == 2 ? evaluate(*expr.args[1]) : Value::none();
        return async::start([seconds, result] {
            std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
            return result;
        }, expr.location);
    }
    if (path == "task.wait" || path == "task.yield") {
        throw SnakeError(ErrorKind::Runtime, expr.location,
                         path + " must be a direct statement in a function started with task.start().");
    }
    throw SnakeError(ErrorKind::Name, expr.location, "Unknown task function '" + path + "'.");
}

bool Interpreter::pollTasks(const SourceLocation& location, bool drain) {
    do {
        websocket_runtime::pump(*this, location);
        discord_runtime::pump(*this, location);
        server_runtime::pump(*this, location);
        const bool schedulerActive = pumpScheduledJobs(location);
        bool anyActive = false;
        bool ranReady = false;
        auto nextWake = std::chrono::steady_clock::time_point::max();
        std::vector<std::int64_t> ids;
        ids.reserve(tasks_.size());
        for (const auto& [id, task] : tasks_) ids.push_back(id);
        std::sort(ids.begin(), ids.end());

        for (const auto id : ids) {
            if (std::find(activeTaskIds_.begin(), activeTaskIds_.end(), id) != activeTaskIds_.end()) continue;
            auto found = tasks_.find(id);
            if (found == tasks_.end()) continue;
            CooperativeTask& task = found->second;
            if (task.done || task.cancelled) continue;
            anyActive = true;
            const auto now = std::chrono::steady_clock::now();
            if (task.wake > now) {
                nextWake = std::min(nextWake, task.wake);
                continue;
            }
            ranReady = true;
            std::swap(environment_, task.environment);
            const bool previousExecutingTask = executingTask_;
            const auto previousTaskId = currentTaskId_;
            executingTask_ = true;
            currentTaskId_ = id;
            activeTaskIds_.push_back(id);
            try {
                while (task.statement < task.function->body.statements.size()) {
                    const Stmt& statement = *task.function->body.statements[task.statement];
                    const auto* expressionStatement = dynamic_cast<const ExprStmt*>(&statement);
                    const auto* call = expressionStatement
                        ? dynamic_cast<const CallExpr*>(expressionStatement->expr.get()) : nullptr;
                    const std::string directPath = call ? pathFromExpr(*call->callee) : std::string{};
                    if (directPath == "task.wait" || directPath == "task.sleep") {
                        if (call->args.size() != 1) {
                            throw SnakeError(ErrorKind::Runtime, call->location, directPath + " expected 1 argument.");
                        }
                        const Value duration = evaluate(*call->args[0]);
                        if (!duration.isNumeric()) {
                            throw SnakeError(ErrorKind::Type, call->args[0]->location,
                                             directPath + " seconds expected int or float.");
                        }
                        const double seconds = numericAsDouble(duration);
                        if (seconds < 0.0 || seconds > 86400.0) {
                            throw SnakeError(ErrorKind::Runtime, call->args[0]->location,
                                             directPath + " seconds must be from 0 through 86400.");
                        }
                        ++task.statement;
                        task.wake = std::chrono::steady_clock::now() +
                            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                std::chrono::duration<double>(seconds));
                        nextWake = std::min(nextWake, task.wake);
                        break;
                    }
                    if (directPath == "task.yield") {
                        if (!call->args.empty()) {
                            throw SnakeError(ErrorKind::Runtime, call->location, "task.yield expected 0 arguments.");
                        }
                        ++task.statement;
                        task.wake = std::chrono::steady_clock::now();
                        break;
                    }
                    try {
                        executeStmt(statement);
                        ++task.statement;
                    } catch (const ReturnSignal& returned) {
                        if (returned.value.type != ValueType::None) {
                            throw SnakeError(ErrorKind::Type, returned.location,
                                             "Task functions cannot return a value.");
                        }
                        task.statement = task.function->body.statements.size();
                    }
                }
                if (task.statement >= task.function->body.statements.size()) task.done = true;
            } catch (...) {
                if (task.restartCount < task.maxRestarts) {
                    ++task.restartCount;
                    task.statement = 0;
                    const double multiplier = std::pow(2.0, static_cast<double>(task.restartCount - 1));
                    task.wake = std::chrono::steady_clock::now() +
                        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                            std::chrono::duration<double>(task.backoffSeconds * multiplier));
                    Environment globalEnvironment = task.environment;
                    task.environment = task.initialEnvironment;
                    environment_ = std::move(globalEnvironment);
                    activeTaskIds_.pop_back();
                    executingTask_ = previousExecutingTask;
                    currentTaskId_ = previousTaskId;
                    continue;
                }
                task.done = true;
                std::swap(environment_, task.environment);
                activeTaskIds_.pop_back();
                executingTask_ = previousExecutingTask;
                currentTaskId_ = previousTaskId;
                throw;
            }
            std::swap(environment_, task.environment);
            activeTaskIds_.pop_back();
            executingTask_ = previousExecutingTask;
            currentTaskId_ = previousTaskId;
        }

        bool remaining = false;
        for (const auto& [id, task] : tasks_) {
            if (std::find(activeTaskIds_.begin(), activeTaskIds_.end(), id) != activeTaskIds_.end()) continue;
            if (!task.done && !task.cancelled) {
                remaining = true;
                nextWake = std::min(nextWake, task.wake);
            }
        }
        if (server_runtime::hasActiveServers() || discord_runtime::hasActiveClients()) {
            remaining = true;
            nextWake = std::min(nextWake, std::chrono::steady_clock::now() + std::chrono::milliseconds(2));
        }
        if (schedulerActive) {
            remaining = true;
            nextWake = std::min(nextWake, std::chrono::steady_clock::now() + std::chrono::milliseconds(10));
        }
        if (!drain || !remaining) return remaining;
        if (!ranReady && nextWake != std::chrono::steady_clock::time_point::max()) {
            std::this_thread::sleep_until(nextWake);
        }
        (void)anyActive;
    } while (true);
}

Value Interpreter::evaluateNativeCall(const MemberExpr& member, const CallExpr& expr,
                                      Value receiver) {
    const auto resource = std::get<std::shared_ptr<NativeResource>>(receiver.data);
    if (!resource) {
        throw SnakeError(ErrorKind::Runtime, member.location,
                         "This native resource has already been closed.");
    }
    std::vector<Value> args;
    NamedValues named;
    for (const auto& argument : expr.args) {
        if (const auto* namedArgument = dynamic_cast<const NamedArgumentExpr*>(argument.get())) {
            if (!named.emplace(namedArgument->name, evaluate(*namedArgument->value)).second) {
                throw SnakeError(ErrorKind::Syntax, namedArgument->location,
                                 "Named argument '" + namedArgument->name + "' was provided more than once.");
            }
        } else {
            args.push_back(evaluate(*argument));
        }
    }
    return resource->invoke(*this, member.member, args, named, expr.location);
}

Value Interpreter::evaluateDictionaryCall(const MemberExpr& member, const CallExpr& expr, Value receiver) {
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(receiver.data);
    std::vector<Value> args;
    std::optional<Value> fallback;
    args.reserve(expr.args.size());
    for (const auto& arg : expr.args) {
        if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(arg.get())) {
            if (member.member != "get" || named->name != "fallback" || fallback) {
                throw SnakeError(ErrorKind::Syntax, named->location,
                                 "dict.get accepts only one fallback= named argument.");
            }
            fallback = evaluate(*named->value);
            continue;
        }
        args.push_back(evaluate(*arg));
    }

    const auto keyAt = [&]() {
        if (args[0].type != ValueType::Str) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "Dictionary keys must be str, got " + args[0].typeName() + ".");
        }
        return std::get<std::string>(args[0].data);
    };
    const auto findKey = [&](const std::string& key) {
        return std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                            [&](const auto& entry) { return entry.first == key; });
    };
    const auto requireCount = [&](std::size_t count) {
        if (args.size() != count) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "dict." + member.member + " expected " + std::to_string(count) + " argument(s).");
        }
    };

    if (member.member == "set") {
        requireCount(2);
        const std::string key = keyAt();
        if (args[1].type == ValueType::Tuple) {
            throw SnakeError(ErrorKind::Type, expr.args[1]->location,
                             "A tuple cannot be stored in a dictionary.");
        }
        if (valueReferencesDictionary(args[1], dictionary.get())) {
            throw SnakeError(ErrorKind::Runtime, expr.args[1]->location,
                             "This dictionary assignment would create a cyclic value graph.");
        }
        const auto found = findKey(key);
        if (found == dictionary->entries.end()) {
            dictionary->entries.emplace_back(key, args[1]);
        } else {
            found->second = args[1];
        }
        return Value::none();
    }
    if (member.member == "get") {
        requireCount(1);
        const std::string key = keyAt();
        const auto found = findKey(key);
        if (found == dictionary->entries.end()) {
            if (fallback) return *fallback;
            throw SnakeError(ErrorKind::Name, expr.location,
                             "Dictionary has no key '" + key + "'. Use contains() or fallback= before get().");
        }
        return found->second;
    }
    if (member.member == "contains") {
        requireCount(1);
        return Value::boolean(findKey(keyAt()) != dictionary->entries.end());
    }
    if (member.member == "remove") {
        requireCount(1);
        const auto found = findKey(keyAt());
        if (found == dictionary->entries.end()) return Value::boolean(false);
        dictionary->entries.erase(found);
        return Value::boolean(true);
    }
    if (member.member == "keys") {
        requireCount(0);
        ValueList result;
        result.reserve(dictionary->entries.size());
        for (const auto& [key, value] : dictionary->entries) {
            (void)value;
            result.push_back(Value::string(key));
        }
        return Value::list(std::move(result));
    }
    if (member.member == "values") {
        requireCount(0);
        ValueList result;
        result.reserve(dictionary->entries.size());
        for (const auto& [key, value] : dictionary->entries) {
            (void)key;
            result.push_back(value);
        }
        return Value::list(std::move(result));
    }
    throw SnakeError(ErrorKind::Name, member.location,
                     "Dictionary has no method '" + member.member + "'.");
}

Value Interpreter::evaluateConsoleInput(const CallExpr& expr) {
    if (expr.args.size() != 2) {
        throw SnakeError(ErrorKind::Runtime, expr.location, "console.input expected 2 arguments.");
    }
    const Value promptValue = evaluate(*expr.args[0]);
    ensureType(ValueType::Str, promptValue, expr.args[0]->location, "console.input prompt");
    const std::string prompt = std::get<std::string>(promptValue.data);

    const auto* lfCall = dynamic_cast<const CallExpr*>(expr.args[1].get());
    if (!lfCall || pathFromExpr(*lfCall->callee) != "lf") {
        throw SnakeError(ErrorKind::Type, expr.args[1]->location,
                         "console.input second argument must be lf(type, ...).");
    }
    const LookingForSpec spec = parseLookingForSpec(*lfCall);

    while (true) {
        output_ << prompt;
        if (prompt.empty() || (!prompt.ends_with(' ') && !prompt.ends_with(':'))) {
            output_ << ": ";
        } else if (prompt.ends_with(':')) {
            output_ << ' ';
        }
        output_ << std::flush;

        std::string line;
        if (!std::getline(input_, line)) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "Input ended before a value was entered.");
        }

        std::optional<Value> converted = convertInputText(line, spec.target);
        std::string rejection = expectedInputMessage(spec);
        bool valid = converted.has_value();

        if (valid && spec.range) {
            const double value = numericAsDouble(*converted);
            valid = value >= spec.range->start && value <= spec.range->end;
        }
        if (valid && !spec.validator.empty()) {
            const Value accepted = callUserFunction(spec.validator, {*converted}, expr.location);
            if (accepted.type != ValueType::Bool) {
                throw SnakeError(ErrorKind::Type, expr.location,
                                 "Validator '" + spec.validator + "' returned " + accepted.typeName() +
                                     " at runtime; expected bool.");
            }
            valid = std::get<bool>(accepted.data);
            if (!valid && !spec.range) {
                rejection = "Value did not pass validator '" + spec.validator + "'.";
            }
        }

        if (valid) {
            return *converted;
        }
        if (spec.fallback) {
            Value fallback = evaluate(*spec.fallback);
            if (fallback.type != spec.target) {
                throw SnakeError(ErrorKind::Type, spec.fallback->location,
                                 "lf fallback expected " + typeName(spec.target) + ", got " +
                                     fallback.typeName() + ".");
            }
            return fallback;
        }
        output_ << rejection << "\n";
    }
}

LookingForSpec Interpreter::parseLookingForSpec(const CallExpr& expr) {
    if (expr.args.empty() || expr.args.size() > 4) {
        throw SnakeError(ErrorKind::Runtime, expr.location,
                         "lf expected a type and up to three validation arguments.");
    }
    const auto* typeNameExpr = dynamic_cast<const NameExpr*>(expr.args[0].get());
    if (!typeNameExpr) {
        throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                         "lf first argument must be str, int, float, or bool.");
    }
    LookingForSpec spec;
    spec.target = typeFromName(typeNameExpr->name);
    spec.location = expr.location;
    if (spec.target != ValueType::Str && spec.target != ValueType::Int &&
        spec.target != ValueType::Float && spec.target != ValueType::Bool) {
        throw SnakeError(ErrorKind::Type, typeNameExpr->location,
                         "lf supports str, int, float, and bool.");
    }

    bool sawNamed = false;
    for (std::size_t i = 1; i < expr.args.size(); ++i) {
        if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(expr.args[i].get())) {
            sawNamed = true;
            if (named->name != "fallback" || spec.fallback) {
                throw SnakeError(ErrorKind::Syntax, named->location,
                                 named->name == "fallback" ? "lf fallback was provided more than once."
                                                            : "lf only supports the named argument fallback=." );
            }
            spec.fallback = named->value.get();
            continue;
        }
        if (sawNamed) {
            throw SnakeError(ErrorKind::Syntax, expr.args[i]->location,
                             "Positional lf validation arguments must appear before fallback=.");
        }
        if (const auto* validator = dynamic_cast<const NameExpr*>(expr.args[i].get());
            validator && functions_.contains(validator->name)) {
            if (!spec.validator.empty()) {
                throw SnakeError(ErrorKind::Syntax, validator->location,
                                 "lf validator was provided more than once.");
            }
            spec.validator = validator->name;
            continue;
        }

        const Value rangeValue = evaluate(*expr.args[i]);
        if (rangeValue.type != ValueType::Range || spec.range) {
            throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                             "lf validation expects one range and one validator at most.");
        }
        const RangeValue range = std::get<RangeValue>(rangeValue.data);
        if ((spec.target == ValueType::Int && !range.integer) ||
            (spec.target == ValueType::Float && range.integer) ||
            (spec.target != ValueType::Int && spec.target != ValueType::Float)) {
            throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                             "lf range is incompatible with " + typeName(spec.target) + ".");
        }
        if (range.start > range.end) {
            throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                             "lf range start must be at or below its end.");
        }
        spec.range = range;
    }
    return spec;
}

Value Interpreter::evaluateMember(const MemberExpr& expr) {
    const std::string path = pathFromExpr(expr);
    if (builtins_.hasConstant(path)) {
        return builtins_.getConstant(path, expr.location);
    }

    if (const auto* enumName = dynamic_cast<const NameExpr*>(expr.object.get())) {
        const auto enumeration = enums_.find(enumName->name);
        if (enumeration != enums_.end()) {
            const auto member = std::find(enumeration->second.begin(), enumeration->second.end(), expr.member);
            if (member == enumeration->second.end()) {
                const std::string suggestion = closestName(expr.member, enumeration->second);
                std::string message = "Enum '" + enumName->name + "' has no member '" + expr.member + "'.";
                if (!suggestion.empty()) {
                    message += "\n\nDid you mean '" + enumName->name + "." + suggestion + "'?";
                }
                throw SnakeError(ErrorKind::Name, expr.location, message);
            }
            return Value::enumeration(enumName->name, expr.member);
        }
    }

    Value objectValue = evaluate(*expr.object);
    if (objectValue.type == ValueType::Dict) {
        throw SnakeError(ErrorKind::Name, expr.location,
                         "Dictionary method '" + expr.member + "' must be called with parentheses.");
    }
    if (objectValue.type == ValueType::Error) {
        const auto& error = std::get<ErrorValue>(objectValue.data);
        if (expr.member == "message") return Value::string(error.message);
        if (expr.member == "category") return Value::string(error.category);
        if (expr.member == "file") return Value::string(error.file);
        if (expr.member == "line") return Value::integer(error.line);
        if (expr.member == "column") return Value::integer(error.column);
        const std::vector<std::string> fields = {"message", "category", "file", "line", "column"};
        const std::string suggestion = closestName(expr.member, fields);
        std::string message = "Error values have no property '" + expr.member + "'.";
        if (!suggestion.empty()) message += "\n\nDid you mean '" + suggestion + "'?";
        throw SnakeError(ErrorKind::Name, expr.location, message);
    }
    if (objectValue.type == ValueType::Native) {
        const auto resource = std::get<std::shared_ptr<NativeResource>>(objectValue.data);
        if (!resource) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "This native resource has already been closed.");
        }
        if (auto value = resource->property(expr.member, expr.location)) return *value;
        throw SnakeError(ErrorKind::Name, expr.location,
                         resource->kind() + " has no property '" + expr.member + "'.");
    }
    if (objectValue.type != ValueType::Object) {
        if (!path.empty() && isNamespaceName(path.substr(0, path.find('.')))) {
            throw SnakeError(ErrorKind::Name, expr.location,
                             "'" + path + "' is not a value. Did you mean to call it with parentheses?");
        }
        throw SnakeError(ErrorKind::Type, expr.object->location,
                         "Property access expects object, got " + objectValue.typeName() + ".");
    }

    const auto& object = *std::get<std::shared_ptr<ValueObject>>(objectValue.data);
    const auto found = object.find(expr.member);
    if (found != object.end()) {
        return found->second;
    }
    std::vector<std::string> properties;
    properties.reserve(object.size());
    for (const auto& [name, value] : object) {
        (void)value;
        properties.push_back(name);
    }
    const std::string suggestion = closestName(expr.member, properties);
    std::string message = "Object has no property '" + expr.member + "'.";
    if (!suggestion.empty()) {
        message += "\n\nDid you mean '" + suggestion + "'?";
    }
    throw SnakeError(ErrorKind::Name, expr.location, message);
}

Value Interpreter::constructValue(const std::string& typeNameText, const std::vector<Value>& args, const SourceLocation& location) {
    if (typeNameText != "list" && typeNameText != "tuple") {
        requireArityRange(args, 0, 1, location, typeNameText);
    }
    if (typeNameText == "bool") {
        if (args.empty()) return Value::boolean(false);
        if (args[0].type == ValueType::Bool) return args[0];
        if (args[0].type == ValueType::Int) return Value::boolean(std::get<std::int64_t>(args[0].data) != 0);
        if (args[0].type == ValueType::Str) {
            const auto& text = std::get<std::string>(args[0].data);
            if (text == "true") return Value::boolean(true);
            if (text == "false") return Value::boolean(false);
        }
        throw SnakeError(ErrorKind::Type, location, "bool() cannot create a bool from " + args[0].typeName() + ".");
    }
    if (typeNameText == "int") {
        if (args.empty()) return Value::integer(0);
        if (args[0].type == ValueType::Int) return args[0];
        if (args[0].type == ValueType::Float) return Value::integer(static_cast<std::int64_t>(std::get<double>(args[0].data)));
        if (args[0].type == ValueType::Bool) return Value::integer(std::get<bool>(args[0].data) ? 1 : 0);
        if (args[0].type == ValueType::Str) {
            try {
                std::size_t used = 0;
                long long value = std::stoll(std::get<std::string>(args[0].data), &used);
                if (used != std::get<std::string>(args[0].data).size()) throw std::invalid_argument("trailing");
                return Value::integer(value);
            } catch (const std::exception&) {
                throw SnakeError(ErrorKind::Type, location, "int() could not parse that str as a whole number.");
            }
        }
        throw SnakeError(ErrorKind::Type, location, "int() cannot create an int from " + args[0].typeName() + ".");
    }
    if (typeNameText == "float") {
        if (args.empty()) return Value::floating(0.0);
        if (args[0].type == ValueType::Float) return args[0];
        if (args[0].type == ValueType::Int) return Value::floating(static_cast<double>(std::get<std::int64_t>(args[0].data)));
        if (args[0].type == ValueType::Bool) return Value::floating(std::get<bool>(args[0].data) ? 1.0 : 0.0);
        if (args[0].type == ValueType::Str) {
            try {
                std::size_t used = 0;
                double value = std::stod(std::get<std::string>(args[0].data), &used);
                if (used != std::get<std::string>(args[0].data).size()) throw std::invalid_argument("trailing");
                return Value::floating(value);
            } catch (const std::exception&) {
                throw SnakeError(ErrorKind::Type, location, "float() could not parse that str as a number.");
            }
        }
        throw SnakeError(ErrorKind::Type, location, "float() cannot create a float from " + args[0].typeName() + ".");
    }
    if (typeNameText == "str") {
        if (args.empty()) return Value::string("");
        return Value::string(args[0].display());
    }
    if (typeNameText == "list") {
        if (args.empty()) return Value::list({});
        if (args.size() == 1 && args[0].type == ValueType::List) return args[0];
        if (std::any_of(args.begin(), args.end(), [](const Value& value) {
                return value.type == ValueType::Tuple;
            })) {
            throw SnakeError(ErrorKind::Type, location, "A tuple cannot be stored in a list.");
        }
        return Value::list(args);
    }
    if (typeNameText == "dict") {
        if (!args.empty()) {
            throw SnakeError(ErrorKind::Runtime, location, "dict expected 0 arguments.");
        }
        return Value::dictionary();
    }
    if (typeNameText == "tuple") {
        return Value::tuple(args);
    }
    if (typeNameText == "object") {
        if (args.empty()) return Value::object({});
        if (args[0].type == ValueType::Object) return args[0];
        throw SnakeError(ErrorKind::Type, location, "object() cannot create an object from " + args[0].typeName() + ".");
    }
    throw SnakeError(ErrorKind::Internal, location, "Unknown constructor '" + typeNameText + "'.");
}

Value Interpreter::evaluateLookingFor(const CallExpr& expr) {
    if (expr.args.size() != 1) {
        throw SnakeError(ErrorKind::Runtime, expr.location, "lf expected 1 argument.");
    }
    const auto* name = dynamic_cast<const NameExpr*>(expr.args[0].get());
    if (!name) {
        throw SnakeError(ErrorKind::Type, expr.location, "lf() expects a type name, such as lf(int).");
    }
    const ValueType target = typeFromName(name->name);
    if (!(target == ValueType::Str || target == ValueType::Int || target == ValueType::Float || target == ValueType::Bool)) {
        throw SnakeError(ErrorKind::Type, expr.location, "lf() supports str, int, float, and bool.");
    }
    return Value::lookingFor(target);
}

Value Interpreter::evaluateCombine(const CallExpr& expr) {
    if (expr.args.size() != 1) {
        throw SnakeError(ErrorKind::Runtime, expr.location, "combine expected 1 argument.");
    }
    const bool previous = allowConcat_;
    allowConcat_ = true;
    Value result;
    try {
        result = evaluate(*expr.args[0]);
    } catch (...) {
        allowConcat_ = previous;
        throw;
    }
    allowConcat_ = previous;
    return Value::string(result.display());
}

std::string Interpreter::callablePath(const Expr& expr) const {
    return pathFromExpr(expr);
}

void Interpreter::ensureType(ValueType expected, const Value& actual, const SourceLocation& location, const std::string& context) const {
    if (actual.type != expected) {
        throw SnakeError(ErrorKind::Type, location, context + " expected " + typeName(expected) + ", got " + actual.typeName() + ".");
    }
}

Value Interpreter::callUserFunction(const std::string& name, const std::vector<Value>& args, const SourceLocation& location) {
    const auto it = functions_.find(name);
    if (it == functions_.end()) {
        throw SnakeError(ErrorKind::Name, location, "Unknown function '" + name + "'.");
    }
    const FunctionStmt& function = *it->second;
    if (args.size() != function.params.size()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "Function '" + name + "' expected " + std::to_string(function.params.size()) +
                             " argument(s), got " + std::to_string(args.size()) + ".");
    }
    if (callDepth_ >= maxCallDepth_) {
        throw SnakeError(ErrorKind::Runtime, location, "Recursion limit reached while calling '" + name + "'.");
    }

    ++callDepth_;
    callStack_.push_back(name);
    callFrames_.push_back(RuntimeDebugFrame{name, function.location});
    ScopeGuard guard(environment_);
    try {
        for (std::size_t i = 0; i < function.params.size(); ++i) {
            const bool expectedEnum = enums_.contains(function.params[i].typeName);
            const auto expected = expectedEnum ? ValueType::Enum : typeFromName(function.params[i].typeName);
            if (expected == ValueType::None && function.params[i].typeName != "void" && function.params[i].typeName != "none") {
                throw SnakeError(ErrorKind::Type, function.params[i].location, "Unknown parameter type '" + function.params[i].typeName + "'.");
            }
            if (args[i].type != expected) {
                throw SnakeError(ErrorKind::Type, location,
                                 "Function '" + name + "' parameter '" + function.params[i].name + "' expected " +
                                     function.params[i].typeName + ", got " + args[i].typeName() + ".");
            }
            if (expectedEnum && std::get<EnumValue>(args[i].data).enumName != function.params[i].typeName) {
                throw SnakeError(ErrorKind::Type, location,
                                 "Function '" + name + "' parameter '" + function.params[i].name + "' expected enum " +
                                     function.params[i].typeName + ", got " + std::get<EnumValue>(args[i].data).enumName + ".");
            }
            environment_.define(function.params[i].name, args[i], function.params[i].location);
        }

        executeBlock(function.body);
        const auto declaredReturn = enums_.contains(function.returnType) ? ValueType::Enum : typeFromName(function.returnType);
        if (declaredReturn != ValueType::None || (function.returnType != "void" && function.returnType != "none")) {
            throw SnakeError(ErrorKind::Runtime, function.location, "Function '" + name + "' ended without returning a " + function.returnType + ".");
        }
        callStack_.pop_back();
        callFrames_.pop_back();
        --callDepth_;
        return Value::none();
    } catch (const ReturnSignal& ret) {
        const bool returnsEnum = enums_.contains(function.returnType);
        const auto declaredReturn = returnsEnum ? ValueType::Enum : typeFromName(function.returnType);
        if (ret.value.type != declaredReturn) {
            callStack_.pop_back();
            callFrames_.pop_back();
            --callDepth_;
            throw SnakeError(ErrorKind::Type, ret.location,
                             "Function '" + name + "' returns " + function.returnType + ", but returned " + ret.value.typeName() + ".");
        }
        if (returnsEnum && std::get<EnumValue>(ret.value.data).enumName != function.returnType) {
            callStack_.pop_back();
            callFrames_.pop_back();
            --callDepth_;
            throw SnakeError(ErrorKind::Type, ret.location,
                             "Function '" + name + "' returns enum " + function.returnType + ", but returned " +
                                 std::get<EnumValue>(ret.value.data).enumName + ".");
        }
        callStack_.pop_back();
        callFrames_.pop_back();
        --callDepth_;
        return ret.value;
    } catch (const SnakeError& error) {
        const auto currentStack = callStack_;
        callStack_.pop_back();
        callFrames_.pop_back();
        --callDepth_;
        throw SnakeError(error.kind(), error.location(), std::string(error.what()) + stackText(currentStack),
                         error.category());
    } catch (...) {
        callStack_.pop_back();
        callFrames_.pop_back();
        --callDepth_;
        throw;
    }
}

Value Interpreter::callFunctionValue(const Value& function, const std::vector<Value>& args,
                                     const SourceLocation& location) {
    if (function.type != ValueType::Function) {
        throw SnakeError(ErrorKind::Type, location,
                         "Callback expected fn, got " + function.typeName() + ".");
    }
    return callUserFunction(std::get<FunctionValue>(function.data).name, args, location);
}

Value Interpreter::runTestFunction(const std::string& name, const SourceLocation& location) {
    const bool previous = executingTask_;
    executingTask_ = true;
    try {
        Value result = callUserFunction(name, {}, location);
        executingTask_ = previous;
        if (!previous) (void)pollTasks(location, true);
        return result;
    } catch (...) {
        executingTask_ = previous;
        throw;
    }
}

void Interpreter::runShutdownHandlers(const SourceLocation& location) {
    if (shutdownHandlersRan_) return;
    shutdownHandlersRan_ = true;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (const auto& handler : shutdownHandlers_) {
        if (std::chrono::steady_clock::now() >= deadline) break;
        (void)callFunctionValue(handler, {}, location);
    }
}

std::vector<std::unordered_map<std::string, Variable>> Interpreter::debugScopes() const {
    return environment_.debugScopes();
}

std::vector<RuntimeDebugFrame> Interpreter::debugFrames() const {
    return callFrames_;
}

std::vector<std::string> Interpreter::knownNames() const {
    auto names = environment_.visibleNames();
    auto builtinNames = builtins_.names();
    names.insert(names.end(), builtinNames.begin(), builtinNames.end());
    for (const auto& [name, function] : functions_) {
        (void)function;
        names.push_back(name);
    }
    for (const auto& [name, members] : enums_) {
        (void)members;
        names.push_back(name);
    }
    return names;
}

bool Interpreter::interrupted() const {
    return consoleInterruptRequested();
}

} // namespace snake
