#pragma once

#include <memory>
#include <string>
#include "Metric.h"

class MetricValidator
{
public:
    virtual ~MetricValidator() = default;

    void setNext(std::unique_ptr<MetricValidator> next) { next_ = std::move(next); }

    std::string validate(const Metric& metric) const
    {
        std::string error = check(metric);
        if (!error.empty() || !next_)
        {
            return error;
        }
        return next_->validate(metric);
    }

protected:
    virtual std::string check(const Metric& metric) const = 0;

private:
    std::unique_ptr<MetricValidator> next_;
};

class RequiredFieldsValidator final : public MetricValidator
{
protected:
    std::string check(const Metric& m) const override
    {
        if (m.metricName.empty()) return "Metric name is empty";
        if (m.unit.empty())       return "Unit is empty";
        return "";
    }
};

class AllowedDeviationValidator final : public MetricValidator
{
protected:
    std::string check(const Metric& m) const override
    {
        if (!(m.allowedDeviation > 0.0))
        {
            return "Allowed deviation must be > 0";
        }
        return "";
    }
};

inline std::unique_ptr<MetricValidator> makeMetricValidationChain()
{
    auto required = std::make_unique<RequiredFieldsValidator>();
    required->setNext(std::make_unique<AllowedDeviationValidator>());
    return required;
}
