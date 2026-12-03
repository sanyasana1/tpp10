#pragma once

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include "Metric.h"

class DeviationStrategy
{
public:
    virtual ~DeviationStrategy() = default;
    virtual double calculate(const Metric& metric) const = 0;
    virtual double threshold(const Metric& metric) const = 0;
    virtual std::string name() const = 0;
};

class AbsoluteDeviation final : public DeviationStrategy
{
public:
    double calculate(const Metric& m) const override
    {
        return std::fabs(m.metricValue - m.normValue);
    }
    double threshold(const Metric& m) const override { return m.allowedDeviation; }
    std::string name() const override { return "absolute"; }
};

class RelativeDeviation final : public DeviationStrategy
{
public:
    double calculate(const Metric& m) const override
    {
        if (m.normValue == 0.0)
        {
            throw std::domain_error("Relative deviation is undefined for norm = 0");
        }
        return std::fabs(m.metricValue - m.normValue) / std::fabs(m.normValue) * 100.0;
    }
    double threshold(const Metric& m) const override { return m.allowedDeviation; }
    std::string name() const override { return "relative"; }
};

class NormalizedDeviation final : public DeviationStrategy
{
public:
    double calculate(const Metric& m) const override
    {
        if (m.allowedDeviation <= 0.0)
        {
            throw std::domain_error("Allowed deviation must be > 0 for normalized deviation");
        }
        return std::fabs(m.metricValue - m.normValue) / m.allowedDeviation;
    }
    double threshold(const Metric&) const override { return 1.0; }
    std::string name() const override { return "normalized"; }
};

inline std::unique_ptr<DeviationStrategy> makeStrategy(const std::string& name)
{
    if (name == "absolute")   return std::make_unique<AbsoluteDeviation>();
    if (name == "relative")   return std::make_unique<RelativeDeviation>();
    if (name == "normalized") return std::make_unique<NormalizedDeviation>();
    throw std::invalid_argument("Unknown strategy: " + name);
}
