// Suspend the single writer inside its dispatch critical section, and arrange
// for a different reader to attempt the same mutex before dispatch continues.
namespace {
PollBarrier *writerBarrier;
PollBarrier *readerBarrier;
portMUX_TYPE *writerMux;
void holdWriter(portMUX_TYPE *mux)
{
    writerMux = mux;
    writerBarrier->producer();
}
void holdReader(portMUX_TYPE *mux)
{
    assert(mux == writerMux && !mux->try_lock());
    readerBarrier->producer();
}

void checkSame(const fw::power::Snapshot &a, const fw::power::Snapshot &b)
{
    check(a.state == b.state && a.lastEvent == b.lastEvent &&
              a.reason == b.reason && a.lastOutcome == b.lastOutcome &&
              a.sinceMs == b.sinceMs && a.retryCount == b.retryCount,
          "External snapshot differs from expected snapshot");
}

void snapshotInterleave()
{
    begin(MODE_B);
    readAllowed = false;
    PollBarrier writer;
    PollBarrier reader;
    writerBarrier = &writer;
    readerBarrier = &reader;
    fw::power::Snapshot observed{};
    std::thread producer([] {
        insideCriticalLock = holdWriter;
        servicePowerLifecycle();
    });
    writer.wait();
    std::thread consumer([&] {
        beforeCriticalLock = holdReader;
        observed = fw::power::readLifecycleSnapshot();
    });
    reader.wait();
    reader.release();
    writer.release();
    producer.join();
    consumer.join();
    CHECK_POWER(Awake, SleepCheck, SettingsBusy, Deferred, 0);
    checkSame(observed, {fw::power::State::Awake, fw::power::Event::SleepCheck,
                         fw::power::Reason::SettingsBusy, fw::fsm::Outcome::Deferred, 0, 0});

    // Repeat publication while a reader is continuously sampling. Both
    // possible results have the same state but different result tuples.
    std::atomic<bool> stop{false};
    std::atomic<bool> invalid{false};
    std::atomic<bool> sampled{false};
    std::thread sampling([&] {
        while (!stop.load())
        {
            const auto snap = fw::power::readLifecycleSnapshot();
            const bool deferred = snap.lastEvent == fw::power::Event::SleepCheck &&
                                  snap.reason == fw::power::Reason::SettingsBusy &&
                                  snap.lastOutcome == fw::fsm::Outcome::Deferred;
            const bool retry = snap.lastEvent == fw::power::Event::EnterB &&
                               snap.reason == fw::power::Reason::PauseBusy &&
                               snap.lastOutcome == fw::fsm::Outcome::Retry && snap.retryCount > 0;
            if (snap.state != fw::power::State::Awake || snap.sinceMs != 0 ||
                (!deferred && !retry))
                invalid = true;
            sampled = true;
        }
    });
    while (!sampled.load())
        std::this_thread::yield();
    pauseAllowed = false;
    for (int i = 0; i < 1000; ++i)
    {
        readAllowed = i % 2 == 0;
        advance();
    }
    stop = true;
    sampling.join();
    check(!invalid, "Reader observed an inconsistent snapshot");
    CHECK_POWER(Awake, SleepCheck, SettingsBusy, Deferred, 500);
    checkSame(fw::power::readLifecycleSnapshot(),
              {fw::power::State::Awake, fw::power::Event::SleepCheck,
               fw::power::Reason::SettingsBusy, fw::fsm::Outcome::Deferred, 0, 500});
}

void snapshotRestore()
{
    parkA();
    fw::power::noteActivity();
    onDelay = +[] {
        const fw::power::Snapshot expected{fw::power::State::RestoreA, fw::power::Event::WakeCheckA,
                                           fw::power::Reason::None, fw::fsm::Outcome::Changed, now - 100, 0};
        fw::power::Snapshot observed{};
        // Joining a reader here proves it can complete while the writer is
        // still inside the mocked 100 ms hardware settle interval.
        std::thread reader([&] { observed = fw::power::readLifecycleSnapshot(); });
        reader.join();
        checkSame(observed, expected);
    };
    advance(1001);
    checkWake(MODE_A);
    checkSame(fw::power::readLifecycleSnapshot(),
              {fw::power::State::Awake, fw::power::Event::RestoreResult,
               fw::power::Reason::None, fw::fsm::Outcome::Changed, now, 0});
}
} // namespace
