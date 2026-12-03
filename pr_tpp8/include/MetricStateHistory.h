#pragma once

#include <chrono>
#include <format>
#include <string>

struct MetricStateHistory
{
    int id = 0;
    int metricId = 0;
    std::string fromState;
    std::string toState;
    std::string changedAt;
};

inline std::string currentTimestamp()
{
    return std::format("{:%F %T}",
                       std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}
