#pragma once

#include <optional>
#include <stdexcept>
#include <vector>
#include "Database.h"
#include "MetricState.h"

class MetricRepository
{
public:
    explicit MetricRepository(DbStorage& storage) : storage_(storage) {}

    int add(const Metric& metric)
    {
        return storage_.insert(metric);
    }

    std::optional<Metric> findById(int id)
    {
        return storage_.get_optional<Metric>(id);
    }

    std::vector<Metric> findByServerId(int serverId)
    {
        using namespace sqlite_orm;
        return storage_.get_all<Metric>(
            where(c(&Metric::serverId) == serverId),
            order_by(&Metric::recordedAt).asc()
        );
    }

    std::vector<MetricStateHistory> historyOf(int metricId)
    {
        using namespace sqlite_orm;
        return storage_.get_all<MetricStateHistory>(
            where(c(&MetricStateHistory::metricId) == metricId),
            order_by(&MetricStateHistory::id).asc()
        );
    }

    void applyTransition(const Metric& updated,
                         const std::string& from,
                         const std::string& to,
                         const std::string& changedAt)
    {
        storage_.transaction([&]()
        {
            auto current = storage_.get_optional<Metric>(updated.id);
            if (!current)
            {
                throw std::runtime_error("Metric not found: " + std::to_string(updated.id));
            }
            if (current->state != from)
            {
                throw std::logic_error("Stale transition: stored state is " + current->state);
            }

            storage_.update(updated);
            storage_.insert(MetricStateHistory{0, updated.id, from, to, changedAt});
            return true;
        });
    }

private:
    DbStorage& storage_;
};
