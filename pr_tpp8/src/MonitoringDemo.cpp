#include "Demos.h"

#include <iostream>
#include <memory>
#include <stdexcept>
#include "Database.h"
#include "DeviationStrategy.h"
#include "MetricProcessor.h"
#include "MetricRepository.h"
#include "MonitoringEvents.h"

using namespace sqlite_orm;

namespace {

Metric makeMetric(int serverId, const std::string& name, double value,
                  const std::string& unit, double norm, double allowed)
{
    Metric m;
    m.serverId = serverId;
    m.metricName = name;
    m.metricValue = value;
    m.unit = unit;
    m.normValue = norm;
    m.allowedDeviation = allowed;
    return m;
}

void printHistory(MetricRepository& metrics, int metricId)
{
    for (const auto& row : metrics.historyOf(metricId))
    {
        std::cout << "  " << row.changedAt << "  " << row.fromState
                  << " -> " << row.toState << '\n';
    }
}

}

void runMonitoringDemo()
{
    auto storage = makeConfiguredStorage("server_monitor.db");
    MetricRepository metrics(storage);
    MetricEventPublisher publisher;

    auto journal = std::make_shared<MonitoringJournal>();
    auto alerts  = std::make_shared<AlertSystem>();
    publisher.subscribe(journal);
    publisher.subscribe(alerts);

    auto webServers = storage.get_all<Server>(where(c(&Server::name) == "web-01"));
    if (webServers.empty())
    {
        throw std::runtime_error("Server web-01 not found; run prepareTestData first");
    }
    const int serverId = webServers.front().id;

    std::cout << "\n=== MONITORING DEMONSTRATION (State, Strategy, Observer, Chain) ===\n";

    MetricProcessor cpu(makeMetric(serverId, "cpu_usage", 92.0, "%", 80.0, 10.0),
                        metrics, publisher, makeStrategy("absolute"));
    cpu.receive();
    cpu.check();
    cpu.process();
    std::cout << "\ncpu_usage: state " << toString(cpu.state())
              << ", deviation " << cpu.metric().deviation << '\n';
    printHistory(metrics, cpu.metric().id);

    MetricProcessor ram(makeMetric(serverId, "ram_usage", 86.0, "%", 80.0, 5.0),
                        metrics, publisher, makeStrategy("relative"));
    ram.receive();
    ram.check();
    ram.process();
    std::cout << "ram_usage: state " << toString(ram.state())
              << ", deviation " << ram.metric().deviation << "%\n";

    MetricProcessor disk(makeMetric(serverId, "disk_usage", 84.0, "%", 80.0, 5.0),
                         metrics, publisher, makeStrategy("absolute"));
    disk.receive();
    disk.check();
    disk.setStrategy(makeStrategy("normalized"));
    disk.process();
    std::cout << "disk_usage: state " << toString(disk.state())
              << ", normalized deviation " << disk.metric().deviation << '\n';

    MetricProcessor cache(makeMetric(serverId, "cache_hits", 75.0, "%", 80.0, 0.0),
                          metrics, publisher, makeStrategy("absolute"));
    cache.receive();
    cache.check();
    std::cout << "cache_hits: state " << toString(cache.state())
              << ", reason: " << cache.lastError() << '\n';

    MetricProcessor net(makeMetric(serverId, "net_latency", 40.0, "ms", 30.0, 20.0),
                        metrics, publisher, makeStrategy("absolute"));
    net.receive();
    try
    {
        net.process();
    }
    catch (const std::logic_error& ex)
    {
        std::cout << "net_latency: rejected -> " << ex.what()
                  << " (state stays " << toString(net.state()) << ")\n";
    }

    std::cout << "\nMonitoring journal:\n";
    for (const auto& line : journal->entries())
    {
        std::cout << "  " << line << '\n';
    }
    std::cout << "Alerts raised: " << alerts->alerts() << '\n';
}
