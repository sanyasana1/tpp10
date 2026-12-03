#pragma once

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include "DeviationStrategy.h"
#include "Metric.h"
#include "MetricRepository.h"
#include "MetricState.h"
#include "MetricStateHistory.h"
#include "MetricValidation.h"
#include "MonitoringEvents.h"


class MetricProcessor;

class MetricStateHandler
{
public:
    virtual ~MetricStateHandler() = default;
    virtual void check(MetricProcessor& processor) const = 0;
    virtual void process(MetricProcessor& processor) const = 0;
};

class ReceivedState final : public MetricStateHandler
{
public:
    void check(MetricProcessor& p) const override;
    void process(MetricProcessor&) const override
    {
        throw std::logic_error("Metric must be checked before processing");
    }
};

class CheckedState final : public MetricStateHandler
{
public:
    void check(MetricProcessor&) const override
    {
        throw std::logic_error("Metric is already checked");
    }
    void process(MetricProcessor& p) const override;
};

class ProcessedState final : public MetricStateHandler
{
public:
    void check(MetricProcessor&) const override
    {
        throw std::logic_error("Processed metric cannot be checked again");
    }
    void process(MetricProcessor&) const override
    {
        throw std::logic_error("Metric is already processed");
    }
};

class InvalidState final : public MetricStateHandler
{
public:
    void check(MetricProcessor&) const override
    {
        throw std::logic_error("Invalid metric cannot be changed");
    }
    void process(MetricProcessor&) const override
    {
        throw std::logic_error("Invalid metric cannot be processed");
    }
};

inline const MetricStateHandler& handlerFor(MetricState state)
{
    static const ReceivedState  received;
    static const CheckedState   checked;
    static const ProcessedState processed;
    static const InvalidState   invalid;

    switch (state)
    {
    case MetricState::Received:  return received;
    case MetricState::Checked:   return checked;
    case MetricState::Processed: return processed;
    case MetricState::Invalid:   return invalid;
    }
    throw std::logic_error("Unknown MetricState");
}

class MetricProcessor
{
public:
    MetricProcessor(Metric metric,
                    MetricRepository& repository,
                    MetricEventPublisher& publisher,
                    std::unique_ptr<DeviationStrategy> strategy)
        : metric_(std::move(metric)),
          repo_(repository),
          publisher_(publisher),
          strategy_(std::move(strategy)),
          validator_(makeMetricValidationChain()),
          state_(&handlerFor(metricStateFromString(metric_.state)))
    {
    }

    int receive()
    {
        if (metric_.id != 0)
        {
            throw std::logic_error("Metric is already stored");
        }
        if (!std::isfinite(metric_.metricValue) || !std::isfinite(metric_.normValue))
        {
            throw std::invalid_argument("Value is not a finite number; metric not stored");
        }
        metric_.state = toString(MetricState::Received);
        if (metric_.recordedAt.empty())
        {
            metric_.recordedAt = currentTimestamp();
        }
        metric_.id = repo_.add(metric_);
        publish(MetricEvent::Type::Received);
        return metric_.id;
    }

    void check()   { state_->check(*this); }
    void process() { state_->process(*this); }

    void setStrategy(std::unique_ptr<DeviationStrategy> strategy)
    {
        strategy_ = std::move(strategy);
    }

    const Metric& metric() const { return metric_; }
    MetricState state() const { return metricStateFromString(metric_.state); }
    const std::string& lastError() const { return lastError_; }

    std::string validate()
    {
        lastError_ = validator_->validate(metric_);
        return lastError_;
    }

    double calculateDeviation() const { return strategy_->calculate(metric_); }

    bool exceeds(double deviation) const
    {
        return deviation > strategy_->threshold(metric_);
    }

    void transitionTo(MetricState target, double deviation)
    {
        Metric updated = metric_;
        updated.state = toString(target);
        updated.deviation = deviation;

        repo_.applyTransition(updated, metric_.state, updated.state, currentTimestamp());

        metric_ = std::move(updated);
        state_ = &handlerFor(target);
    }

    void publish(MetricEvent::Type type)
    {
        publisher_.notify(MetricEvent{type, metric_.id, metric_.serverId,
                                      metric_.metricName, metric_.deviation});
    }

private:
    Metric metric_;
    MetricRepository& repo_;
    MetricEventPublisher& publisher_;
    std::unique_ptr<DeviationStrategy> strategy_;
    std::unique_ptr<MetricValidator> validator_;
    const MetricStateHandler* state_;
    std::string lastError_;
};

inline void ReceivedState::check(MetricProcessor& p) const
{
    const std::string error = p.validate();
    p.transitionTo(error.empty() ? MetricState::Checked : MetricState::Invalid,
                   p.metric().deviation);
}

inline void CheckedState::process(MetricProcessor& p) const
{
    const double deviation = p.calculateDeviation();
    const bool exceeded = p.exceeds(deviation);

    p.transitionTo(MetricState::Processed, deviation);

    if (exceeded)
    {
        p.publish(MetricEvent::Type::ThresholdExceeded);
    }
}
