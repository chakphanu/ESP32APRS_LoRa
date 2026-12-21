#include "rtos/latest.h"
#include "weather/data.h"

#include <cassert>
#include <cstdio>
#include <thread>

using namespace fw::data;

struct Data {
    uint32_t seq;
    uint32_t values[80];
};

Data pattern(uint32_t n)
{
    Data data{};
    data.seq = n;
    for (uint32_t i = 0; i < 80; ++i)
        data.values[i] = n ^ (17 * i);
    return data;
}

void validate(const Snapshot<Data> &snap)
{
    const auto expected = pattern(snap.value.seq);
    assert(snap.revision && snap.publishedMs == snap.value.seq + 10);
    for (size_t i = 0; i < 80; ++i)
        assert(expected.values[i] == snap.value.values[i]);
}

void ownership()
{
    Latest<Data> store;
    Snapshot<Data> copy{};
    copy.publishedMs = 3;
    assert(!store.publish(pattern(2), 12));
    assert(store.copyLatest(copy) == ReadStatus::Empty && copy.publishedMs == 3);
    failCreation = true;
    assert(!store.initialize());
    failCreation = false;
    assert(store.initialize() && store.initialize() && creations == 2);
    assert(store.copyLatest(copy) == ReadStatus::Empty);
    assert(store.publish(pattern(1), 11));
    assert(store.copyLatest(copy) == ReadStatus::Ok && copy.revision == 1);
    validate(copy);
    const auto changed = store.copyWith([](const Snapshot<Data> &old) {
        assert(old.value.seq == 1);
        return ReadStatus::ConfigChanged;
    });
    assert(changed == ReadStatus::ConfigChanged);

    std::atomic<bool> entered{false}, done{false};
    std::thread reader([&] {
        const auto s = store.copyWith([&](const Snapshot<Data> &old) {
            entered = true;
            while (!done)
                std::this_thread::yield();
            validate(old);
            return ReadStatus::Ok;
        });
        assert(s == ReadStatus::Ok);
    });
    while (!entered)
        std::this_thread::yield();
    bool mutated = false;
    assert(!store.publishWith(12, [&](Data &, uint32_t) { mutated = true; }));
    assert(!mutated && store.copyLatest(copy) == ReadStatus::Busy);
    store.invalidate();
    assert(store.copyLatest(copy) == ReadStatus::Empty && copy.revision == 1);
    done = true;
    reader.join();
    assert(store.publishWith(12, [](Data &data, uint32_t next) {
        assert(next == 2);
        data = pattern(next);
    }));
    validate(copy);
    assert(store.copyLatest(copy) == ReadStatus::Ok && copy.revision == 2);
    validate(copy);
    Latest<WeatherData> weather;
    Snapshot<WeatherData> report{};
    assert(weather.initialize() && weather.copyLatest(report) == ReadStatus::Empty);
    assert(store.copyLatest(copy) == ReadStatus::Ok && copy.revision == 2);
}

void concurrency()
{
    Latest<Data> store;
    assert(store.initialize());
    std::atomic<bool> start{false}, stop{false};
    std::atomic<unsigned> ready{0};
    unsigned reads[2]{};
    auto reader = [&](unsigned id) {
        ++ready;
        while (!start)
            std::this_thread::yield();
        do {
            Snapshot<Data> copy{};
            if (store.copyLatest(copy) == ReadStatus::Ok) {
                validate(copy);
                ++reads[id];
            }
            if (reads[id] % 64 == 0)
                std::this_thread::yield();
        } while (!stop || !reads[id]);
    };
    std::thread a(reader, 0), b(reader, 1);
    while (ready != 2)
        std::this_thread::yield();
    start = true;
    for (uint32_t n = 1; n <= 20000; ++n)
    {
        const Data value = pattern(n);
        while (!store.publish(value, n + 10))
            std::this_thread::yield();
        if (n % 1000 == 0 && n < 20000)
            store.invalidate();
    }
    stop = true;
    a.join();
    b.join();
    Snapshot<Data> last{};
    assert(store.copyLatest(last) == ReadStatus::Ok && last.revision == 20000);
    validate(last);
    std::printf("Latest: %u commits, readers %u/%u\n", last.revision, reads[0], reads[1]);
}

int main()
{
    ownership();
    concurrency();
}
