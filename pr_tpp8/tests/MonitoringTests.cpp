#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include "Database.h"
#include "DeviationStrategy.h"
#include "MetricProcessor.h"
#include "MetricRepository.h"
#include "MonitoringEvents.h"

namespace {

int failures = 0;
int passed = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::cerr << "FAIL (line " << __LINE__ << "): " #cond "\n";          \
            ++failures;                                                          \
        } else {                                                                 \
            ++passed;                                                            \
        }                                                                        \
    } while (0)

bool approx(double a, double b) { return std::fabs(a - b) < 1e-9; }

Metric makeMetric(int serverId, double value, double norm, double allowed)
{
    Metric m;
    m.serverId = serverId;
    m.metricName = "cpu_usage";
    m.metricValue = value;
    m.unit = "%";
    m.normValue = norm;
    m.allowedDeviation = allowed;
    return m;
}

int makeServer(DbStorage& storage)
{
    return storage.insert(Server{0, "test-srv", "10.0.0.1", "production"});
}

void testHappyPath()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    const int id = p.receive();
    p.check();
    p.process();

    CHECK(p.state() == MetricState::Processed);
    CHECK(approx(p.metric().deviation, 12.0));
    CHECK(repo.findById(id)->state == "Processed");

    auto history = repo.historyOf(id);
    CHECK(history.size() == 2);
    CHECK(history.size() == 2 && history[0].fromState == "Received" && history[0].toState == "Checked");
    CHECK(history.size() == 2 && history[1].fromState == "Checked" && history[1].toState == "Processed");
}

void testInvalidRuleGoesToInvalidState()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 75, 80, 0), repo, pub, std::make_unique<AbsoluteDeviation>());
    const int id = p.receive();
    p.check();

    CHECK(p.state() == MetricState::Invalid);
    CHECK(p.lastError() == "Allowed deviation must be > 0");
    CHECK(repo.findById(id)->state == "Invalid");
    CHECK(repo.historyOf(id).size() == 1);
}

void testNonFiniteValueIsRejectedBeforeStorage()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, std::nan(""), 80, 10), repo, pub,
                      std::make_unique<AbsoluteDeviation>());
    bool thrown = false;
    try { p.receive(); } catch (const std::invalid_argument&) { thrown = true; }
    CHECK(thrown);
    CHECK(repo.findByServerId(sid).empty());
}

void testIllegalTransitionKeepsState()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    const int id = p.receive();

    bool thrown = false;
    try { p.process(); } catch (const std::logic_error&) { thrown = true; }
    CHECK(thrown);
    CHECK(p.state() == MetricState::Received);
    CHECK(repo.historyOf(id).empty());
}

void testStrategyValues()
{
    const Metric m = makeMetric(1, 92, 80, 10);
    CHECK(approx(AbsoluteDeviation().calculate(m), 12.0));
    CHECK(approx(RelativeDeviation().calculate(m), 15.0));
    CHECK(approx(NormalizedDeviation().calculate(m), 1.2));
    CHECK(approx(NormalizedDeviation().threshold(m), 1.0));
    CHECK(approx(AbsoluteDeviation().threshold(m), 10.0));
}

void testStrategyFactory()
{
    bool thrown = false;
    try { makeStrategy("unknown"); } catch (const std::invalid_argument&) { thrown = true; }
    CHECK(thrown);
    CHECK(makeStrategy("relative")->name() == "relative");
}

void testRuntimeStrategySwap()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    p.receive();
    p.check();
    p.setStrategy(std::make_unique<RelativeDeviation>());
    p.process();
    CHECK(approx(p.metric().deviation, 15.0));
}

void testRollbackOfPartiallyAppliedTransition()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    const int id = p.receive();
    p.check();

    // The metric UPDATE runs first inside the transaction. The empty target
    // state then violates the CHECK constraint of the history INSERT, so the
    // whole transaction must roll back, including the UPDATE.
    Metric broken = repo.findById(id).value();
    broken.state = "";
    bool thrown = false;
    try { repo.applyTransition(broken, "Checked", "", currentTimestamp()); }
    catch (const std::exception&) { thrown = true; }

    CHECK(thrown);
    CHECK(repo.findById(id)->state == "Checked");
    CHECK(repo.historyOf(id).size() == 1);
}

void testStaleTransitionIsRejected()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor p(makeMetric(sid, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    const int id = p.receive();

    Metric stale = repo.findById(id).value();
    stale.state = "Processed";
    bool thrown = false;
    try { repo.applyTransition(stale, "Checked", "Processed", currentTimestamp()); }
    catch (const std::logic_error&) { thrown = true; }

    CHECK(thrown);
    CHECK(repo.findById(id)->state == "Received");
    CHECK(repo.historyOf(id).empty());
}

void testForeignKeyFailureOnReceive()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;

    MetricProcessor p(makeMetric(999, 92, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    bool thrown = false;
    try { p.receive(); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown);
    CHECK(repo.findByServerId(999).empty());
}

void testDomainErrorKeepsState()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    MetricProcessor z(makeMetric(sid, 5, 0, 10), repo, pub, std::make_unique<RelativeDeviation>());
    z.receive();
    z.check();
    bool thrown = false;
    try { z.process(); } catch (const std::domain_error&) { thrown = true; }
    CHECK(thrown);
    CHECK(z.state() == MetricState::Checked);
}

void testObserversSubscribeAndUnsubscribe()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    auto journal = std::make_shared<MonitoringJournal>();
    auto alerts  = std::make_shared<AlertSystem>();
    pub.subscribe(journal);
    pub.subscribe(alerts);
    CHECK(pub.subscriberCount() == 2);

    MetricProcessor ok(makeMetric(sid, 81, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    ok.receive(); ok.check(); ok.process();
    CHECK(alerts->alerts() == 0);

    MetricProcessor bad(makeMetric(sid, 95, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    bad.receive(); bad.check(); bad.process();
    CHECK(alerts->alerts() == 1);
    CHECK(journal->entries().size() == 3);   // 2x RECEIVED + 1x THRESHOLD_EXCEEDED

    pub.unsubscribe(journal);
    CHECK(pub.subscriberCount() == 1);

    MetricProcessor third(makeMetric(sid, 99, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    third.receive(); third.check(); third.process();
    CHECK(journal->entries().size() == 3);   // unsubscribed: no new entries
    CHECK(alerts->alerts() == 2);            // still subscribed
}

void testExpiredObserverDoesNotBreakNotification()
{
    auto storage = makeConfiguredStorage(":memory:");
    MetricRepository repo(storage);
    MetricEventPublisher pub;
    const int sid = makeServer(storage);

    auto alerts = std::make_shared<AlertSystem>();
    pub.subscribe(alerts);
    {
        auto temporary = std::make_shared<MonitoringJournal>();
        pub.subscribe(temporary);
    }   // destroyed here: its weak reference must become expired

    MetricProcessor p(makeMetric(sid, 95, 80, 10), repo, pub, std::make_unique<AbsoluteDeviation>());
    p.receive(); p.check(); p.process();
    CHECK(alerts->alerts() == 1);
    CHECK(pub.subscriberCount() == 1);
}

}  // namespace

int main()
{
    testHappyPath();
    testInvalidRuleGoesToInvalidState();
    testNonFiniteValueIsRejectedBeforeStorage();
    testIllegalTransitionKeepsState();
    testStrategyValues();
    testStrategyFactory();
    testRuntimeStrategySwap();
    testRollbackOfPartiallyAppliedTransition();
    testStaleTransitionIsRejected();
    testForeignKeyFailureOnReceive();
    testDomainErrorKeepsState();
    testObserversSubscribeAndUnsubscribe();
    testExpiredObserverDoesNotBreakNotification();

    if (failures == 0)
    {
        std::cout << "All tests passed (" << passed << " checks)\n";
        return 0;
    }
    std::cout << "Failed checks: " << failures << " (passed: " << passed << ")\n";
    return 1;
}
