#include "interpreter/SemanticAnalyzer.h"

#include "engine/FrameRuntime.h"
#include "parser/Parser.h"

#include <algorithm>
#include <optional>
#include <unordered_set>

namespace snake {

namespace {

std::string assignmentTargetName(const Expr& expr) {
    const std::string path = pathFromExpr(expr);
    return path.empty() ? "value" : path;
}

std::string fixedTypeMessage(const Expr& target, ValueType expected, ValueType actual) {
    const std::string name = assignmentTargetName(target);
    return "'" + name + "' was defined as " + typeName(expected) + ", but this value is " +
           typeName(actual) + ".\n\nExpected:\n    " + name + " = " + typeName(expected) + "(...)";
}

bool shapeReferences(const std::shared_ptr<ObjectShape>& shape, const ObjectShape* target,
                     std::unordered_set<const ObjectShape*>& visited) {
    if (!shape) return false;
    if (shape.get() == target) return true;
    if (!visited.insert(shape.get()).second) return false;
    for (const auto& [name, property] : shape->properties) {
        (void)name;
        if (shapeReferences(property.objectShape, target, visited)) return true;
    }
    return false;
}

bool wouldCreateShapeCycle(const std::shared_ptr<ObjectShape>& target,
                           const std::shared_ptr<ObjectShape>& incoming) {
    if (!target || !incoming) return false;
    std::unordered_set<const ObjectShape*> visited;
    return shapeReferences(incoming, target.get(), visited);
}

std::optional<double> constantNumber(const Expr& expr) {
    if (const auto* literal = dynamic_cast<const LiteralExpr*>(&expr)) {
        if (literal->value.type == ValueType::Int) {
            return static_cast<double>(std::get<std::int64_t>(literal->value.data));
        }
        if (literal->value.type == ValueType::Float) {
            return std::get<double>(literal->value.data);
        }
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr);
        unary && unary->op == UnaryOp::Negate) {
        if (const auto value = constantNumber(*unary->right)) {
            return -*value;
        }
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr); call && call->args.size() == 1) {
        const std::string path = pathFromExpr(*call->callee);
        if (path == "int" || path == "float") {
            return constantNumber(*call->args[0]);
        }
    }
    return std::nullopt;
}

void collectTaskCalls(const Expr& expr, std::unordered_set<std::string>& calls,
                      bool& directlyTaskOnly) {
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        const std::string path = pathFromExpr(*call->callee);
        if (!path.empty()) calls.insert(path);
        if (path == "task.await" || path == "task.await_all" || path == "task.await_any" ||
            path == "task.sleep" || path == "task.on_cancel") {
            directlyTaskOnly = true;
        }
        collectTaskCalls(*call->callee, calls, directlyTaskOnly);
        for (const auto& argument : call->args) collectTaskCalls(*argument, calls, directlyTaskOnly);
        return;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        collectTaskCalls(*unary->right, calls, directlyTaskOnly);
    } else if (const auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        collectTaskCalls(*binary->left, calls, directlyTaskOnly);
        collectTaskCalls(*binary->right, calls, directlyTaskOnly);
    } else if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        collectTaskCalls(*member->object, calls, directlyTaskOnly);
    } else if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(&expr)) {
        collectTaskCalls(*named->value, calls, directlyTaskOnly);
    } else if (const auto* list = dynamic_cast<const ListExpr*>(&expr)) {
        for (const auto& item : list->elements) collectTaskCalls(*item, calls, directlyTaskOnly);
    } else if (const auto* object = dynamic_cast<const ObjectExpr*>(&expr)) {
        for (const auto& field : object->fields) collectTaskCalls(*field.value, calls, directlyTaskOnly);
    }
}

void collectTaskCalls(const Block& block, std::unordered_set<std::string>& calls,
                      bool& directlyTaskOnly) {
    for (const auto& statement : block.statements) {
        if (const auto* expression = dynamic_cast<const ExprStmt*>(statement.get())) {
            collectTaskCalls(*expression->expr, calls, directlyTaskOnly);
        } else if (const auto* assignment = dynamic_cast<const AssignStmt*>(statement.get())) {
            collectTaskCalls(*assignment->target, calls, directlyTaskOnly);
            collectTaskCalls(*assignment->value, calls, directlyTaskOnly);
        } else if (const auto* destructure = dynamic_cast<const DestructureStmt*>(statement.get())) {
            collectTaskCalls(*destructure->value, calls, directlyTaskOnly);
        } else if (const auto* branch = dynamic_cast<const IfStmt*>(statement.get())) {
            for (const auto& item : branch->branches) {
                collectTaskCalls(*item.condition, calls, directlyTaskOnly);
                collectTaskCalls(item.body, calls, directlyTaskOnly);
            }
            if (branch->elseBody) collectTaskCalls(*branch->elseBody, calls, directlyTaskOnly);
        } else if (const auto* loop = dynamic_cast<const WhileStmt*>(statement.get())) {
            collectTaskCalls(*loop->condition, calls, directlyTaskOnly);
            collectTaskCalls(loop->body, calls, directlyTaskOnly);
        } else if (const auto* loop = dynamic_cast<const ForStmt*>(statement.get())) {
            collectTaskCalls(*loop->iterable, calls, directlyTaskOnly);
            collectTaskCalls(loop->body, calls, directlyTaskOnly);
        } else if (const auto* guarded = dynamic_cast<const TryCatchStmt*>(statement.get())) {
            collectTaskCalls(guarded->tryBody, calls, directlyTaskOnly);
            collectTaskCalls(guarded->catchBody, calls, directlyTaskOnly);
        } else if (const auto* returned = dynamic_cast<const ReturnStmt*>(statement.get());
                   returned && returned->value) {
            collectTaskCalls(*returned->value, calls, directlyTaskOnly);
        }
    }
}

} // namespace

void SemanticAnalyzer::analyze(const Program& program) {
    reset(program, nullptr);
    for (const auto& stmt : program.statements) {
        analyzeStmt(*stmt, false, "");
    }
}

std::vector<SnakeError> SemanticAnalyzer::analyzeAll(const Program& program) {
    std::vector<SnakeError> errors;
    reset(program, &errors);
    for (const auto& stmt : program.statements) {
        try {
            analyzeStmt(*stmt, false, "");
        } catch (const SnakeError& error) {
            errors.push_back(error);
        }
    }
    return errors;
}

void SemanticAnalyzer::reset(const Program& program, std::vector<SnakeError>* errors) {
    scopes_.clear();
    functions_.clear();
    enums_.clear();
    globalConstants_.clear();
    taskOnlyFunctions_.clear();
    currentFunction_.clear();
    push();

    auto report = [&](SnakeError error) {
        if (errors) {
            errors->push_back(std::move(error));
            return;
        }
        throw error;
    };

    for (const auto& stmt : program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(stmt.get())) {
            if (functions_.contains(function->name) || enums_.contains(function->name)) {
                report(SnakeError(ErrorKind::Name, function->location,
                                  "Name '" + function->name + "' is already defined."));
            } else {
                functions_[function->name] = function;
            }
            continue;
        }
        if (const auto* enumeration = dynamic_cast<const EnumStmt*>(stmt.get())) {
            if (functions_.contains(enumeration->name) || enums_.contains(enumeration->name)) {
                report(SnakeError(ErrorKind::Name, enumeration->location,
                                  "Name '" + enumeration->name + "' is already defined."));
                continue;
            }
            auto& members = enums_[enumeration->name];
            for (std::size_t i = 0; i < enumeration->members.size(); ++i) {
                if (!members.insert(enumeration->members[i]).second) {
                    report(SnakeError(ErrorKind::Name, enumeration->locations[i],
                                      "Enum member '" + enumeration->members[i] + "' is already defined in '" +
                                          enumeration->name + "'."));
                }
            }
            continue;
        }
        if (const auto* assignment = dynamic_cast<const AssignStmt*>(stmt.get()); assignment && assignment->isConstant) {
            if (const auto* name = dynamic_cast<const NameExpr*>(assignment->target.get())) {
                globalConstants_.try_emplace(name->name, assignment->location);
            }
        }
    }

    std::unordered_map<std::string, std::unordered_set<std::string>> calls;
    for (const auto& [name, function] : functions_) {
        bool direct = false;
        collectTaskCalls(function->body, calls[name], direct);
        if (direct) taskOnlyFunctions_.insert(name);
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& [name, dependencies] : calls) {
            if (taskOnlyFunctions_.contains(name)) continue;
            if (std::any_of(dependencies.begin(), dependencies.end(),
                            [&](const std::string& dependency) {
                                return taskOnlyFunctions_.contains(dependency);
                            })) {
                taskOnlyFunctions_.insert(name);
                changed = true;
            }
        }
    }
}

void SemanticAnalyzer::push() {
    scopes_.push_back({});
}

void SemanticAnalyzer::pop() {
    if (!scopes_.empty()) {
        scopes_.pop_back();
    }
}

void SemanticAnalyzer::declare(const std::string& name, SemanticBinding binding, const SourceLocation& location) {
    auto& scope = scopes_.back();
    if (scope.contains(name) || functions_.contains(name) || enums_.contains(name)) {
        throw SnakeError(ErrorKind::Name, location, "Name '" + name + "' is already defined in this scope.");
    }
    scope[name] = std::move(binding);
}

SemanticBinding* SemanticAnalyzer::lookupBinding(const std::string& name) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        const auto found = it->find(name);
        if (found != it->end()) {
            return &found->second;
        }
    }
    return nullptr;
}

const SemanticBinding* SemanticAnalyzer::lookupBinding(const std::string& name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        const auto found = it->find(name);
        if (found != it->end()) {
            return &found->second;
        }
    }
    return nullptr;
}

ValueType SemanticAnalyzer::lookup(const std::string& name, const SourceLocation& location) const {
    if (const auto* binding = lookupBinding(name)) {
        return binding->type;
    }
    if (functions_.contains(name)) {
        return ValueType::Function;
    }
    if (enums_.contains(name) || isKnownNamespace(name) || isConstructor(name) || name == "combine" ||
        name == "lf" || name == "assert") {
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
    std::vector<std::string> names = {
        "console", "cpu", "math", "file", "time", "system", "input", "audio", "render2d", "render3d", "json", "net", "task", "args", "env",
        "sqlite", "storage", "cache", "discord", "config", "log", "runtime", "health",
        "metrics", "process", "http_server", "events", "scheduler",
        "bool", "int", "float", "str", "list", "dict", "tuple", "object", "combine", "lf", "assert", "fail"
    };
    for (const auto& scope : scopes_) {
        for (const auto& [name, binding] : scope) {
            (void)binding;
            names.push_back(name);
        }
    }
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

void SemanticAnalyzer::analyzeStmt(const Stmt& stmt, bool insideLoop, const std::string& currentReturnType) {
    if (const auto* exprStmt = dynamic_cast<const ExprStmt*>(&stmt)) {
        if (infer(*exprStmt->expr, false) == ValueType::Tuple) {
            throw SnakeError(ErrorKind::Type, exprStmt->location,
                             "A tuple can only be returned from a function or destructured.");
        }
        return;
    }
    if (const auto* assignment = dynamic_cast<const AssignStmt*>(&stmt)) {
        analyzeAssignment(*assignment);
        return;
    }
    if (const auto* destructure = dynamic_cast<const DestructureStmt*>(&stmt)) {
        analyzeDestructure(*destructure);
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
    if (const auto* forStmt = dynamic_cast<const ForStmt*>(&stmt)) {
        const ValueType iterable = infer(*forStmt->iterable, false);
        if (iterable != ValueType::List && iterable != ValueType::Range && iterable != ValueType::None) {
            throw SnakeError(ErrorKind::Type, forStmt->iterable->location,
                             "A for loop expects a list or inclusive range, got " + typeName(iterable) + ".");
        }
        if (iterable == ValueType::Range) {
            if (const auto* range = dynamic_cast<const BinaryExpr*>(forStmt->iterable.get());
                range && range->op == BinaryOp::Through &&
                (infer(*range->left, false) != ValueType::Int || infer(*range->right, false) != ValueType::Int)) {
                throw SnakeError(ErrorKind::Type, forStmt->iterable->location,
                                 "A for-loop range must use int endpoints.");
            }
        }
        push();
        try {
            declare(forStmt->variable,
                    SemanticBinding{iterable == ValueType::Range ? ValueType::Int : ValueType::None, false, nullptr},
                    forStmt->location);
            for (const auto& bodyStmt : forStmt->body.statements) {
                analyzeStmt(*bodyStmt, true, currentReturnType);
            }
        } catch (...) {
            pop();
            throw;
        }
        pop();
        return;
    }
    if (const auto* tryCatch = dynamic_cast<const TryCatchStmt*>(&stmt)) {
        analyzeBlock(tryCatch->tryBody, insideLoop, currentReturnType);
        push();
        try {
            declare(tryCatch->catchName, SemanticBinding{ValueType::Error, true, nullptr},
                    tryCatch->catchLocation);
            for (const auto& handlerStmt : tryCatch->catchBody.statements) {
                analyzeStmt(*handlerStmt, insideLoop, currentReturnType);
            }
        } catch (...) {
            pop();
            throw;
        }
        pop();
        return;
    }
    if (dynamic_cast<const BreakStmt*>(&stmt)) {
        if (!insideLoop) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'break' can only be used inside a loop.");
        }
        return;
    }
    if (dynamic_cast<const ContinueStmt*>(&stmt)) {
        if (!insideLoop) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'continue' can only be used inside a loop.");
        }
        return;
    }
    if (const auto* function = dynamic_cast<const FunctionStmt*>(&stmt)) {
        if (!isTypeName(function->returnType) && function->returnType != "void" && function->returnType != "none") {
            throw SnakeError(ErrorKind::Type, function->location, "Unknown return type '" + function->returnType + "'.");
        }
        if (function->name.starts_with("test_") && !function->params.empty()) {
            throw SnakeError(ErrorKind::Type, function->location,
                             "Test function '" + function->name + "' must accept no parameters.");
        }
        push();
        const std::string previousFunction = currentFunction_;
        currentFunction_ = function->name;
        try {
            for (const auto& param : function->params) {
                if (!isTypeName(param.typeName)) {
                    throw SnakeError(ErrorKind::Type, param.location, "Unknown parameter type '" + param.typeName + "'.");
                }
                if (param.typeName == "tuple") {
                    throw SnakeError(ErrorKind::Type, param.location,
                                     "tuple is a return-only type and cannot be used as a parameter.");
                }
                declare(param.name,
                        SemanticBinding{declaredType(param.typeName), false, nullptr,
                                        enums_.contains(param.typeName) ? param.typeName : std::string{}},
                        param.location);
            }
            for (const auto& bodyStmt : function->body.statements) {
                analyzeStmt(*bodyStmt, false, function->returnType);
            }
        } catch (...) {
            currentFunction_ = previousFunction;
            pop();
            throw;
        }
        currentFunction_ = previousFunction;
        pop();
        return;
    }
    if (const auto* enumeration = dynamic_cast<const EnumStmt*>(&stmt)) {
        if (!enums_.contains(enumeration->name)) {
            throw SnakeError(ErrorKind::Syntax, enumeration->location,
                             "Enums must be declared at the top level of a Snake file.");
        }
        return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(&stmt)) {
        if (currentReturnType.empty()) {
            throw SnakeError(ErrorKind::Syntax, stmt.location, "'return' can only be used inside a function.");
        }
        const ValueType expected = declaredType(currentReturnType);
        const ValueType actual = ret->value ? infer(*ret->value, false) : ValueType::None;
        if (expected != ValueType::None && actual == ValueType::None) {
            throw SnakeError(ErrorKind::Type, stmt.location,
                             "Function returns " + currentReturnType + ", but this return has no value.");
        }
        if (expected != actual && actual != ValueType::None) {
            throw SnakeError(ErrorKind::Type, ret->value ? ret->value->location : stmt.location,
                             "Function returns " + currentReturnType + ", but this return value is " + typeName(actual) + ".");
        }
        if (expected == ValueType::Enum && ret->value) {
            const std::string actualEnum = enumTypeFromExpr(*ret->value);
            if (!actualEnum.empty() && actualEnum != currentReturnType) {
                throw SnakeError(ErrorKind::Type, ret->value->location,
                                 "Function returns enum " + currentReturnType + ", but this return value belongs to " +
                                     actualEnum + ".");
            }
        }
        if ((currentReturnType == "void" || currentReturnType == "none") && actual != ValueType::None) {
            throw SnakeError(ErrorKind::Type, ret->value ? ret->value->location : stmt.location,
                             "A void function cannot return a value.");
        }
        return;
    }
}

void SemanticAnalyzer::analyzeBlock(const Block& block, bool insideLoop, const std::string& currentReturnType) {
    push();
    try {
        for (const auto& stmt : block.statements) {
            analyzeStmt(*stmt, insideLoop, currentReturnType);
        }
    } catch (...) {
        pop();
        throw;
    }
    pop();
}

void SemanticAnalyzer::analyzeAssignment(const AssignStmt& stmt) {
    if (const auto* name = dynamic_cast<const NameExpr*>(stmt.target.get())) {
        if (!stmt.isConstant && globalConstants_.contains(name->name)) {
            throw SnakeError(ErrorKind::Type, name->location, "Constant '" + name->name + "' cannot be reassigned.");
        }

        SemanticBinding* existing = lookupBinding(name->name);
        if (stmt.op != AssignmentOp::Assign && !existing) {
            throw SnakeError(ErrorKind::Name, name->location,
                             "Compound assignment requires an existing variable, but '" + name->name + "' is undefined.");
        }
        const ValueType incoming = infer(*stmt.value, false);
        if (incoming == ValueType::Tuple) {
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             "A tuple can only be returned from a function or destructured.");
        }

        if (!existing) {
            declare(name->name,
                    SemanticBinding{incoming, stmt.isConstant, shapeFromExpr(*stmt.value),
                                    enumTypeFromExpr(*stmt.value)},
                    name->location);
            return;
        }
        if (existing->isConstant || stmt.isConstant) {
            throw SnakeError(ErrorKind::Type, name->location, "Constant '" + name->name + "' cannot be reassigned.");
        }

        const ValueType result = stmt.op == AssignmentOp::Assign
                                     ? incoming
                                     : compoundType(stmt.op, existing->type, incoming, stmt.location);
        if (result != ValueType::None && existing->type != ValueType::None && result != existing->type) {
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             fixedTypeMessage(*stmt.target, existing->type, result));
        }
        const std::string incomingEnum = enumTypeFromExpr(*stmt.value);
        if (stmt.op == AssignmentOp::Assign && existing->type == ValueType::Enum &&
            !existing->nominalType.empty() && !incomingEnum.empty() && existing->nominalType != incomingEnum) {
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             "'" + name->name + "' was defined as enum " + existing->nominalType +
                                 ", but this value belongs to " + incomingEnum + ".");
        }
        if (stmt.op == AssignmentOp::Assign && existing->type == ValueType::Object) {
            existing->objectShape = shapeFromExpr(*stmt.value);
        }
        return;
    }

    const auto* member = dynamic_cast<const MemberExpr*>(stmt.target.get());
    if (!member) {
        throw SnakeError(ErrorKind::Syntax, stmt.location, "This assignment target is not writable.");
    }
    if (stmt.isConstant) {
        throw SnakeError(ErrorKind::Syntax, stmt.location, "const can only declare a named binding.");
    }

    const ValueType objectType = infer(*member->object, false);
    if (objectType != ValueType::Object && objectType != ValueType::None) {
        throw SnakeError(ErrorKind::Type, member->object->location,
                         "Property assignment expects object, got " + typeName(objectType) + ".");
    }

    const ValueType incoming = infer(*stmt.value, false);
    if (incoming == ValueType::Tuple) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         "A tuple can only be returned from a function or destructured.");
    }
    const auto shape = shapeFromExpr(*member->object);
    if (!shape) {
        return;
    }
    const auto found = shape->properties.find(member->member);
    if (found == shape->properties.end()) {
        if (stmt.op != AssignmentOp::Assign) {
            throw SnakeError(ErrorKind::Name, member->location,
                             "Property '" + assignmentTargetName(*stmt.target) +
                                 "' must be assigned before compound assignment.");
        }
        const auto incomingShape = shapeFromExpr(*stmt.value);
        if (wouldCreateShapeCycle(shape, incomingShape)) {
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             "This property assignment would create a cyclic object graph. Snake currently rejects cycles.");
        }
        shape->properties.emplace(member->member,
                                  SemanticBinding{incoming, false, incomingShape,
                                                  enumTypeFromExpr(*stmt.value)});
        return;
    }

    SemanticBinding& property = found->second;
    const ValueType result = stmt.op == AssignmentOp::Assign
                                 ? incoming
                                 : compoundType(stmt.op, property.type, incoming, stmt.location);
    if (result != ValueType::None && property.type != ValueType::None && result != property.type) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         fixedTypeMessage(*stmt.target, property.type, result));
    }
    const std::string incomingEnum = enumTypeFromExpr(*stmt.value);
    if (stmt.op == AssignmentOp::Assign && property.type == ValueType::Enum &&
        !property.nominalType.empty() && !incomingEnum.empty() && property.nominalType != incomingEnum) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         "Property '" + assignmentTargetName(*stmt.target) + "' was defined as enum " +
                             property.nominalType + ", but this value belongs to " + incomingEnum + ".");
    }
    if (stmt.op == AssignmentOp::Assign && property.type == ValueType::Object) {
        const auto incomingShape = shapeFromExpr(*stmt.value);
        if (wouldCreateShapeCycle(shape, incomingShape)) {
            throw SnakeError(ErrorKind::Type, stmt.value->location,
                             "This property assignment would create a cyclic object graph. Snake currently rejects cycles.");
        }
        property.objectShape = incomingShape;
    }
}

void SemanticAnalyzer::analyzeDestructure(const DestructureStmt& stmt) {
    const ValueType incoming = infer(*stmt.value, false);
    if (incoming != ValueType::Tuple) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         "Destructuring expects tuple, got " + typeName(incoming) + ".");
    }

    std::unordered_set<std::string> visiting;
    const auto arity = tupleArity(*stmt.value, visiting);
    if (!arity) {
        throw SnakeError(ErrorKind::Type, stmt.value->location,
                         "Snake could not determine this tuple's arity at check time.");
    }
    if (*arity != stmt.targets.size()) {
        throw SnakeError(ErrorKind::Type, stmt.location,
                         "Tuple destructuring expected " + std::to_string(*arity) +
                             " target(s), but got " + std::to_string(stmt.targets.size()) + ".");
    }

    std::unordered_set<std::string> names;
    for (const auto& target : stmt.targets) {
        if (!names.insert(target.name).second) {
            throw SnakeError(ErrorKind::Name, target.location,
                             "Destructuring target '" + target.name + "' is repeated.");
        }
        if (const auto* existing = lookupBinding(target.name)) {
            if (existing->isConstant) {
                throw SnakeError(ErrorKind::Type, target.location,
                                 "Constant '" + target.name + "' cannot be reassigned.");
            }
        } else {
            declare(target.name, SemanticBinding{ValueType::None, false, nullptr}, target.location);
        }
    }
}

ValueType SemanticAnalyzer::infer(const Expr& expr, bool allowConcat) {
    (void)allowConcat;
    if (const auto* literal = dynamic_cast<const LiteralExpr*>(&expr)) {
        return literal->value.type;
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        return lookup(name->name, name->location);
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        const auto right = infer(*unary->right, false);
        if (unary->op == UnaryOp::Not) {
            return ValueType::Bool;
        }
        if (right != ValueType::Int && right != ValueType::Float && right != ValueType::None) {
            throw SnakeError(ErrorKind::Type, unary->location, "Unary '-' expects int or float.");
        }
        return right;
    }
    if (const auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        return inferBinary(*binary, false);
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        if (const auto* enumName = dynamic_cast<const NameExpr*>(member->object.get())) {
            const auto enumeration = enums_.find(enumName->name);
            if (enumeration != enums_.end()) {
                if (!enumeration->second.contains(member->member)) {
                    std::vector<std::string> members(enumeration->second.begin(), enumeration->second.end());
                    const std::string suggestion = closestName(member->member, members);
                    std::string message = "Enum '" + enumName->name + "' has no member '" + member->member + "'.";
                    if (!suggestion.empty()) {
                        message += "\n\nDid you mean '" + enumName->name + "." + suggestion + "'?";
                    }
                    throw SnakeError(ErrorKind::Name, member->location, message);
                }
                return ValueType::Enum;
            }
        }

        const auto path = pathFromExpr(*member);
        if (path == "math.pi" || path == "math.e") {
            return ValueType::Float;
        }
        if (const auto* namespaceName = dynamic_cast<const NameExpr*>(member->object.get()); namespaceName &&
            (namespaceName->name == "Key" || namespaceName->name == "MouseButton" || namespaceName->name == "GamepadButton")) {
            const auto names = namespaceName->name == "Key" ? engine::keyNames()
                               : namespaceName->name == "MouseButton" ? engine::mouseButtonNames()
                                                                       : engine::gamepadButtonNames();
            if (std::find(names.begin(), names.end(), member->member) == names.end()) {
                const std::string suggestion = closestName(member->member, names);
                std::string message = namespaceName->name + " has no member '" + member->member + "'.";
                if (!suggestion.empty()) message += "\n\nDid you mean '" + namespaceName->name + "." + suggestion + "'?";
                throw SnakeError(ErrorKind::Name, member->location, message);
            }
            return ValueType::Enum;
        }

        const ValueType baseType = infer(*member->object, false);
        if (baseType == ValueType::Error) {
            if (member->member == "message" || member->member == "category" || member->member == "file") {
                return ValueType::Str;
            }
            if (member->member == "line" || member->member == "column") {
                return ValueType::Int;
            }
            const std::vector<std::string> fields = {"message", "category", "file", "line", "column"};
            const std::string suggestion = closestName(member->member, fields);
            std::string message = "Error values have no property '" + member->member + "'.";
            if (!suggestion.empty()) message += "\n\nDid you mean '" + suggestion + "'?";
            throw SnakeError(ErrorKind::Name, member->location, message);
        }
        if (baseType == ValueType::Native) return ValueType::None;
        if (baseType != ValueType::Object && baseType != ValueType::None) {
            throw SnakeError(ErrorKind::Type, member->object->location,
                             "Property access expects object, got " + typeName(baseType) + ".");
        }
        const auto shape = shapeFromExpr(*member->object);
        if (!shape) {
            return ValueType::None;
        }
        const auto found = shape->properties.find(member->member);
        if (found != shape->properties.end()) {
            return found->second.type;
        }
        std::vector<std::string> names;
        for (const auto& [name, binding] : shape->properties) {
            (void)binding;
            names.push_back(name);
        }
        const std::string suggestion = closestName(member->member, names);
        std::string message = "Object has no property '" + member->member + "'.";
        if (!suggestion.empty()) {
            message += "\n\nDid you mean '" + suggestion + "'?";
        }
        throw SnakeError(ErrorKind::Name, member->location, message);
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        return inferCall(*call, false);
    }
    if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(&expr)) {
        throw SnakeError(ErrorKind::Syntax, named->location,
                         "Named argument '" + named->name + "' is only valid in a call that documents it.");
    }
    if (const auto* list = dynamic_cast<const ListExpr*>(&expr)) {
        for (const auto& element : list->elements) {
            if (infer(*element, false) == ValueType::Tuple) {
                throw SnakeError(ErrorKind::Type, element->location,
                                 "A tuple cannot be stored in a list.");
            }
        }
        return ValueType::List;
    }
    if (const auto* object = dynamic_cast<const ObjectExpr*>(&expr)) {
        for (const auto& field : object->fields) {
            if (infer(*field.value, false) == ValueType::Tuple) {
                throw SnakeError(ErrorKind::Type, field.value->location,
                                 "A tuple cannot be stored in an object.");
            }
        }
        return ValueType::Object;
    }
    return ValueType::None;
}

ValueType SemanticAnalyzer::inferCall(const CallExpr& expr, bool allowConcat) {
    (void)allowConcat;
    if (const auto* member = dynamic_cast<const MemberExpr*>(expr.callee.get())) {
        const ValueType receiver = infer(*member->object, false);
        const std::string receiverPath = pathFromExpr(*member->object);
        const auto separator = receiverPath.find('.');
        const std::string receiverRoot = receiverPath.substr(0, separator);
        const bool namespacedCall = isKnownNamespace(receiverRoot) || isConstructor(receiverRoot);
        static const std::unordered_set<std::string> dictionaryMethods = {
            "set", "get", "contains", "remove", "keys", "values"
        };
        if (receiver == ValueType::Dict ||
            (receiver == ValueType::None && dictionaryMethods.contains(member->member) &&
             !namespacedCall)) {
            return inferDictionaryCall(*member, expr);
        }
        if (receiver == ValueType::Native) {
            for (const auto& argument : expr.args) {
                if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(argument.get())) {
                    (void)infer(*named->value, false);
                } else {
                    (void)infer(*argument, false);
                }
            }
            return ValueType::None;
        }
        if (receiver == ValueType::None && !namespacedCall) {
            for (const auto& argument : expr.args) {
                if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(argument.get())) {
                    (void)infer(*named->value, false);
                } else {
                    (void)infer(*argument, false);
                }
            }
            return ValueType::None;
        }
    }
    const auto path = pathFromExpr(*expr.callee);
    if (taskOnlyFunctions_.contains(path) && currentFunction_.empty()) {
        throw SnakeError(ErrorKind::Type, expr.location,
                         "Task-only function '" + path +
                             "' cannot be called from top level; pass it to task.start() or task.supervise().");
    }
    if (path.starts_with("task.")) {
        if (path == "task.start" || path == "task.supervise") {
            const std::size_t expected = path == "task.start" ? 1 : 3;
            if (expr.args.size() != expected) {
                throw SnakeError(ErrorKind::Runtime, expr.location,
                                 path + " expected " + std::to_string(expected) + " argument(s).");
            }
            const ValueType functionType = infer(*expr.args[0], false);
            if (functionType != ValueType::Function) throw SnakeError(ErrorKind::Type, expr.args[0]->location, "task.start expected a function name.");
            if (const auto* name = dynamic_cast<const NameExpr*>(expr.args[0].get())) {
                const auto found = functions_.find(name->name);
                if (found != functions_.end() &&
                    (!found->second->params.empty() || (found->second->returnType != "void" && found->second->returnType != "none"))) {
                    throw SnakeError(ErrorKind::Type, name->location, "Task functions accept no parameters and return void.");
                }
            }
            for (std::size_t i = 1; i < expr.args.size(); ++i) (void)infer(*expr.args[i], false);
            return ValueType::Int;
        }
        if (path == "task.cancel" || path == "task.is_done") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 1 argument.");
            const ValueType handle = infer(*expr.args[0], false);
            if (handle != ValueType::Int && handle != ValueType::Native && handle != ValueType::None) throw SnakeError(ErrorKind::Type, expr.args[0]->location, path + " handle expected int or awaitable.");
            return path == "task.is_done" ? ValueType::Bool : ValueType::None;
        }
        if (path == "task.poll" || path == "task.run" || path == "task.yield") {
            if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 0 arguments.");
            return path == "task.poll" ? ValueType::Bool : ValueType::None;
        }
        if (path == "task.wait") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "task.wait expected 1 argument.");
            const ValueType seconds = infer(*expr.args[0], false);
            if (seconds != ValueType::Int && seconds != ValueType::Float && seconds != ValueType::None) throw SnakeError(ErrorKind::Type, expr.args[0]->location, "task.wait seconds expected int or float.");
            return ValueType::None;
        }
        if (path == "task.await" || path == "task.await_http") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 1 argument.");
            if (currentFunction_.empty()) {
                throw SnakeError(ErrorKind::Type, expr.location,
                                 path + " can only be used inside a function launched as a task.");
            }
            const ValueType handle = infer(*expr.args[0], false);
            if (handle != ValueType::Int && handle != ValueType::Native && handle != ValueType::None) throw SnakeError(ErrorKind::Type, expr.args[0]->location, path + " expected an awaitable handle.");
            return path == "task.await_http" ? ValueType::None : ValueType::None;
        }
        if (path == "task.await_all" || path == "task.await_any") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected 1 argument.");
            if (currentFunction_.empty()) throw SnakeError(ErrorKind::Type, expr.location, path + " can only be used inside a task function.");
            (void)infer(*expr.args[0], false);
            return path == "task.await_all" ? ValueType::List : ValueType::None;
        }
        if (path == "task.sleep") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "task.sleep expected 1 argument.");
            if (currentFunction_.empty()) throw SnakeError(ErrorKind::Type, expr.location, "task.sleep can only be used inside a task function.");
            (void)infer(*expr.args[0], false);
            return ValueType::None;
        }
        if (path == "task.on_cancel") {
            if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "task.on_cancel expected 1 argument.");
            if (currentFunction_.empty()) throw SnakeError(ErrorKind::Type, expr.location, "task.on_cancel can only be used inside a task function.");
            (void)infer(*expr.args[0], false);
            return ValueType::None;
        }
        if (path == "task.worker_count") {
            if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "task.worker_count expected 0 arguments.");
            return ValueType::Int;
        }
        if (path == "task.timer") {
            if (expr.args.empty() || expr.args.size() > 2) {
                throw SnakeError(ErrorKind::Runtime, expr.location,
                                 "task.timer expected seconds and an optional result value.");
            }
            (void)infer(*expr.args[0], false);
            if (expr.args.size() == 2) (void)infer(*expr.args[1], false);
            return ValueType::Native;
        }
        throw SnakeError(ErrorKind::Name, expr.location, "Unknown task function '" + path + "'.");
    }
    if (path == "args.get" || path == "env.get") {
        if (expr.args.empty() || expr.args.size() > 2) {
            throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected a key and optional fallback= value.");
        }
        const ValueType key = infer(*expr.args[0], false);
        const ValueType expected = path == "args.get" ? ValueType::Int : ValueType::Str;
        if (key != expected && key != ValueType::None) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             path + " key expected " + typeName(expected) + ", got " + typeName(key) + ".");
        }
        if (expr.args.size() == 2) {
            const auto* fallback = dynamic_cast<const NamedArgumentExpr*>(expr.args[1].get());
            if (!fallback || fallback->name != "fallback") {
                throw SnakeError(ErrorKind::Syntax, expr.args[1]->location,
                                 path + " accepts its second argument as fallback=.");
            }
            return infer(*fallback->value, false);
        }
        return ValueType::Str;
    }
    if (path == "config.load") {
        if (expr.args.empty() || expr.args.size() > 2) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "config.load expected a path and optional fallback= value.");
        }
        (void)infer(*expr.args[0], false);
        if (expr.args.size() == 2) {
            const auto* fallback = dynamic_cast<const NamedArgumentExpr*>(expr.args[1].get());
            if (!fallback || fallback->name != "fallback") {
                throw SnakeError(ErrorKind::Syntax, expr.args[1]->location,
                                 "config.load accepts its second argument as fallback=.");
            }
            (void)infer(*fallback->value, false);
        }
        return ValueType::Dict;
    }
    if (path == "runtime.on_shutdown" || path == "process.on_signal" || path == "health.set_check") {
        for (const auto& argument : expr.args) (void)infer(*argument, false);
        return ValueType::None;
    }
    if (path == "runtime.shutdown") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "runtime.shutdown expected 0 arguments.");
        return ValueType::None;
    }
    if (path == "health.status") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "health.status expected 0 arguments.");
        return ValueType::Dict;
    }
    if (path == "args.count") {
        if (!expr.args.empty()) throw SnakeError(ErrorKind::Runtime, expr.location, "args.count expected 0 arguments.");
        return ValueType::Int;
    }
    if (path == "env.has") {
        if (expr.args.size() != 1) throw SnakeError(ErrorKind::Runtime, expr.location, "env.has expected 1 argument.");
        const ValueType name = infer(*expr.args[0], false);
        if (name != ValueType::Str && name != ValueType::None) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location, "env.has name expected str.");
        }
        return ValueType::Bool;
    }
    if (path == "combine") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "combine expected 1 argument.");
        }
        (void)infer(*expr.args[0], false);
        return ValueType::Str;
    }
    if (path == "lf") {
        if (expr.args.empty() || expr.args.size() > 4) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "lf expected a type and up to three validation arguments.");
        }
        const auto* name = dynamic_cast<const NameExpr*>(expr.args[0].get());
        if (!name || (name->name != "str" && name->name != "int" && name->name != "float" && name->name != "bool")) {
            throw SnakeError(ErrorKind::Type, expr.location, "lf() expects a type name, such as lf(int).");
        }
        const ValueType target = typeFromName(name->name);
        bool sawRange = false;
        bool sawValidator = false;
        bool sawFallback = false;
        bool sawNamed = false;

        for (std::size_t i = 1; i < expr.args.size(); ++i) {
            if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(expr.args[i].get())) {
                sawNamed = true;
                if (named->name != "fallback") {
                    throw SnakeError(ErrorKind::Name, named->location,
                                     "lf has no named argument '" + named->name + "'. Expected 'fallback'.");
                }
                if (sawFallback) {
                    throw SnakeError(ErrorKind::Syntax, named->location, "lf fallback was provided more than once.");
                }
                const ValueType fallbackType = infer(*named->value, false);
                if (fallbackType != target) {
                    throw SnakeError(ErrorKind::Type, named->value->location,
                                     "lf(" + name->name + ") fallback must be " + name->name + ", but it is " +
                                         typeName(fallbackType) + ".");
                }
                sawFallback = true;
                continue;
            }
            if (sawNamed) {
                throw SnakeError(ErrorKind::Syntax, expr.args[i]->location,
                                 "Positional lf validation arguments must appear before fallback=.");
            }

            if (const auto* range = dynamic_cast<const BinaryExpr*>(expr.args[i].get());
                range && range->op == BinaryOp::Through) {
                if (sawRange) {
                    throw SnakeError(ErrorKind::Syntax, range->location, "lf range was provided more than once.");
                }
                if (target != ValueType::Int && target != ValueType::Float) {
                    throw SnakeError(ErrorKind::Type, range->location,
                                     "lf(" + name->name + ") cannot use a numeric range.");
                }
                const ValueType startType = infer(*range->left, false);
                const ValueType endType = infer(*range->right, false);
                if (startType != target || endType != target) {
                    throw SnakeError(ErrorKind::Type, range->location,
                                     "lf(" + name->name + ") range endpoints must both be " + name->name + ".");
                }
                const auto start = constantNumber(*range->left);
                const auto end = constantNumber(*range->right);
                if (start && end && *start > *end) {
                    throw SnakeError(ErrorKind::Type, range->location,
                                     "lf range start must be at or below its end.");
                }
                sawRange = true;
                continue;
            }

            const auto* validatorName = dynamic_cast<const NameExpr*>(expr.args[i].get());
            const auto validator = validatorName ? functions_.find(validatorName->name) : functions_.end();
            if (!validatorName || validator == functions_.end()) {
                throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                                 "lf validation expects an inclusive range, a validator function, or fallback=.");
            }
            if (sawValidator) {
                throw SnakeError(ErrorKind::Syntax, validatorName->location,
                                 "lf validator was provided more than once.");
            }
            const FunctionStmt& function = *validator->second;
            if (function.params.size() != 1) {
                throw SnakeError(ErrorKind::Type, validatorName->location,
                                 "Validator '" + function.name + "' must accept exactly one parameter.");
            }
            if (function.params[0].typeName != name->name) {
                throw SnakeError(ErrorKind::Type, validatorName->location,
                                 "Validator '" + function.name + "' parameter must be " + name->name +
                                     ", but it is " + function.params[0].typeName + ".");
            }
            if (function.returnType != "bool") {
                throw SnakeError(ErrorKind::Type, validatorName->location,
                                 "Validator '" + function.name + "' must return bool, but it returns " +
                                     function.returnType + ".");
            }
            sawValidator = true;
        }
        return ValueType::LookingFor;
    }
    if (path == "assert") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "assert expected 1 argument.");
        }
        const ValueType condition = infer(*expr.args[0], false);
        if (condition != ValueType::Bool && condition != ValueType::None) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "assert condition expected bool, got " + typeName(condition) + ".");
        }
        return ValueType::None;
    }
    if (path == "assert.raises") {
        if (expr.args.size() != 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "assert.raises expected 1 argument.");
        }
        const ValueType function = infer(*expr.args[0], false);
        if (function != ValueType::Function) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "assert.raises expected a function name, got " + typeName(function) + ".");
        }
        if (const auto* name = dynamic_cast<const NameExpr*>(expr.args[0].get())) {
            const auto found = functions_.find(name->name);
            if (found != functions_.end() && !found->second->params.empty()) {
                throw SnakeError(ErrorKind::Type, name->location,
                                 "assert.raises function '" + name->name + "' must accept no parameters.");
            }
        }
        return ValueType::None;
    }
    if (isConstructor(path)) {
        for (const auto& arg : expr.args) {
            const ValueType argument = infer(*arg, false);
            if (argument == ValueType::Tuple && path != "tuple") {
                throw SnakeError(ErrorKind::Type, arg->location,
                                 "A tuple can only be returned from a function or destructured.");
            }
        }
        if (path == "dict" && !expr.args.empty()) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "dict expected 0 arguments.");
        }
        if (path != "list" && path != "tuple" && path != "dict" && expr.args.size() > 1) {
            throw SnakeError(ErrorKind::Runtime, expr.location, path + " expected at most 1 argument.");
        }
        return typeFromName(path);
    }
    if (const auto found = functions_.find(path); found != functions_.end()) {
        const FunctionStmt& function = *found->second;
        if (expr.args.size() != function.params.size()) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "Function '" + function.name + "' expected " +
                                 std::to_string(function.params.size()) + " argument(s).");
        }
        for (std::size_t i = 0; i < expr.args.size(); ++i) {
            const auto actual = infer(*expr.args[i], false);
            const auto expected = declaredType(function.params[i].typeName);
            if (actual != ValueType::None && actual != expected) {
                throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                                 "Argument '" + function.params[i].name + "' expected " +
                                     function.params[i].typeName + ", got " + typeName(actual) + ".");
            }
            if (expected == ValueType::Enum) {
                const std::string actualEnum = enumTypeFromExpr(*expr.args[i]);
                if (!actualEnum.empty() && actualEnum != function.params[i].typeName) {
                    throw SnakeError(ErrorKind::Type, expr.args[i]->location,
                                     "Argument '" + function.params[i].name + "' expected enum " +
                                         function.params[i].typeName + ", got " + actualEnum + ".");
                }
            }
        }
        return declaredType(function.returnType);
    }
    return typeForBuiltinCall(path, expr);
}

ValueType SemanticAnalyzer::inferDictionaryCall(const MemberExpr& member, const CallExpr& expr) {
    const auto requireCount = [&](std::size_t count) {
        if (expr.args.size() != count) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "dict." + member.member + " expected " + std::to_string(count) + " argument(s).");
        }
    };
    const auto requireKey = [&]() {
        const ValueType key = infer(*expr.args[0], false);
        if (key != ValueType::Str && key != ValueType::None) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "Dictionary keys must be str, got " + typeName(key) + ".");
        }
    };

    if (member.member == "set") {
        requireCount(2);
        requireKey();
        if (infer(*expr.args[1], false) == ValueType::Tuple) {
            throw SnakeError(ErrorKind::Type, expr.args[1]->location,
                             "A tuple cannot be stored in a dictionary.");
        }
        return ValueType::None;
    }
    if (member.member == "get") {
        if (expr.args.empty() || expr.args.size() > 2) {
            throw SnakeError(ErrorKind::Runtime, expr.location,
                             "dict.get expected a key and optional fallback= value.");
        }
        requireKey();
        if (expr.args.size() == 2) {
            const auto* fallback = dynamic_cast<const NamedArgumentExpr*>(expr.args[1].get());
            if (!fallback || fallback->name != "fallback") {
                throw SnakeError(ErrorKind::Syntax, expr.args[1]->location,
                                 "dict.get accepts its second argument as fallback=.");
            }
            return infer(*fallback->value, false);
        }
        return ValueType::None;
    }
    if (member.member == "contains" || member.member == "remove") {
        requireCount(1);
        requireKey();
        return ValueType::Bool;
    }
    if (member.member == "keys" || member.member == "values") {
        requireCount(0);
        return ValueType::List;
    }
    const std::vector<std::string> methods = {"set", "get", "contains", "remove", "keys", "values"};
    const std::string suggestion = closestName(member.member, methods);
    std::string message = "Dictionary has no method '" + member.member + "'.";
    if (!suggestion.empty()) message += "\n\nDid you mean '" + suggestion + "'?";
    throw SnakeError(ErrorKind::Name, member.location, message);
}

ValueType SemanticAnalyzer::inferBinary(const BinaryExpr& expr, bool allowConcat) {
    (void)allowConcat;
    const auto left = infer(*expr.left, false);
    const auto right = infer(*expr.right, false);
    switch (expr.op) {
    case BinaryOp::Add:
    case BinaryOp::Subtract:
    case BinaryOp::Multiply:
        if (left == ValueType::Float || right == ValueType::Float) {
            if ((left == ValueType::Int || left == ValueType::Float || left == ValueType::None) &&
                (right == ValueType::Int || right == ValueType::Float || right == ValueType::None)) {
                return ValueType::Float;
            }
        }
        if (left == ValueType::Int && right == ValueType::Int) return ValueType::Int;
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        throw SnakeError(ErrorKind::Type, expr.location, "Arithmetic expects numeric values.");
    case BinaryOp::Divide:
        if ((left == ValueType::Int || left == ValueType::Float || left == ValueType::None) &&
            (right == ValueType::Int || right == ValueType::Float || right == ValueType::None)) {
            return left == ValueType::None || right == ValueType::None ? ValueType::None : ValueType::Float;
        }
        throw SnakeError(ErrorKind::Type, expr.location, "Division expects numeric values.");
    case BinaryOp::Modulo:
        if (left == ValueType::Int && right == ValueType::Int) return ValueType::Int;
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        throw SnakeError(ErrorKind::Type, expr.location, "'%' expects int values.");
    case BinaryOp::Equal:
    case BinaryOp::NotEqual:
        if ((left == ValueType::Enum) != (right == ValueType::Enum)) {
            throw SnakeError(ErrorKind::Type, expr.location, "Enum values can only be compared with enum values.");
        }
        if (left == ValueType::Enum && right == ValueType::Enum) {
            const std::string leftEnum = enumTypeFromExpr(*expr.left);
            const std::string rightEnum = enumTypeFromExpr(*expr.right);
            if (!leftEnum.empty() && !rightEnum.empty() && leftEnum != rightEnum) {
                throw SnakeError(ErrorKind::Type, expr.location,
                                 "Enum values from " + leftEnum + " and " + rightEnum + " cannot be compared.");
            }
        }
        return ValueType::Bool;
    case BinaryOp::Less:
    case BinaryOp::LessEqual:
    case BinaryOp::Greater:
    case BinaryOp::GreaterEqual:
        if ((left == ValueType::Int || left == ValueType::Float || left == ValueType::None) &&
            (right == ValueType::Int || right == ValueType::Float || right == ValueType::None)) {
            return ValueType::Bool;
        }
        throw SnakeError(ErrorKind::Type, expr.location, "Ordered comparison expects numeric values.");
    case BinaryOp::And:
    case BinaryOp::Or:
        return ValueType::Bool;
    case BinaryOp::Concat:
        return ValueType::Str;
    case BinaryOp::Through:
        if ((left != ValueType::Int && left != ValueType::Float) ||
            (right != ValueType::Int && right != ValueType::Float)) {
            throw SnakeError(ErrorKind::Type, expr.location, "'t' ranges expect numeric values.");
        }
        return ValueType::Range;
    }
    return ValueType::None;
}

ValueType SemanticAnalyzer::compoundType(AssignmentOp op, ValueType left, ValueType right,
                                         const SourceLocation& location) {
    BinaryOp binary = BinaryOp::Add;
    switch (op) {
    case AssignmentOp::Add: binary = BinaryOp::Add; break;
    case AssignmentOp::Subtract: binary = BinaryOp::Subtract; break;
    case AssignmentOp::Multiply: binary = BinaryOp::Multiply; break;
    case AssignmentOp::Divide: binary = BinaryOp::Divide; break;
    case AssignmentOp::Modulo: binary = BinaryOp::Modulo; break;
    case AssignmentOp::Assign: return right;
    }

    if (binary == BinaryOp::Modulo) {
        if (left == ValueType::Int && right == ValueType::Int) return ValueType::Int;
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        throw SnakeError(ErrorKind::Type, location, "'%=' expects int values.");
    }
    if (binary == BinaryOp::Divide) {
        if ((left == ValueType::Int || left == ValueType::Float || left == ValueType::None) &&
            (right == ValueType::Int || right == ValueType::Float || right == ValueType::None)) {
            return left == ValueType::None || right == ValueType::None ? ValueType::None : ValueType::Float;
        }
        throw SnakeError(ErrorKind::Type, location, "'/=' expects numeric values.");
    }
    if ((left == ValueType::Int || left == ValueType::Float || left == ValueType::None) &&
        (right == ValueType::Int || right == ValueType::Float || right == ValueType::None)) {
        if (left == ValueType::None || right == ValueType::None) return ValueType::None;
        return left == ValueType::Float || right == ValueType::Float ? ValueType::Float : ValueType::Int;
    }
    throw SnakeError(ErrorKind::Type, location, "Compound arithmetic expects numeric values.");
}

ValueType SemanticAnalyzer::declaredType(const std::string& name) const {
    return enums_.contains(name) ? ValueType::Enum : typeFromName(name);
}

std::string SemanticAnalyzer::enumTypeFromExpr(const Expr& expr) const {
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        if (const auto* binding = lookupBinding(name->name)) {
            return binding->nominalType;
        }
        return {};
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        if (const auto* enumName = dynamic_cast<const NameExpr*>(member->object.get());
            enumName && enums_.contains(enumName->name)) {
            return enumName->name;
        }
        if (const auto* property = propertyBinding(*member)) {
            return property->nominalType;
        }
        return {};
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        const auto function = functions_.find(pathFromExpr(*call->callee));
        if (function != functions_.end() && enums_.contains(function->second->returnType)) {
            return function->second->returnType;
        }
    }
    return {};
}

std::shared_ptr<ObjectShape> SemanticAnalyzer::shapeFromExpr(const Expr& expr) {
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        if (auto* binding = lookupBinding(name->name)) {
            return binding->objectShape;
        }
        return nullptr;
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        const auto base = shapeFromExpr(*member->object);
        if (!base) return nullptr;
        const auto found = base->properties.find(member->member);
        return found == base->properties.end() ? nullptr : found->second.objectShape;
    }
    if (const auto* object = dynamic_cast<const ObjectExpr*>(&expr)) {
        auto shape = std::make_shared<ObjectShape>();
        for (const auto& field : object->fields) {
            shape->properties[field.key] = SemanticBinding{infer(*field.value, false), false,
                                                           shapeFromExpr(*field.value),
                                                           enumTypeFromExpr(*field.value)};
        }
        return shape;
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(&expr)) {
        if (pathFromExpr(*call->callee) == "object") {
            if (call->args.size() == 1) {
                return shapeFromExpr(*call->args[0]);
            }
            return std::make_shared<ObjectShape>();
        }
    }
    return nullptr;
}

SemanticBinding* SemanticAnalyzer::propertyBinding(const MemberExpr& member, bool requireExisting) {
    const auto shape = shapeFromExpr(*member.object);
    if (!shape) return nullptr;
    const auto found = shape->properties.find(member.member);
    if (found != shape->properties.end()) return &found->second;
    if (requireExisting) {
        throw SnakeError(ErrorKind::Name, member.location, "Object has no property '" + member.member + "'.");
    }
    return nullptr;
}

const SemanticBinding* SemanticAnalyzer::propertyBinding(const MemberExpr& member) const {
    const auto* name = dynamic_cast<const NameExpr*>(member.object.get());
    if (!name) return nullptr;
    const auto* binding = lookupBinding(name->name);
    if (!binding || !binding->objectShape) return nullptr;
    const auto found = binding->objectShape->properties.find(member.member);
    return found == binding->objectShape->properties.end() ? nullptr : &found->second;
}

ValueType SemanticAnalyzer::typeForBuiltinCall(const std::string& path, const CallExpr& expr) {
    if (headless_ && (path.starts_with("render2d.") || path.starts_with("render3d."))) {
        throw SnakeError(ErrorKind::Type, expr.location,
                         "Visual function '" + path + "' is unavailable in headless mode.");
    }
    if (headless_ && path.starts_with("audio.") && !allowHeadlessAudio_) {
        throw SnakeError(ErrorKind::Type, expr.location,
                         "Audio function '" + path + "' requires --allow-headless-audio in headless mode.");
    }
    static const std::unordered_map<std::string, ValueType> returns = {
        {"console.print", ValueType::None}, {"console.warn", ValueType::None}, {"console.error", ValueType::None},
        {"console.clear", ValueType::None}, {"file.exists", ValueType::Bool}, {"file.read", ValueType::Str},
        {"str.len", ValueType::Int}, {"str.upper", ValueType::Str}, {"str.lower", ValueType::Str},
        {"str.trim", ValueType::Str}, {"str.split", ValueType::List}, {"str.contains", ValueType::Bool},
        {"str.replace", ValueType::Str}, {"str.slice", ValueType::Str}, {"str.index_of", ValueType::Int},
        {"list.append", ValueType::None}, {"list.remove", ValueType::Bool}, {"list.insert", ValueType::None},
        {"list.length", ValueType::Int}, {"list.contains", ValueType::Bool}, {"list.sort", ValueType::None},
        {"list.reverse", ValueType::None}, {"list.slice", ValueType::List},
        {"file.write", ValueType::Bool}, {"file.append", ValueType::Bool}, {"file.delete", ValueType::Bool},
        {"math.abs", ValueType::Float}, {"math.min", ValueType::Float}, {"math.max", ValueType::Float},
        {"math.round", ValueType::Int}, {"math.floor", ValueType::Int}, {"math.ceil", ValueType::Int},
        {"math.sqrt", ValueType::Float}, {"math.power", ValueType::Float}, {"math.pow", ValueType::Float},
        {"math.clamp", ValueType::Float}, {"math.sin", ValueType::Float},
        {"math.cos", ValueType::Float}, {"math.tan", ValueType::Float}, {"cpu.random.number", ValueType::Int},
        {"cpu.random.float", ValueType::Float}, {"cpu.random.bool", ValueType::Bool}, {"time.wait", ValueType::None},
        {"time.now", ValueType::Float}, {"time.millis", ValueType::Int}, {"time.dt", ValueType::Float},
        {"time.set_max_delta", ValueType::None}, {"system.os", ValueType::Str},
        {"audio.beep", ValueType::None}, {"audio.load_sound", ValueType::Int}, {"audio.load_music", ValueType::Int},
        {"audio.play", ValueType::None}, {"audio.play_music", ValueType::None}, {"audio.set_volume", ValueType::None},
        {"audio.stop", ValueType::None}, {"audio.pause", ValueType::None}, {"audio.resume", ValueType::None},
        {"input.keyDown", ValueType::Bool}, {"input.mouseX", ValueType::Float}, {"input.mouseY", ValueType::Float},
        {"input.mouseDown", ValueType::Bool}, {"input.is_key_down", ValueType::Bool},
        {"input.was_key_pressed", ValueType::Bool}, {"input.was_key_released", ValueType::Bool},
        {"input.mouse_x", ValueType::Float}, {"input.mouse_y", ValueType::Float}, {"input.mouse_position", ValueType::List},
        {"input.is_mouse_down", ValueType::Bool}, {"input.was_mouse_pressed", ValueType::Bool},
        {"input.was_mouse_released", ValueType::Bool}, {"input.mouse_wheel", ValueType::Float},
        {"input.is_gamepad_connected", ValueType::Bool}, {"input.is_button_down", ValueType::Bool},
        {"input.was_button_pressed", ValueType::Bool}, {"input.was_button_released", ValueType::Bool},
        {"input.left_stick", ValueType::List}, {"input.right_stick", ValueType::List},
        {"input.left_trigger", ValueType::Float}, {"input.right_trigger", ValueType::Float},
        {"input.set_gamepad_deadzone", ValueType::None},
        {"render2d.open", ValueType::Bool}, {"render2d.title", ValueType::None},
        {"render2d.clear", ValueType::None}, {"render2d.rectangle", ValueType::None}, {"render2d.circle", ValueType::None},
        {"render2d.line", ValueType::None}, {"render2d.triangle", ValueType::None}, {"render2d.text", ValueType::None},
        {"render2d.loadImage", ValueType::Int}, {"render2d.drawImage", ValueType::None},
        {"render2d.load_texture", ValueType::Int}, {"render2d.draw_sprite", ValueType::None},
        {"render2d.load_font", ValueType::Int}, {"render2d.draw_text", ValueType::None},
        {"render2d.measure_text", ValueType::List}, {"render2d.rectangles_overlap", ValueType::Bool},
        {"render2d.circle_overlap", ValueType::Bool}, {"render2d.present", ValueType::None},
        {"render2d.isOpen", ValueType::Bool}, {"render2d.closeRequested", ValueType::Bool}, {"render2d.close", ValueType::None},
        {"render2d.keyDown", ValueType::Bool}, {"render2d.mouseX", ValueType::Float}, {"render2d.mouseY", ValueType::Float},
        {"render2d.mouseDown", ValueType::Bool}, {"render2d.deltaTime", ValueType::Float},
        {"render3d.open", ValueType::Bool}, {"render3d.createScene", ValueType::Bool}, {"render3d.createCamera", ValueType::Int},
        {"render3d.createCube", ValueType::Int}, {"render3d.load_mesh", ValueType::Int},
        {"render3d.create_model", ValueType::Int}, {"render3d.setPosition", ValueType::None}, {"render3d.setRotation", ValueType::None},
        {"render3d.setScale", ValueType::None}, {"render3d.setMaterialColor", ValueType::None},
        {"render3d.setDirectionalLight", ValueType::None}, {"render3d.render", ValueType::None},
        {"render3d.isOpen", ValueType::Bool}, {"render3d.closeRequested", ValueType::Bool}, {"render3d.close", ValueType::None},
        {"render3d.keyDown", ValueType::Bool}, {"render3d.mouseX", ValueType::Float}, {"render3d.mouseY", ValueType::Float},
        {"render3d.deltaTime", ValueType::Float},
        {"json.parse", ValueType::None}, {"json.stringify", ValueType::Str},
        {"dict.from_object", ValueType::Dict}, {"object.from_dict", ValueType::Object},
        {"net.http.get", ValueType::Object}, {"net.http.post", ValueType::Object},
        {"net.http.request", ValueType::Native},
        {"net.http.start_get", ValueType::Native}, {"net.http.start_post", ValueType::Native},
        {"net.http.start_put", ValueType::Native}, {"net.http.start_patch", ValueType::Native},
        {"net.http.start_delete", ValueType::Native},
        {"net.http.is_done", ValueType::Bool}, {"net.http.result", ValueType::Object},
        {"net.http.cancel", ValueType::None}, {"net.http.mock", ValueType::None},
        {"net.http.start_get_stream", ValueType::Native},
        {"net.url.build", ValueType::Str},
        {"sqlite.open", ValueType::Native}, {"storage.kv_open", ValueType::Native},
        {"storage.json_file", ValueType::Native}, {"cache.create", ValueType::Native},
        {"discord.client", ValueType::Native}, {"discord.mock_client", ValueType::Native},
        {"discord.command_router", ValueType::Native}, {"discord.guild_config", ValueType::Native},
        {"discord.webhook.send", ValueType::Native},
        {"discord.verify_interaction", ValueType::Bool},
        {"config.load", ValueType::Dict}, {"runtime.on_shutdown", ValueType::None},
        {"runtime.shutdown", ValueType::None}, {"process.on_signal", ValueType::None},
        {"health.set_check", ValueType::None}, {"health.status", ValueType::Dict},
        {"log.set_level", ValueType::None}, {"log.set_format", ValueType::None},
        {"log.debug", ValueType::None}, {"log.info", ValueType::None},
        {"log.warn", ValueType::None}, {"log.error", ValueType::None},
        {"metrics.increment", ValueType::None}, {"metrics.gauge", ValueType::None},
        {"metrics.snapshot", ValueType::Dict}, {"process.pid", ValueType::Int},
        {"process.uptime", ValueType::Float},
        {"http_server.create", ValueType::Native}, {"http_server.response", ValueType::Native},
        {"http_server.text_response", ValueType::Native},
        {"http_server.json_response", ValueType::Native}, {"http_server.stream_response", ValueType::Native},
        {"events.on", ValueType::None}, {"events.emit", ValueType::Int},
        {"scheduler.every", ValueType::Int}, {"scheduler.cron", ValueType::Int},
        {"scheduler.cancel", ValueType::Bool}, {"scheduler.clear", ValueType::None},
        {"net.websocket.connect", ValueType::Int}, {"net.websocket.is_open", ValueType::Bool},
        {"net.websocket.start_connect", ValueType::Native},
        {"net.websocket.send_text", ValueType::None}, {"net.websocket.send_binary", ValueType::None},
        {"net.websocket.receive", ValueType::Object}, {"net.websocket.close", ValueType::None},
        {"fail", ValueType::None},
    };

    if (path == "console.input") {
        if (expr.args.size() != 2) {
            throw SnakeError(ErrorKind::Runtime, expr.location, "console.input expected 2 arguments.");
        }
        const ValueType promptType = infer(*expr.args[0], false);
        if (promptType != ValueType::Str && promptType != ValueType::None) {
            throw SnakeError(ErrorKind::Type, expr.args[0]->location,
                             "console.input prompt expected str, got " + typeName(promptType) + ".");
        }
        (void)infer(*expr.args[1], false);
        if (expr.args.size() == 2) {
            const auto* lfCall = dynamic_cast<const CallExpr*>(expr.args[1].get());
            if (lfCall && pathFromExpr(*lfCall->callee) == "lf" && !lfCall->args.empty()) {
                if (const auto* name = dynamic_cast<const NameExpr*>(lfCall->args[0].get())) {
                    return typeFromName(name->name);
                }
            }
        }
        return ValueType::None;
    }

    for (const auto& arg : expr.args) {
        if (const auto* named = dynamic_cast<const NamedArgumentExpr*>(arg.get())) {
            if ((path == "audio.play" || path == "audio.play_music") && named->name == "loop") {
                const auto type = infer(*named->value, false);
                if (type != ValueType::Bool && type != ValueType::None) {
                    throw SnakeError(ErrorKind::Type, named->location, "Named argument loop expected bool.");
                }
                continue;
            }
        }
        if (infer(*arg, false) == ValueType::Tuple) {
            throw SnakeError(ErrorKind::Type, arg->location,
                             "A tuple can only be returned from a function or destructured.");
        }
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
    const std::string suggestion = closestName(misspelled, visibleNames());
    std::string message = "Unknown function '" + path + "'.";
    if (!suggestion.empty()) {
        message += "\n\nDid you mean '" + suggestion + "'?";
    }
    throw SnakeError(ErrorKind::Name, expr.location, message);
}

bool SemanticAnalyzer::isKnownNamespace(const std::string& name) const {
    static const std::unordered_set<std::string> names = {
        "console", "cpu", "math", "file", "time", "system", "input", "audio", "render2d", "render3d", "json", "net", "task", "args", "env", "assert",
        "sqlite", "storage", "cache", "discord", "config", "log", "runtime", "health",
        "metrics", "process", "http_server", "events", "scheduler",
        "Key", "MouseButton", "GamepadButton"
    };
    return names.contains(name);
}

bool SemanticAnalyzer::isConstructor(const std::string& name) const {
    return name == "bool" || name == "int" || name == "float" || name == "str" || name == "list" ||
           name == "dict" || name == "tuple" || name == "object";
}

bool SemanticAnalyzer::isTypeName(const std::string& name) const {
    return isConstructor(name) || name == "void" || name == "none" || name == "error" ||
           name == "native" || enums_.contains(name);
}

std::optional<std::size_t> SemanticAnalyzer::tupleArity(
    const Expr& expr, std::unordered_set<std::string>& visiting) const {
    const auto* call = dynamic_cast<const CallExpr*>(&expr);
    if (!call) return std::nullopt;
    const std::string path = pathFromExpr(*call->callee);
    if (path == "tuple") return call->args.size();

    const auto function = functions_.find(path);
    if (function == functions_.end() || function->second->returnType != "tuple") return std::nullopt;
    if (!visiting.insert(path).second) return std::nullopt;
    std::vector<std::size_t> arities;
    bool unknown = false;
    collectTupleReturnArities(function->second->body, arities, unknown, visiting);
    visiting.erase(path);
    if (unknown || arities.empty()) return std::nullopt;
    if (std::any_of(arities.begin(), arities.end(), [&](std::size_t value) { return value != arities.front(); })) {
        throw SnakeError(ErrorKind::Type, function->second->location,
                         "Function '" + path + "' returns tuples with inconsistent arity.");
    }
    return arities.front();
}

void SemanticAnalyzer::collectTupleReturnArities(
    const Block& block, std::vector<std::size_t>& arities, bool& unknown,
    std::unordered_set<std::string>& visiting) const {
    for (const auto& statement : block.statements) {
        if (const auto* returned = dynamic_cast<const ReturnStmt*>(statement.get())) {
            if (!returned->value) {
                unknown = true;
            } else if (const auto arity = tupleArity(*returned->value, visiting)) {
                arities.push_back(*arity);
            } else {
                unknown = true;
            }
        } else if (const auto* branch = dynamic_cast<const IfStmt*>(statement.get())) {
            for (const auto& item : branch->branches) {
                collectTupleReturnArities(item.body, arities, unknown, visiting);
            }
            if (branch->elseBody) collectTupleReturnArities(*branch->elseBody, arities, unknown, visiting);
        } else if (const auto* loop = dynamic_cast<const WhileStmt*>(statement.get())) {
            collectTupleReturnArities(loop->body, arities, unknown, visiting);
        } else if (const auto* loop = dynamic_cast<const ForStmt*>(statement.get())) {
            collectTupleReturnArities(loop->body, arities, unknown, visiting);
        } else if (const auto* handler = dynamic_cast<const TryCatchStmt*>(statement.get())) {
            collectTupleReturnArities(handler->tryBody, arities, unknown, visiting);
            collectTupleReturnArities(handler->catchBody, arities, unknown, visiting);
        }
    }
}

} // namespace snake
