#include "builtins/Builtins.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "rendering2d/Render2D.h"
#include "rendering3d/Render3D.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <random>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace snake {

static std::mt19937_64& rng() {
    static std::mt19937_64 generator{std::random_device{}()};
    return generator;
}

const Value& requireArg(const std::vector<Value>& args, std::size_t index, const SourceLocation& location, const std::string& functionName) {
    if (index >= args.size()) {
        throw SnakeError(ErrorKind::Runtime, location, functionName + " expected more arguments.");
    }
    return args[index];
}

void requireArity(const std::vector<Value>& args, std::size_t count, const SourceLocation& location, const std::string& functionName) {
    if (args.size() != count) {
        throw SnakeError(ErrorKind::Runtime, location,
                         functionName + " expected " + std::to_string(count) + " argument(s), but got " + std::to_string(args.size()) + ".");
    }
}

void requireArityRange(const std::vector<Value>& args, std::size_t min, std::size_t max, const SourceLocation& location, const std::string& functionName) {
    if (args.size() < min || args.size() > max) {
        throw SnakeError(ErrorKind::Runtime, location,
                         functionName + " expected between " + std::to_string(min) + " and " + std::to_string(max) +
                             " arguments, but got " + std::to_string(args.size()) + ".");
    }
}

std::string requireString(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location, context + " expected str, got " + value.typeName() + ".");
    }
    return std::get<std::string>(value.data);
}

std::int64_t requireInt(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Int) {
        throw SnakeError(ErrorKind::Type, location, context + " expected int, got " + value.typeName() + ".");
    }
    return std::get<std::int64_t>(value.data);
}

double requireNumber(const Value& value, const SourceLocation& location, const std::string& context) {
    if (!value.isNumeric()) {
        throw SnakeError(ErrorKind::Type, location, context + " expected int or float, got " + value.typeName() + ".");
    }
    return numericAsDouble(value);
}

bool requireBool(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Bool) {
        throw SnakeError(ErrorKind::Type, location, context + " expected bool, got " + value.typeName() + ".");
    }
    return std::get<bool>(value.data);
}

static void assertColor(std::int64_t value, const SourceLocation& location, const std::string& channel) {
    if (value < 0 || value > 255) {
        throw SnakeError(ErrorKind::Runtime, location, channel + " colour channel must be from 0 through 255.");
    }
}

static std::filesystem::path safePath(const Value& value, const SourceLocation& location, const std::string& context) {
    const std::string text = requireString(value, location, context);
    if (text.empty()) {
        throw SnakeError(ErrorKind::Runtime, location, context + " received an empty path.");
    }
    return std::filesystem::path(text);
}

static Value builtinConsoleInput(Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
    requireArity(args, 2, location, "console.input");
    const std::string prompt = requireString(args[0], location, "console.input prompt");
    if (args[1].type != ValueType::LookingFor) {
        throw SnakeError(ErrorKind::Type, location, "console.input second argument must be lf(type).");
    }
    const auto target = std::get<LookingForValue>(args[1].data).target;
    while (true) {
        interpreter.output() << prompt << ": " << std::flush;
        std::string line;
        if (!std::getline(interpreter.input(), line)) {
            throw SnakeError(ErrorKind::Runtime, location, "Input ended before a value was entered.");
        }
        try {
            switch (target) {
            case ValueType::Str:
                return Value::string(line);
            case ValueType::Int: {
                std::size_t used = 0;
                long long value = std::stoll(line, &used);
                if (used != line.size()) throw std::invalid_argument("trailing");
                return Value::integer(value);
            }
            case ValueType::Float: {
                std::size_t used = 0;
                double value = std::stod(line, &used);
                if (used != line.size()) throw std::invalid_argument("trailing");
                return Value::floating(value);
            }
            case ValueType::Bool:
                if (line == "true") return Value::boolean(true);
                if (line == "false") return Value::boolean(false);
                throw std::invalid_argument("bool");
            default:
                throw SnakeError(ErrorKind::Type, location, "console.input supports lf(str), lf(int), lf(float), and lf(bool).");
            }
        } catch (const SnakeError&) {
            throw;
        } catch (const std::exception&) {
            interpreter.output() << "Snake expected an " << typeName(target) << ". Please enter ";
            if (target == ValueType::Int) {
                interpreter.output() << "a whole number.";
            } else if (target == ValueType::Float) {
                interpreter.output() << "a number.";
            } else if (target == ValueType::Bool) {
                interpreter.output() << "true or false.";
            } else {
                interpreter.output() << "a valid value.";
            }
            interpreter.output() << "\n";
        }
    }
}

BuiltinRegistry::BuiltinRegistry() {
    registerConstant("math.pi", Value::floating(std::numbers::pi));

    registerFunction("console.print", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.print");
        interpreter.output() << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.warn", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.warn");
        interpreter.errors() << "warning: " << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.error", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.error");
        interpreter.errors() << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.clear", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "console.clear");
#ifdef _WIN32
        std::system("cls");
#else
        std::cout << "\033[2J\033[H";
#endif
        return Value::none();
    });
    registerFunction("console.input", builtinConsoleInput);

    registerFunction("file.exists", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.exists");
        std::error_code ec;
        return Value::boolean(std::filesystem::exists(safePath(args[0], location, "file.exists path"), ec) && !ec);
    });
    registerFunction("file.read", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.read");
        const auto path = safePath(args[0], location, "file.read path");
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            throw SnakeError(ErrorKind::Runtime, location, "Could not read file '" + path.string() + "'.");
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return Value::string(buffer.str());
    });
    registerFunction("file.write", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "file.write");
        const auto path = safePath(args[0], location, "file.write path");
        const auto content = requireString(args[1], location, "file.write content");
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw SnakeError(ErrorKind::Runtime, location, "Could not write file '" + path.string() + "'.");
        }
        out << content;
        return Value::boolean(true);
    });
    registerFunction("file.append", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "file.append");
        const auto path = safePath(args[0], location, "file.append path");
        const auto content = requireString(args[1], location, "file.append content");
        std::ofstream out(path, std::ios::binary | std::ios::app);
        if (!out) {
            throw SnakeError(ErrorKind::Runtime, location, "Could not append to file '" + path.string() + "'.");
        }
        out << content;
        return Value::boolean(true);
    });
    registerFunction("file.delete", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.delete");
        const auto path = safePath(args[0], location, "file.delete path");
        std::error_code ec;
        const bool removed = std::filesystem::remove(path, ec);
        if (ec) {
            throw SnakeError(ErrorKind::Runtime, location, "Could not delete file '" + path.string() + "'.");
        }
        return Value::boolean(removed);
    });

    registerFunction("math.abs", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.abs");
        if (args[0].type == ValueType::Int) return Value::integer(std::llabs(std::get<std::int64_t>(args[0].data)));
        return Value::floating(std::fabs(requireNumber(args[0], location, "math.abs")));
    });
    registerFunction("math.min", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.min");
        const double value = std::min(requireNumber(args[0], location, "math.min"), requireNumber(args[1], location, "math.min"));
        return args[0].type == ValueType::Int && args[1].type == ValueType::Int ? Value::integer(static_cast<std::int64_t>(value)) : Value::floating(value);
    });
    registerFunction("math.max", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.max");
        const double value = std::max(requireNumber(args[0], location, "math.max"), requireNumber(args[1], location, "math.max"));
        return args[0].type == ValueType::Int && args[1].type == ValueType::Int ? Value::integer(static_cast<std::int64_t>(value)) : Value::floating(value);
    });
    registerFunction("math.round", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.round");
        return Value::integer(static_cast<std::int64_t>(std::llround(requireNumber(args[0], location, "math.round"))));
    });
    registerFunction("math.floor", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.floor");
        return Value::integer(static_cast<std::int64_t>(std::floor(requireNumber(args[0], location, "math.floor"))));
    });
    registerFunction("math.ceil", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.ceil");
        return Value::integer(static_cast<std::int64_t>(std::ceil(requireNumber(args[0], location, "math.ceil"))));
    });
    registerFunction("math.sqrt", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.sqrt");
        const double value = requireNumber(args[0], location, "math.sqrt");
        if (value < 0) throw SnakeError(ErrorKind::Runtime, location, "math.sqrt cannot take a negative value.");
        return Value::floating(std::sqrt(value));
    });
    registerFunction("math.power", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.power");
        return Value::floating(std::pow(requireNumber(args[0], location, "math.power"), requireNumber(args[1], location, "math.power")));
    });
    registerFunction("math.sin", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.sin");
        return Value::floating(std::sin(requireNumber(args[0], location, "math.sin")));
    });
    registerFunction("math.cos", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.cos");
        return Value::floating(std::cos(requireNumber(args[0], location, "math.cos")));
    });
    registerFunction("math.tan", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.tan");
        return Value::floating(std::tan(requireNumber(args[0], location, "math.tan")));
    });

    registerFunction("cpu.random.number", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "cpu.random.number");
        if (args[0].type != ValueType::Range) {
            throw SnakeError(ErrorKind::Type, location, "cpu.random.number expects an inclusive range like 1 t 10.");
        }
        const auto range = std::get<RangeValue>(args[0].data);
        if (range.start > range.end) {
            throw SnakeError(ErrorKind::Runtime, location, "cpu.random.number range start is greater than the end.");
        }
        std::uniform_int_distribution<std::int64_t> distribution(range.start, range.end);
        return Value::integer(distribution(rng()));
    });
    registerFunction("cpu.random.float", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "cpu.random.float");
        const double start = requireNumber(args[0], location, "cpu.random.float start");
        const double end = requireNumber(args[1], location, "cpu.random.float end");
        if (start > end) {
            throw SnakeError(ErrorKind::Runtime, location, "cpu.random.float range start is greater than the end.");
        }
        std::uniform_real_distribution<double> distribution(start, end);
        return Value::floating(distribution(rng()));
    });
    registerFunction("cpu.random.bool", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "cpu.random.bool");
        std::bernoulli_distribution distribution(0.5);
        return Value::boolean(distribution(rng()));
    });

    registerFunction("time.wait", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "time.wait");
        const double seconds = requireNumber(args[0], location, "time.wait");
        if (seconds < 0) {
            throw SnakeError(ErrorKind::Runtime, location, "time.wait cannot wait a negative number of seconds.");
        }
        std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
        return Value::none();
    });
    registerFunction("time.now", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "time.now");
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        return Value::floating(std::chrono::duration<double>(now).count());
    });
    registerFunction("time.millis", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "time.millis");
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return Value::integer(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    });

    registerFunction("system.os", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "system.os");
#ifdef _WIN32
        return Value::string("windows");
#else
        return Value::string("unknown");
#endif
    });

    registerFunction("audio.beep", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "audio.beep");
        const auto frequency = requireInt(args[0], location, "audio.beep frequency");
        const double seconds = requireNumber(args[1], location, "audio.beep seconds");
        if (frequency < 37 || frequency > 32767) {
            throw SnakeError(ErrorKind::Runtime, location, "audio.beep frequency must be from 37 through 32767 Hz.");
        }
        if (seconds < 0.0) {
            throw SnakeError(ErrorKind::Runtime, location, "audio.beep duration cannot be negative.");
        }
#ifdef _WIN32
        Beep(static_cast<DWORD>(frequency), static_cast<DWORD>(seconds * 1000.0));
#else
        (void)frequency;
        (void)seconds;
#endif
        return Value::none();
    });

    registerFunction("input.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.keyDown");
        return Value::boolean(render2d::keyDown(requireString(args[0], location, "input.keyDown key")) ||
                              render3d::keyDown(requireString(args[0], location, "input.keyDown key")));
    });
    registerFunction("input.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouseX");
        return Value::floating(render2d::mouseX());
    });
    registerFunction("input.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouseY");
        return Value::floating(render2d::mouseY());
    });
    registerFunction("input.mouseDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.mouseDown");
        return Value::boolean(render2d::mouseDown(requireInt(args[0], location, "input.mouseDown button")));
    });

    registerFunction("render2d.open", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.open");
        return Value::boolean(render2d::open(requireInt(args[0], location, "render2d.open width"),
                                             requireInt(args[1], location, "render2d.open height"),
                                             requireString(args[2], location, "render2d.open title")));
    });
    registerFunction("render2d.title", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.title");
        render2d::setTitle(requireString(args[0], location, "render2d.title"));
        return Value::none();
    });
    registerFunction("render2d.clear", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.clear");
        auto r = requireInt(args[0], location, "render2d.clear r");
        auto g = requireInt(args[1], location, "render2d.clear g");
        auto b = requireInt(args[2], location, "render2d.clear b");
        assertColor(r, location, "red"); assertColor(g, location, "green"); assertColor(b, location, "blue");
        render2d::clear(r, g, b);
        return Value::none();
    });
    registerFunction("render2d.rectangle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 7, location, "render2d.rectangle");
        render2d::rectangle(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                            requireNumber(args[2], location, "width"), requireNumber(args[3], location, "height"),
                            requireInt(args[4], location, "red"), requireInt(args[5], location, "green"), requireInt(args[6], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.circle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 6, location, "render2d.circle");
        render2d::circle(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                         requireNumber(args[2], location, "radius"),
                         requireInt(args[3], location, "red"), requireInt(args[4], location, "green"), requireInt(args[5], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.line", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 7, location, "render2d.line");
        render2d::line(requireNumber(args[0], location, "x1"), requireNumber(args[1], location, "y1"),
                       requireNumber(args[2], location, "x2"), requireNumber(args[3], location, "y2"),
                       requireInt(args[4], location, "red"), requireInt(args[5], location, "green"), requireInt(args[6], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.triangle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 9, location, "render2d.triangle");
        render2d::triangle(requireNumber(args[0], location, "x1"), requireNumber(args[1], location, "y1"),
                           requireNumber(args[2], location, "x2"), requireNumber(args[3], location, "y2"),
                           requireNumber(args[4], location, "x3"), requireNumber(args[5], location, "y3"),
                           requireInt(args[6], location, "red"), requireInt(args[7], location, "green"), requireInt(args[8], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.text", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 6, location, "render2d.text");
        render2d::text(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                       requireString(args[2], location, "text"),
                       requireInt(args[3], location, "red"), requireInt(args[4], location, "green"), requireInt(args[5], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.loadImage", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.loadImage");
        return Value::integer(render2d::loadImage(requireString(args[0], location, "render2d.loadImage path")));
    });
    registerFunction("render2d.drawImage", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.drawImage");
        render2d::drawImage(requireInt(args[0], location, "image"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"));
        return Value::none();
    });
    registerFunction("render2d.present", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.present");
        render2d::present();
        return Value::none();
    });
    registerFunction("render2d.isOpen", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.isOpen");
        return Value::boolean(render2d::isOpen());
    });
    registerFunction("render2d.closeRequested", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.closeRequested");
        return Value::boolean(render2d::closeRequested());
    });
    registerFunction("render2d.close", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.close");
        render2d::close();
        return Value::none();
    });
    registerFunction("render2d.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.keyDown");
        return Value::boolean(render2d::keyDown(requireString(args[0], location, "render2d.keyDown key")));
    });
    registerFunction("render2d.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.mouseX");
        return Value::floating(render2d::mouseX());
    });
    registerFunction("render2d.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.mouseY");
        return Value::floating(render2d::mouseY());
    });
    registerFunction("render2d.mouseDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.mouseDown");
        return Value::boolean(render2d::mouseDown(requireInt(args[0], location, "render2d.mouseDown button")));
    });
    registerFunction("render2d.deltaTime", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.deltaTime");
        return Value::floating(render2d::deltaTime());
    });

    registerFunction("render3d.open", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render3d.open");
        return Value::boolean(render3d::open(requireInt(args[0], location, "render3d.open width"),
                                             requireInt(args[1], location, "render3d.open height"),
                                             requireString(args[2], location, "render3d.open title")));
    });
    registerFunction("render3d.createScene", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.createScene");
        return Value::boolean(render3d::createScene());
    });
    registerFunction("render3d.createCamera", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.createCamera");
        return Value::integer(render3d::createCamera(requireNumber(args[0], location, "render3d.createCamera fov")));
    });
    registerFunction("render3d.createCube", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.createCube");
        return Value::integer(render3d::createCube(requireNumber(args[0], location, "render3d.createCube size")));
    });
    registerFunction("render3d.setPosition", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setPosition");
        render3d::setPosition(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setRotation", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setRotation");
        render3d::setRotation(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setScale", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setScale");
        render3d::setScale(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setMaterialColor", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setMaterialColor");
        render3d::setMaterialColor(requireInt(args[0], location, "id"), requireInt(args[1], location, "red"), requireInt(args[2], location, "green"), requireInt(args[3], location, "blue"));
        return Value::none();
    });
    registerFunction("render3d.setDirectionalLight", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render3d.setDirectionalLight");
        render3d::setDirectionalLight(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"), requireNumber(args[2], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.render", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.render");
        render3d::render();
        return Value::none();
    });
    registerFunction("render3d.isOpen", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.isOpen");
        return Value::boolean(render3d::isOpen());
    });
    registerFunction("render3d.closeRequested", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.closeRequested");
        return Value::boolean(render3d::closeRequested());
    });
    registerFunction("render3d.close", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.close");
        render3d::close();
        return Value::none();
    });
    registerFunction("render3d.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.keyDown");
        return Value::boolean(render3d::keyDown(requireString(args[0], location, "render3d.keyDown key")));
    });
    registerFunction("render3d.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.mouseX");
        return Value::floating(render3d::mouseX());
    });
    registerFunction("render3d.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.mouseY");
        return Value::floating(render3d::mouseY());
    });
    registerFunction("render3d.deltaTime", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.deltaTime");
        return Value::floating(render3d::deltaTime());
    });
}

bool BuiltinRegistry::has(const std::string& path) const {
    return functions_.contains(path);
}

Value BuiltinRegistry::call(const std::string& path, Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) const {
    const auto it = functions_.find(path);
    if (it == functions_.end()) {
        throw SnakeError(ErrorKind::Name, location, "Unknown built-in function '" + path + "'.");
    }
    return it->second(interpreter, args, location);
}

std::vector<std::string> BuiltinRegistry::names() const {
    std::vector<std::string> result;
    result.reserve(functions_.size() + constants_.size());
    for (const auto& [name, fn] : functions_) {
        (void)fn;
        result.push_back(name);
    }
    for (const auto& [name, value] : constants_) {
        (void)value;
        result.push_back(name);
    }
    result.push_back("console");
    result.push_back("cpu");
    result.push_back("math");
    result.push_back("file");
    result.push_back("time");
    result.push_back("system");
    result.push_back("input");
    result.push_back("audio");
    result.push_back("render2d");
    result.push_back("render3d");
    result.push_back("bool");
    result.push_back("int");
    result.push_back("float");
    result.push_back("str");
    result.push_back("list");
    result.push_back("object");
    result.push_back("combine");
    result.push_back("lf");
    return result;
}

Value BuiltinRegistry::getConstant(const std::string& path, const SourceLocation& location) const {
    const auto it = constants_.find(path);
    if (it == constants_.end()) {
        throw SnakeError(ErrorKind::Name, location, "Unknown built-in constant '" + path + "'.");
    }
    return it->second;
}

bool BuiltinRegistry::hasConstant(const std::string& path) const {
    return constants_.contains(path);
}

void BuiltinRegistry::registerFunction(std::string path, BuiltinFunction function) {
    functions_.emplace(std::move(path), std::move(function));
}

void BuiltinRegistry::registerConstant(std::string path, Value value) {
    constants_.emplace(std::move(path), std::move(value));
}

} // namespace snake
