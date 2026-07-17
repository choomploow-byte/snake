#include "interpreter/SemanticAnalyzer.h"

#include "diagnostics/Error.h"
#include "parser/Parser.h"

#include <algorithm>
#include <unordered_set>

namespace snake {

void SemanticAnalyzer::analyze(const Program& program) {
    scopes_.clear();
    functions_.clear();
    push();

    for (const auto& stmt : program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(stmt.get())) {
            if (functions_.contains(function->name)) {
                throw SnakeError(ErrorKind::Name, function->location, "Function '" + function->name + "' is already defined.");
            }
            functions_[function->name] = function;
        }
    }

    for (const auto& stmt : program.statements) {
        analyzeStmt(*stmt, false, "");
    }
}

void SemanticAnalyzer::push() {
    scopes_.push_back({});
}

void SemanticAnalyzer::pop() {
    scopes_.pop_back();
}

void SemanticAnalyzer::declare(const std::string& name, ValueType type, const SourceLocation& location) {
    auto& scope = scopes_.back();
    if (scope.contains(name)) {
        throw SnakeError(ErrorKind::Name, location, "Name '" + name + "' is already defined in this scope.");
    }
    scope[name] = type;
}

ValueType SemanticAnalyzer::lookup(const std::string& name, const SourceLocation& location) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        const auto found = it->find(name);
        if (found != it->end()) {
            return found->second;
        }
    }
    if (functions_.contains(name) || isKnownNamespace(name) || isConstructor(name) || name == "combine" || name == "lf") {
        return ValueType::None;
    }
    const std::string suggestion = closestName(name, visibleNames());
    std::string message = "Unknown name '" + name + "'.";
    if (!suggestion.empty()) {
        message += "\n\nDid you mean '" + suggestion + "'?";
    }
    throw SnakeError(ErrorKind::Name, location, message);
}

std::vector<std::string> SemanticAnalyzer::visibleNames() const {
    std::vector<std::string> names = {"console", "cpu", "math", "file", "time", "system", "input", "audio", "render2d", "render3d",
                                      "bool", "int", "float", "str", "list", "object", "combine", "lf"};
    for (const auto& scope : scopes_) {
        for (const auto& [name, type] : scope) {
            (void)type;
            names.push_back(name);
        }
    }
    for (const auto& [name, function] : functions_) {
        (void)function;
        names.push_back(name);
    }
    return names;
}

void SemanticAnalyzer::analyzeStmt(const Stmt& stmt, bool insideLoop, const std::string& currentReturnType) {
    if (const auto* exprStmt = dynamic_cast<const ExprStmt*>(&stmt)) {
        (void)infer(*exprStmt->expr, false);
        return;
    }
    if (const auto* assign = dynamic_cast<const AssignStmt*>(&stmt)) {
        const ValueType incoming = infer(*assign->value, false);
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            const auto found = it->find(assign->name);
            if (found != it->end()) {
                if (incoming != ValueType::None && found->second != ValueType::None && found->second != incoming) {
                    throw SnakeError(ErrorKind::Type, assign->location,
                                     "'" + assign->name + "' was defined as " + typeName(found->second) +
                                         ", but this value is " + typeName(incoming) + ".");
                }
                return;
            }
        }
        declare(assign->name, incoming, assign->location);
        return;
    }
    if (const auto* ifStmt = dynamic_cast<const IfStmt*>(&stmt)) {
        for (const auto& branch : ifStmt->branches) {
            (void)infer(*branch.condition, false);
            analyzeBlock(branch.body, insideLoop, currentReturnType);
        }
        if (ifStmt->elseBody) {
            analyzeBlock(*ifStmt->elseBody, insideLoop, currentReturnType);
        }
        return;
    }
    if (const auto* whileStmt = dynamic_cast<const WhileStmt*>(&stmt)) {
        (void)infer(*whileStmt->condition, false);
        analyzeBlock(whileStmt->body, true, currentReturnType);
        return;
    }
    if (dynamic_cast<const BreakStmt*>(&stmt)) {
        if (!insideLoop) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'break' can only be used inside a while loop.");
        }
        return;
    }
    if (dynamic_cast<const ContinueStmt*>(&stmt)) {
        if (!insideLoop) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'continue' can only be used inside a while loop.");
        }
        return;
    }
    if (const auto* function = dynamic_cast<const FunctionStmt*>(&stmt)) {
        if (!isTypeName(function->returnType) && function->returnType != "void" && function->returnType != "none") {
            throw SnakeError(ErrorKind::Type, function->location, "Unknown return type '" + function->returnType + "'.");
        }
        push();
        for (const auto& param : function->params) {
            if (!isTypeName(param.typeName)) {
                throw SnakeError(ErrorKind::Type, param.location, "Unknown parameter type '" + param.typeName + "'.");
            }
            declare(param.name, typeFromName(param.typeName), param.location);
        }
        analyzeBlock(function->body, false, function->returnType);
        pop();
        return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(&stmt)) {
        if (currentReturnType.empty()) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'return' can only be used inside a function.");
        }
        const ValueType expected = typeFromName(currentReturnType);
        const ValueType actual = ret->value ? infer(*ret->value, false) : ValueType::None;
        if (expected != ValueType::None && actual == ValueType::None) {
            throw SnakeError(ErrorKind::Type, stmt.location, "Function returns " + currentReturnType + ", but this return has no value.");
        }
        if (expected != actual && actual != ValueType::None) {
            throw SnakeError(ErrorKind::Type, stmt.location,
                             "Function returns " + currentReturnType + ", but this return value is " + typeName(actual) + ".");
        }
        if ((currentReturnType == "void" || currentReturnType == "none") && actual != ValueType::None) {
            throw SnakeError(ErrorKind::Type, stmt.location, "A void function cannot return a value.");
        }
        return;
    }
}

void SemanticAnalyzer::analyzeBlock(const Block& block, bool insideLoop, const std::string& currentReturnType) {
    push();
    for (const auto& stmt : block.statements) {
        analyzeStmt(*stmt, insideLoop, currentReturnType);
    }
    pop();
}

ValueType SemanticAnalyzer::infer(const Expr& expr, bool allowConcat) {
    if (const auto* literal = dynamic_cast<const LiteralExpr*>(&expr)) {
        return literal->value.type;
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        return lookup(name->name, name->location);
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        const auto right = infer(*unary->right, allowConcat);
        if (unary->op == UnaryOp::Not) {
            return ValueType::Bool;
        }
        if (right != ValueType::Int && right != ValueType::Float && right != ValueType::None) {
            throw SnakeError(ErrorKind::Type, unary->location, "Unary '-' expects int or float.");
        }
        return right;
    }
    if (const auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        return inferBinary(*binary, allowConcat);
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        const auto path = pathFromExpr(*member);
        if (path == "math.pi") {
            return ValueType::Float;
        }
        return ValueType::None;
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        return inferCall(*call, allowConcat);
    }
    if (dynamic_cast<const ListExpr*>(&expr)) {
        return ValueType::List;
    }
    if (dynamic_cast<const ObjectExpr*>(&expr)) {
        return ValueType::Object;
    }
    return ValueType::None;
}

ValueType SemanticAnalyzer::inferCall(const CallExpr& expr, bool allowConcat) {
    const auto path = pathFromExpr(*expr.callee);
    if (path == "combine") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "combine expected 1 argument.");
        }
        (void)infer(*expr.args[0], true);
        return ValueType::Str;
    }
    if (path == "lf") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "lf expected 1 argument.");
        }
        const auto* name = dynamic_cast<const NameExpr*>(expr.args[0].get());
        if (!name || !isTypeName(name->name)) {
            throw SnakeError(ErrorKind::Type, expr.location, "lf() expects a type name, such as lf(int).");
        }
        return ValueType::LookingFor;
    }
    if (isConstructor(path)) {
        for (const auto& arg : expr.args) {
            (void)infer(*arg, allowConcat);
        }
        return typeFromName(path);
    }
    if (const auto found = functions_.find(path); found != functions_.end()) {
        const FunctionStmt& function = *found->second;
        if (expr.args.size() != function.params.size()) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "Function '" + function.name + "' expected " + std::to_string(function.params.size()) + " argument(s).");
        }
        for (std::size_t i = 0; i < expr.args.size(); ++i) {
            const auto actual = infer(*expr.args[i], allowConcat);
            const auto expected = typeFromName(function.params[i].typeName);
            if (actual != ValueType::None && actual != expected) {
                throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                                 "Argument '" + function.params[i].name + "' expected " + function.params[i].typeName +
                                     ", got " + typeName(actual) + ".");
            }
        }
        return typeFromName(function.returnType);
    }
    return typeForBuiltinCall(path, expr);
}

ValueType SemanticAnalyzer::inferBinary(const BinaryExpr& expr, bool allowConcat) {
    const auto left = infer(*expr.left, allowConcat);
    const auto right = infer(*expr.right, allowConcat);
    switch (expr.op) {
    case BinaryOp::Add:
    case BinaryOp::Subtract:
    case BinaryOp::Multiply:
        if (left == ValueType::Float || right == ValueType::Float) return ValueType::Float;
        if (left == ValueType::Int && right == ValueType::Int) return ValueType::Int;
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        throw SnakeError(ErrorKind::Type, expr.location, "Arithmetic expects numeric values.");
    case BinaryOp::Divide:
        if ((left == ValueType::Int || left == ValueType::Float) && (right == ValueType::Int || right == ValueType::Float)) {
            return ValueType::Float;
        }
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        throw SnakeError(ErrorKind::Type, expr.location, "Division expects numeric values.");
    case BinaryOp::Modulo:
        if (left == ValueType::Int && right == ValueType::Int) return ValueType::Int;
        throw SnakeError(ErrorKind::Type, expr.location, "'%' expects int values.");
    case BinaryOp::Equal:
    case BinaryOp::NotEqual:
    case BinaryOp::Less:
    case BinaryOp::LessEqual:
    case BinaryOp::Greater:
    case BinaryOp::GreaterEqual:
    case BinaryOp::And:
    case BinaryOp::Or:
        return ValueType::Bool;
    case BinaryOp::Concat:
        if (!allowConcat) {
            throw SnakeError(ErrorKind::Type, expr.location, "'++' can only be used inside combine().");
        }
        return ValueType::Str;
    case BinaryOp::Through:
        if (left != ValueType::Int || right != ValueType::Int) {
            throw SnakeError(ErrorKind::Type, expr.location, "'t' ranges currently expect int values.");
        }
        return ValueType::Range;
    }
    return ValueType::None;
}

ValueType SemanticAnalyzer::typeForBuiltinCall(const std::string& path, const CallExpr& expr) {
    static const std::unordered_map<std::string, ValueType> returns = {
        {"console.print", ValueType::None}, {"console.warn", ValueType::None}, {"console.error", ValueType::None},
        {"console.clear", ValueType::None}, {"file.exists", ValueType::Bool}, {"file.read", ValueType::Str},
        {"file.write", ValueType::Bool}, {"file.append", ValueType::Bool}, {"file.delete", ValueType::Bool},
        {"math.abs", ValueType::Float}, {"math.min", ValueType::Float}, {"math.max", ValueType::Float},
        {"math.round", ValueType::Int}, {"math.floor", ValueType::Int}, {"math.ceil", ValueType::Int},
        {"math.sqrt", ValueType::Float}, {"math.power", ValueType::Float}, {"math.sin", ValueType::Float},
        {"math.cos", ValueType::Float}, {"math.tan", ValueType::Float}, {"cpu.random.number", ValueType::Int},
        {"cpu.random.float", ValueType::Float}, {"cpu.random.bool", ValueType::Bool}, {"time.wait", ValueType::None},
        {"time.now", ValueType::Float}, {"time.millis", ValueType::Int}, {"system.os", ValueType::Str},
        {"audio.beep", ValueType::None},
        {"input.keyDown", ValueType::Bool}, {"input.mouseX", ValueType::Float}, {"input.mouseY", ValueType::Float},
        {"input.mouseDown", ValueType::Bool}, {"render2d.open", ValueType::Bool}, {"render2d.title", ValueType::None},
        {"render2d.clear", ValueType::None}, {"render2d.rectangle", ValueType::None}, {"render2d.circle", ValueType::None},
        {"render2d.line", ValueType::None}, {"render2d.triangle", ValueType::None}, {"render2d.text", ValueType::None},
        {"render2d.loadImage", ValueType::Int}, {"render2d.drawImage", ValueType::None}, {"render2d.present", ValueType::None},
        {"render2d.isOpen", ValueType::Bool}, {"render2d.closeRequested", ValueType::Bool}, {"render2d.close", ValueType::None},
        {"render2d.keyDown", ValueType::Bool}, {"render2d.mouseX", ValueType::Float}, {"render2d.mouseY", ValueType::Float},
        {"render2d.mouseDown", ValueType::Bool}, {"render2d.deltaTime", ValueType::Float},
        {"render3d.open", ValueType::Bool}, {"render3d.createScene", ValueType::Bool}, {"render3d.createCamera", ValueType::Int},
        {"render3d.createCube", ValueType::Int}, {"render3d.setPosition", ValueType::None}, {"render3d.setRotation", ValueType::None},
        {"render3d.setScale", ValueType::None}, {"render3d.setMaterialColor", ValueType::None},
        {"render3d.setDirectionalLight", ValueType::None}, {"render3d.render", ValueType::None},
        {"render3d.isOpen", ValueType::Bool}, {"render3d.closeRequested", ValueType::Bool}, {"render3d.close", ValueType::None},
        {"render3d.keyDown", ValueType::Bool}, {"render3d.mouseX", ValueType::Float}, {"render3d.mouseY", ValueType::Float},
        {"render3d.deltaTime", ValueType::Float},
    };

    if (path == "console.input") {
        if (expr.args.size() == 2) {
            const auto* lfCall = dynamic_cast<const CallExpr*>(expr.args[1].get());
            if (lfCall && pathFromExpr(*lfCall->callee) == "lf" && lfCall->args.size() == 1) {
                if (const auto* name = dynamic_cast<const NameExpr*>(lfCall->args[0].get())) {
                    return typeFromName(name->name);
                }
            }
        }
        return ValueType::None;
    }

    for (const auto& arg : expr.args) {
        (void)infer(*arg, false);
    }

    const auto found = returns.find(path);
    if (found != returns.end()) {
        return found->second;
    }

    std::string misspelled = path;
    const auto dot = path.find('.');
    if (dot != std::string::npos) {
        misspelled = path.substr(0, dot);
    }
    std::string suggestion = closestName(misspelled, visibleNames());
    std::string message = "Unknown function '" + path + "'.";
    if (!suggestion.empty()) {
        message += "\n\nDid you mean '" + suggestion + "'?";
    }
    throw SnakeError(ErrorKind::Name, expr.location, message);
}

bool SemanticAnalyzer::isKnownNamespace(const std::string& name) const {
    static const std::unordered_set<std::string> names = {"console", "cpu", "math", "file", "time", "system", "input", "audio", "render2d", "render3d"};
    return names.contains(name);
}

bool SemanticAnalyzer::isConstructor(const std::string& name) const {
    return name == "bool" || name == "int" || name == "float" || name == "str" || name == "list" || name == "object";
}

bool SemanticAnalyzer::isTypeName(const std::string& name) const {
    return isConstructor(name) || name == "void" || name == "none";
}

} // namespace snake
