#include "automation/AutomationRuntime.h"

#include <ctime>
#include <sstream>
#include <vector>

namespace snake::automation {

namespace {

CronField parseField(const std::string& text, int minimum, int maximum,
                     const SourceLocation& location) {
    if (text == "*") return {};
    if (text.starts_with("*/")) {
        int step = 0;
        try {
            std::size_t used = 0;
            step = std::stoi(text.substr(2), &used);
            if (used != text.size() - 2) throw std::invalid_argument("trailing characters");
        } catch (const std::exception&) {
            throw SnakeError(ErrorKind::ExplicitFailure, location,
                             "Invalid cron step '" + text + "'. Expected */n.", "validation");
        }
        if (step < 1 || step > maximum - minimum + 1) {
            throw SnakeError(ErrorKind::ExplicitFailure, location,
                             "Cron step is outside the field range.", "validation");
        }
        return CronField{CronField::Kind::Step, step};
    }
    int exact = 0;
    try {
        std::size_t used = 0;
        exact = std::stoi(text, &used);
        if (used != text.size()) throw std::invalid_argument("trailing characters");
    } catch (const std::exception&) {
        throw SnakeError(ErrorKind::ExplicitFailure, location,
                         "Unsupported cron field '" + text + "'. Use *, */n, or an integer.", "validation");
    }
    if (exact < minimum || exact > maximum) {
        throw SnakeError(ErrorKind::ExplicitFailure, location,
                         "Cron field is outside its allowed range.", "validation");
    }
    return CronField{CronField::Kind::Exact, exact};
}

bool fieldMatches(const CronField& field, int value, int minimum) {
    if (field.kind == CronField::Kind::Any) return true;
    if (field.kind == CronField::Kind::Exact) return value == field.value;
    return (value - minimum) % field.value == 0;
}

std::tm localTime(std::chrono::system_clock::time_point now) {
    const std::time_t value = std::chrono::system_clock::to_time_t(now);
    std::tm result{};
#ifdef _WIN32
    localtime_s(&result, &value);
#else
    localtime_r(&value, &result);
#endif
    return result;
}

} // namespace

CronSchedule parseCron(const std::string& expression, const SourceLocation& location) {
    std::istringstream stream(expression);
    std::vector<std::string> parts;
    std::string part;
    while (stream >> part) parts.push_back(part);
    if (parts.size() != 5) {
        throw SnakeError(ErrorKind::ExplicitFailure, location,
                         "Cron expressions require five fields: minute hour day month weekday.", "validation");
    }
    CronSchedule result;
    result.fields[0] = parseField(parts[0], 0, 59, location);
    result.fields[1] = parseField(parts[1], 0, 23, location);
    result.fields[2] = parseField(parts[2], 1, 31, location);
    result.fields[3] = parseField(parts[3], 1, 12, location);
    result.fields[4] = parseField(parts[4], 0, 6, location);
    return result;
}

bool cronMatches(const CronSchedule& schedule, std::chrono::system_clock::time_point now) {
    const std::tm value = localTime(now);
    return fieldMatches(schedule.fields[0], value.tm_min, 0) &&
           fieldMatches(schedule.fields[1], value.tm_hour, 0) &&
           fieldMatches(schedule.fields[2], value.tm_mday, 1) &&
           fieldMatches(schedule.fields[3], value.tm_mon + 1, 1) &&
           fieldMatches(schedule.fields[4], value.tm_wday, 0);
}

std::int64_t cronMinute(std::chrono::system_clock::time_point now) {
    return std::chrono::duration_cast<std::chrono::minutes>(now.time_since_epoch()).count();
}

} // namespace snake::automation
