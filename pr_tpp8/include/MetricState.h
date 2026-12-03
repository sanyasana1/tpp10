#pragma once

#include <stdexcept>
#include <string>

enum class MetricState
{
    Received,
    Checked,
    Processed,
    Invalid
};

inline std::string toString(MetricState state)
{
    switch (state)
    {
    case MetricState::Received:  return "Received";
    case MetricState::Checked:   return "Checked";
    case MetricState::Processed: return "Processed";
    case MetricState::Invalid:   return "Invalid";
    }
    throw std::logic_error("Unknown MetricState");
}

inline MetricState metricStateFromString(const std::string& text)
{
    if (text == "Received")  return MetricState::Received;
    if (text == "Checked")   return MetricState::Checked;
    if (text == "Processed") return MetricState::Processed;
    if (text == "Invalid")   return MetricState::Invalid;
    throw std::invalid_argument("Unknown metric state: " + text);
}
