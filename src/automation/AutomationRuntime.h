#pragma once

#include "diagnostics/Error.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

namespace snake::automation {

struct CronField {
    enum class Kind { Any, Exact, Step };
    Kind kind = Kind::Any;
    int value = 0;
};

struct CronSchedule {
    std::array<CronField, 5> fields;
};

CronSchedule parseCron(const std::string& expression, const SourceLocation& location);
bool cronMatches(const CronSchedule& schedule, std::chrono::system_clock::time_point now);
std::int64_t cronMinute(std::chrono::system_clock::time_point now);

} // namespace snake::automation
