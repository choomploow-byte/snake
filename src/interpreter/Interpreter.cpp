#include "interpreter/Interpreter.h"

#include "diagnostics/Error.h"
#include "parser/Parser.h"
#include "platform/windows/ConsoleControl.h"

#include <cmath>
#include <sstream>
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
    return name == "bool" || name == "int" || name == "float" || name == "str" || name == "list" || name == "object";
}

bool isNamespaceName(const std::string& name) {
    return name == "console" || name == "cpu" || name == "math" || name == "file" || name == "time" ||
           name == "system" || name == "input" || name == "audio" || name == "render2d" || name == "render3d";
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

} // namespace

Interpreter::Interpreter(std::istream& input, std::ostream& output, std::ostream& errorOutput)
    : input_(input), output_(output), errorOutput_(errorOutput) {}

void Interpreter::execute(const Program& program, const std::string& source) {
    source_ = source;
    for (const auto& stmt : program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(stmt.get())) {
            executeFunctionDeclaration(*function);
        }
    }

    for (const auto& stmt : program.statements) {
        if (dynamic_cast<const FunctionStmt*>(stmt.get())) {
            continue;
        }
        executeStmt(*stmt);
    }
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
    if (const auto* list = dynamic_cast<const ListExpr*>(&expr)) {
        ValueList values;
        values.reserve(list->elements.size());
        for (const auto& element : list->elements) {
            values.push_back(evaluate(*element));
        }
        return Value::list(std::move(values));
    }
    if (const auto* object = dynamic_cast<const ObjectExpr*>(&expr)) {
        ValueObject values;
        for (const auto& field : object->fields) {
            values[field.key] = evaluate(*field.value);
        }
        return Value::object(std::move(values));
    }
    throw SnakeError(ErrorKind::Internal, expr.location, "Unknown expression node.");
}

void Interpreter::executeStmt(const Stmt& stmt) {
    checkInterrupted(stmt.location);
    if (const auto* exprStmt = dynamic_cast<const ExprStmt*>(&stmt)) {
        (void)evaluate(*exprStmt->expr);
        return;
    }
    if (const auto* assign = dynamic_cast<const AssignStmt*>(&stmt)) {
        executeAssign(*assign);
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
    Value value = evaluate(*stmt.value);
    if (auto* existing = environment_.find(stmt.name)) {
        if (!canAssign(existing->declaredType, value.type)) {
            throw SnakeError(ErrorKind::Type, stmt.location,
                             "'" + stmt.name + "' was defined as " + typeName(existing->declaredType) +
                                 ", but this value is " + value.typeName() + ".");
        }
        environment_.assign(stmt.name, std::move(value));
        return;
    }
    if (!environment_.define(stmt.name, std::move(value), stmt.location)) {
        throw SnakeError(ErrorKind::Runtime, stmt.location, "Could not define variable '" + stmt.name + "'.");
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

void Interpreter::executeFunctionDeclaration(const FunctionStmt& stmt) {
    if (functions_.contains(stmt.name)) {
        throw SnakeError(ErrorKind::Name, stmt.location, "Function '" + stmt.name + "' is already defined.");
    }
    functions_[stmt.name] = &stmt;
}

void Interpreter::checkInterrupted(const SourceLocation& location) const {
    if (interrupted()) {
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

    switch (expr.op) {
    case BinaryOp::Add:
    case BinaryOp::Subtract:
    case BinaryOp::Multiply: {
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, expr.location, "Arithmetic expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        if (left.type == ValueType::Float || right.type == ValueType::Float) {
            const double l = numericAsDouble(left);
            const double r = numericAsDouble(right);
            if (expr.op == BinaryOp::Add) return Value::floating(l + r);
            if (expr.op == BinaryOp::Subtract) return Value::floating(l - r);
            return Value::floating(l * r);
        }
        const auto l = std::get<std::int64_t>(left.data);
        const auto r = std::get<std::int64_t>(right.data);
        if (expr.op == BinaryOp::Add) return Value::integer(l + r);
        if (expr.op == BinaryOp::Subtract) return Value::integer(l - r);
        return Value::integer(l * r);
    }
    case BinaryOp::Divide: {
        if (!left.isNumeric() || !right.isNumeric()) {
            throw SnakeError(ErrorKind::Type, expr.location, "Division expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        const double denominator = numericAsDouble(right);
        if (denominator == 0.0) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "Division by zero.");
        }
        return Value::floating(numericAsDouble(left) / denominator);
    }
    case BinaryOp::Modulo: {
        if (left.type != ValueType::Int || right.type != ValueType::Int) {
            throw SnakeError(ErrorKind::Type, expr.location, "'%' expects int values.");
        }
        const auto denominator = std::get<std::int64_t>(right.data);
        if (denominator == 0) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "Modulo by zero.");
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
            throw SnakeError(ErrorKind::Type, expr.location, "Comparison expects numbers, got " + left.typeName() + " and " + right.typeName() + ".");
        }
        const double l = numericAsDouble(left);
        const double r = numericAsDouble(right);
        if (expr.op == BinaryOp::Less) return Value::boolean(l < r);
        if (expr.op == BinaryOp::LessEqual) return Value::boolean(l <= r);
        if (expr.op == BinaryOp::Greater) return Value::boolean(l > r);
        return Value::boolean(l >= r);
    }
    case BinaryOp::Concat:
        if (!allowConcat_) {
            throw SnakeError(ErrorKind::Type, expr.location, "'++' can only be used inside combine().");
        }
        return Value::string(left.display() + right.display());
    case BinaryOp::Through:
        if (left.type != ValueType::Int || right.type != ValueType::Int) {
            throw SnakeError(ErrorKind::Type, expr.location, "'t' ranges currently expect int values.");
        }
        return Value::range(std::get<std::int64_t>(left.data), std::get<std::int64_t>(right.data));
    case BinaryOp::And:
    case BinaryOp::Or:
        break;
    }
    throw SnakeError(ErrorKind::Internal, expr.location, "Unknown binary operator.");
}

Value Interpreter::evaluateCall(const CallExpr& expr) {
    const std::string path = callablePath(*expr.callee);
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

Value Interpreter::evaluateMember(const MemberExpr& expr) {
    const std::string path = pathFromExpr(expr);
    if (builtins_.hasConstant(path)) {
        return builtins_.getConstant(path, expr.location);
    }
    if (!path.empty()) {
        throw SnakeError(ErrorKind::Name, expr.location, "'" + path + "' is not a value. Did you mean to call it with parentheses?");
    }
    throw SnakeError(ErrorKind::Runtime, expr.location, "Snake objects do not support member access yet. Use built-in namespaces with '.'.");
}

Value Interpreter::constructValue(const std::string& typeNameText, const std::vector<Value>& args, const SourceLocation& location) {
    requireArityRange(args, 0, 1, location, typeNameText);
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
        if (args[0].type == ValueType::List) return args[0];
        throw SnakeError(ErrorKind::Type, location, "list() cannot create a list from " + args[0].typeName() + ".");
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
    ScopeGuard guard(environment_);
    try {
        for (std::size_t i = 0; i < function.params.size(); ++i) {
            const auto expected = typeFromName(function.params[i].typeName);
            if (expected == ValueType::None && function.params[i].typeName != "void" && function.params[i].typeName != "none") {
                throw SnakeError(ErrorKind::Type, function.params[i].location, "Unknown parameter type '" + function.params[i].typeName + "'.");
            }
            if (args[i].type != expected) {
                throw SnakeError(ErrorKind::Type, location,
                                 "Function '" + name + "' parameter '" + function.params[i].name + "' expected " +
                                     function.params[i].typeName + ", got " + args[i].typeName() + ".");
            }
            environment_.define(function.params[i].name, args[i], function.params[i].location);
        }

        executeBlock(function.body);
        const auto declaredReturn = typeFromName(function.returnType);
        if (declaredReturn != ValueType::None || (function.returnType != "void" && function.returnType != "none")) {
            throw SnakeError(ErrorKind::Runtime, function.location, "Function '" + name + "' ended without returning a " + function.returnType + ".");
        }
        callStack_.pop_back();
        --callDepth_;
        return Value::none();
    } catch (const ReturnSignal& ret) {
        const auto declaredReturn = typeFromName(function.returnType);
        if (ret.value.type != declaredReturn) {
            callStack_.pop_back();
            --callDepth_;
            throw SnakeError(ErrorKind::Type, ret.location,
                             "Function '" + name + "' returns " + function.returnType + ", but returned " + ret.value.typeName() + ".");
        }
        callStack_.pop_back();
        --callDepth_;
        return ret.value;
    } catch (const SnakeError& error) {
        const auto currentStack = callStack_;
        callStack_.pop_back();
        --callDepth_;
        throw SnakeError(error.kind(), error.location(), std::string(error.what()) + stackText(currentStack));
    } catch (...) {
        callStack_.pop_back();
        --callDepth_;
        throw;
    }
}

std::vector<std::string> Interpreter::knownNames() const {
    auto names = environment_.visibleNames();
    auto builtinNames = builtins_.names();
    names.insert(names.end(), builtinNames.begin(), builtinNames.end());
    for (const auto& [name, function] : functions_) {
        (void)function;
        names.push_back(name);
    }
    return names;
}

bool Interpreter::interrupted() const {
    return consoleInterruptRequested();
}

} // namespace snake
