#include "config/serial_settings.h"
#include "config_persistence.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"

#include <atomic>
#include <functional>
#include <type_traits>

using namespace fw::settings;

static_assert(sizeof(SerialSettings) == 32);
static_assert(std::is_trivial_v<SerialSettings>);
static_assert(std::is_standard_layout_v<SerialSettings>);

Configuration config;
static std::function<bool(const Configuration &)> writeBackend;
static std::function<bool(Configuration &)> readBackend;

bool saveConfiguration(const char *, const Configuration &snapshot)
{
    assert(!mock::ownsDataLock && &snapshot != &config);
    return writeBackend(snapshot);
}

LoadResult loadConfiguration(const char *, Configuration &candidate)
{
    assert(!mock::ownsDataLock && &candidate != &config);
    return {readBackend(candidate)};
}

static bool equal(const SerialSettings &a, const SerialSettings &b)
{
    for (unsigned i = 0; i < 3; ++i)
    {
        if (a.uart[i].baud != b.uart[i].baud ||
            a.uart[i].rx != b.uart[i].rx || a.uart[i].tx != b.uart[i].tx ||
            a.uart[i].enabled != b.uart[i].enabled)
            return false;
    }
    return a.tncEnabled == b.tncEnabled &&
           a.tncChannel == b.tncChannel &&
           a.tncMode == b.tncMode &&
           a.atChannel == b.atChannel &&
           a.gnssChannel == b.gnssChannel &&
           a.modbusChannel == b.modbusChannel &&
           a.externalUart == b.externalUart;
}

constexpr SerialSettings first{
    {{9600, -1, 3, true}, {115200, 44, 43, false}, {921600, 42, -1, true}},
    false, -128, 2, 255, -1, 127,
#ifdef PPPOS
    255
#else
    -1
#endif
};

constexpr SerialSettings second{
    {{19200, 8, -1, false}, {4800, 4, 5, true}, {38400, -1, 38, false}},
    true, 4, -128, 0, 0, 0, -1
};

static void setRevision(Configuration &settings, const SerialSettings &revision)
{
    const auto &uart = revision.uart;
    settings.uart0_baudrate = uart[0].baud;
    settings.uart0_rx_gpio = uart[0].rx;
    settings.uart0_tx_gpio = uart[0].tx;
    settings.uart0_enable = uart[0].enabled;
    settings.uart1_baudrate = uart[1].baud;
    settings.uart1_rx_gpio = uart[1].rx;
    settings.uart1_tx_gpio = uart[1].tx;
    settings.uart1_enable = uart[1].enabled;
    std::this_thread::yield();
    settings.uart2_baudrate = uart[2].baud;
    settings.uart2_rx_gpio = uart[2].rx;
    settings.uart2_tx_gpio = uart[2].tx;
    settings.uart2_enable = uart[2].enabled;
    settings.ext_tnc_enable = revision.tncEnabled;
    settings.ext_tnc_channel = revision.tncChannel;
    settings.ext_tnc_mode = revision.tncMode;
    settings.at_cmd_uart = revision.atChannel;
    settings.gnss_enable = revision.gnssChannel != 0;
    settings.gnss_channel = settings.gnss_enable ? revision.gnssChannel : 4;
    settings.modbus_enable = revision.modbusChannel != 0;
    settings.modbus_channel = settings.modbus_enable ? revision.modbusChannel : -1;
#ifdef PPPOS
    settings.ppp_enable = revision.externalUart != -1;
    settings.ppp_serial = settings.ppp_enable ? revision.externalUart : 2;
#endif
}

static void assertPublished(const SerialSettings &expected)
{
    assert(equal(serialSettings(), expected));
}

static void testLiveEdit()
{
    assertPublished(first);
    const auto before = serialSettings();
    {
        Edit edit;
        assert(edit);
        setRevision(config, second);
        std::thread reader([] {
            const Read read;
            assert(!read);
            assertPublished(first);
        });
        reader.join();
        edit.unlock();
        assert(equal(serialSettings(), second));
        edit.unlock();
    }
    assert(equal(before, first));

    // A Read uses the private lock constructor and never publishes.
    const unsigned entries = mock::criticalEntries;
    {
        const Read read;
        assert(read);
    }
    assert(mock::criticalEntries == entries);

#ifdef PPPOS
    for (int value = 0; value <= 255; ++value)
    {
        {
            Edit edit;
            assert(edit);
            config.ppp_enable = true;
            config.ppp_serial = value;
        }
        assert(serialSettings().externalUart == value);
    }
#endif

    {
        Edit edit;
        assert(edit);
        setRevision(config, first);
    }
    assertPublished(first);
}

static void testFailedSave()
{
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.uart0_baudrate == second.uart[0].baud);
        assertPublished(second);
        return false;
    };
    {
        Edit edit;
        assert(edit);
        setRevision(config, second);
        assert(!edit.save());
        assert(!edit);
    }
    assertPublished(second);
    {
        const Pause pause;
        assert(pause);
        Edit edit;
        assert(edit);
        setRevision(config, first);
        assert(!edit.save());
    }
    assertPublished(first);
}

static void testReload()
{
    readBackend = [](Configuration &candidate) {
        setRevision(candidate, second);
        assertPublished(first);
        return false;
    };
    assert(reload() == ReloadResult::Failed);
    assertPublished(first);

    readBackend = [](Configuration &candidate) {
        const Read read;
        assert(read);
        setRevision(candidate, second);
        assertPublished(first);
        return true;
    };
    assert(reload() == ReloadResult::Loaded);
    assert(equal(serialSettings(), second));

    readBackend = [](Configuration &candidate) {
        setRevision(candidate, second);
        Edit edit;
        assert(edit);
        setRevision(config, first);
        assertPublished(second);
        return true;
    };
    assert(reload() == ReloadResult::Busy);
    assertPublished(first);
}

static void testConcurrentReaders()
{
    constexpr unsigned iterations = 10000;
    std::atomic<unsigned> started{0};
    std::atomic<bool> done{false};
    const auto read = [&] {
        assertPublished(first);
        ++started;
        do
        {
            const auto snapshot = serialSettings();
            assert(equal(snapshot, first) || equal(snapshot, second));
        } while (!done);
    };
    std::thread reader1(read);
    std::thread reader2(read);
    while (started != 2)
        std::this_thread::yield();
    for (unsigned i = 0; i < iterations; ++i)
    {
        Edit edit;
        assert(edit);
        setRevision(config, i % 2 == 0 ? second : first);
    }
    done = true;
    reader1.join();
    reader2.join();
    assertPublished(first);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    mock::failMutex = strcmp(argv[1], "no_mutex") == 0;
    mock::failCompletion = strcmp(argv[1], "no_completion") == 0;
    failInternal = strcmp(argv[1], "no_slot") == 0;
    const bool available = !(mock::failMutex || mock::failCompletion || failInternal);
    assert(initialize() == available);
    // The owner publishes boot settings even if data mutex creation fails.
    setRevision(config, first);
    publishSerialSettings();
    assertPublished(first);
    if (available)
    {
        testLiveEdit();
        testFailedSave();
        testReload();
        testConcurrentReaders();
    }
    else
    {
        Edit edit;
        assert(static_cast<bool>(edit) == !mock::failMutex);
        if (edit)
            setRevision(config, second);
        assert(!edit.save());
        assertPublished(mock::failMutex ? first : second);
    }

    printf("Serial settings adapter passed, UARTs=%d, %s, snapshot=%zu bytes\n",
           SOC_UART_NUM, argv[1], sizeof(SerialSettings));
}
