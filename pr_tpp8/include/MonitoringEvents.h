#pragma once

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

struct MetricEvent
{
    enum class Type { Received, ThresholdExceeded };

    Type type;
    int metricId;
    int serverId;
    std::string metricName;
    double deviation;
};

class IMetricObserver
{
public:
    virtual ~IMetricObserver() = default;
    virtual void update(const MetricEvent& event) = 0;
};

class MetricEventPublisher
{
public:
    void subscribe(const std::shared_ptr<IMetricObserver>& observer)
    {
        subscribers_.push_back(observer);
    }

    void unsubscribe(const std::shared_ptr<IMetricObserver>& observer)
    {
        std::erase_if(subscribers_, [&](const std::weak_ptr<IMetricObserver>& weak)
        {
            auto strong = weak.lock();
            return !strong || strong == observer;
        });
    }

    std::size_t subscriberCount() const
    {
        return static_cast<std::size_t>(std::count_if(
            subscribers_.begin(), subscribers_.end(),
            [](const std::weak_ptr<IMetricObserver>& w) { return !w.expired(); }));
    }

    void notify(const MetricEvent& event)
    {
        std::erase_if(subscribers_, [](const std::weak_ptr<IMetricObserver>& w)
        {
            return w.expired();
        });

        auto snapshot = subscribers_;
        for (const auto& weak : snapshot)
        {
            try
            {
                if (auto strong = weak.lock())
                {
                    strong->update(event);
                }
            }
            catch (const std::exception& ex)
            {
                std::cerr << "Observer failed: " << ex.what() << '\n';
            }
        }
    }

private:
    std::vector<std::weak_ptr<IMetricObserver>> subscribers_;
};

class MonitoringJournal final : public IMetricObserver
{
public:
    void update(const MetricEvent& event) override
    {
        const bool received = event.type == MetricEvent::Type::Received;
        entries_.push_back(std::string(received ? "RECEIVED" : "THRESHOLD_EXCEEDED")
                           + " | server=" + std::to_string(event.serverId)
                           + " | metric=" + event.metricName
                           + " | deviation=" + std::to_string(event.deviation));
    }

    const std::vector<std::string>& entries() const { return entries_; }

private:
    std::vector<std::string> entries_;
};

class AlertSystem final : public IMetricObserver
{
public:
    void update(const MetricEvent& event) override
    {
        if (event.type == MetricEvent::Type::ThresholdExceeded)
        {
            ++alerts_;
            std::cout << "[ALERT] server " << event.serverId << ", "
                      << event.metricName << ": deviation " << event.deviation << '\n';
        }
    }

    int alerts() const { return alerts_; }

private:
    int alerts_ = 0;
};
