#include "signed_at.h"

#include "app/firmware_update.h"
#include "app/memory_ledger.h"
#include "app/restart.h"
#include "app/task_mutex.h"
#include "aprs/tx.h"
#include "bus/uart.h"
#include "config/factory_login.h"
#include "config/groups.h"
#include "core/features.h"
#include "config/second_radio.h"
#include "config_persistence.h"
#include "at_command.h"
#include "message.h"
#include "owner_acts.h"
#include "network/wifi.h"
#include "radio/setup.h"
#include <LibAPRSesp.h>
#include <atomic>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_rom_sys.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <memory>
#include <mutex>
#include <new>
#include <nvs.h>

namespace fw::signed_at {
namespace {
constexpr char space[] = "signed-at", entry[] = "book", orderEntry[] = "ordered";
constexpr uint8_t radioCount = fw::feature::radios;
constexpr uint32_t warnEvery = 10 * 60000;
// Guards the session and what its commands do. taskAPRS holds it while it works, and
// the owner while a web page saves or updates. Take it before the other one.
fw::TaskMutex turn;
// Guards everything else below. RF and APRS-IS messages and web requests arrive in
// other tasks.
fw::TaskMutex guard;

// An empty store is not an error. Everything else must not look empty.
Info::Store readBook(KeyBook &out)
{
    nvs_handle_t flash;
    esp_err_t result = nvs_open(space, NVS_READONLY, &flash);
    if (result == ESP_ERR_NVS_NOT_FOUND)
        return Info::Store::Empty;
    if (result != ESP_OK)
        return Info::Store::Failed;
    size_t size = sizeof(out);
    result = nvs_get_blob(flash, entry, &out, &size);
    nvs_close(flash);
    if (result == ESP_ERR_NVS_NOT_FOUND)
        return Info::Store::Empty;
    return result == ESP_OK && size == sizeof(out) && out.valid() ? Info::Store::Ready : Info::Store::Failed;
}

bool writeBook(const KeyBook &book)
{
    nvs_handle_t flash;
    if (nvs_open(space, NVS_READWRITE, &flash) != ESP_OK)
        return false;
    const bool written = nvs_set_blob(flash, entry, &book, sizeof(book)) == ESP_OK && nvs_commit(flash) == ESP_OK;
    nvs_close(flash);
    KeyBook check;
    return written && readBook(check) == Info::Store::Ready && !memcmp(&check, &book, sizeof(book));
}

struct Flash final : IndexStore
{
    KeyBook book;
    bool save(uint32_t next) override
    {
        KeyBook later = book;
        later.advance(next);
        if (!writeBook(later))
            return false;
        book = later;
        return true;
    }
} flash;

// Whether a plain command has ordered the restart that comes next.
enum class Mark : uint8_t { None, Ordered, Unreadable };
Mark readMark()
{
    nvs_handle_t flash;
    uint8_t ordered = 0;
    esp_err_t result = nvs_open(space, NVS_READONLY, &flash);
    if (result == ESP_OK)
    {
        result = nvs_get_u8(flash, orderEntry, &ordered);
        nvs_close(flash);
    }
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND)
        return Mark::Unreadable;
    return ordered ? Mark::Ordered : Mark::None;
}

bool writeOrdered(bool ordered)
{
    nvs_handle_t flash;
    if (nvs_open(space, NVS_READWRITE, &flash) != ESP_OK)
        return false;
    const bool written = nvs_set_u8(flash, orderEntry, ordered) == ESP_OK && nvs_commit(flash) == ESP_OK;
    nvs_close(flash);
    return written;
}

// Whether strangers may have caused this start, so that their limits must not begin
// anew. Besides the restarts they order, a command could crash the device or empty a
// weak battery by sending, and a device that sleeps would give them new writes each time
// it wakes. If nobody can tell, they wait.
bool strangersStarted()
{
    const Mark mark = readMark();
    if (mark == Mark::Unreadable)
        return true;
    if (mark == Mark::Ordered)
        writeOrdered(false); // If that fails, the next start waits too.
    switch (esp_reset_reason())
    {
    case ESP_RST_POWERON:
    case ESP_RST_EXT:
        return false;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_BROWNOUT:
    case ESP_RST_DEEPSLEEP:
        return true;
    default:
        return mark == Mark::Ordered;
    }
}

// Restarts the device when taskAPRS hangs in a trial. Runs in the timer task,
// so it takes no lock and does not wait.
class HangTimer
{
public:
    bool set(uint32_t ms)
    {
        armed = false;
        if (!ms)
        {
            if (handle)
                esp_timer_stop(handle);
            return true;
        }
        esp_timer_create_args_t setup{};
        setup.callback = [](void *self) { static_cast<HangTimer *>(self)->expired(); };
        setup.arg = this;
        setup.name = "trial";
        if (!handle && esp_timer_create(&setup, &handle) != ESP_OK)
            return false;
        esp_timer_stop(handle);
        waits = 0;
        armed = true;
        return start(ms);
    }

private:
    bool start(uint32_t ms)
    {
        due = millis() + ms;
        return esp_timer_start_once(handle, uint64_t{ms} * 1000) == ESP_OK;
    }

    void expired()
    {
        if (!armed)
            return;
        // Late means that the device slept. Now the task has its turn first.
        if (millis() - due > 1000)
            return (void)start(hangLimit);
        // A write of the settings takes seconds at most.
        if (!fw::settings::stopWrites() && ++waits < 60)
            return (void)start(1000);
        systemRebootPending = true;
        esp_rom_printf("Restart: signed AT trial hangs\n");
        noteRestart("a task hung in a signed AT trial");
        // Not systemRestart(): it waits for the radios, and here a task hangs that may
        // hold them.
        esp_restart();
    }

    esp_timer_handle_t handle = nullptr;
    std::atomic<bool> armed{false};
    std::atomic<uint32_t> due{0};
    unsigned waits = 0;
};

// For the owner at the serial port. The build decides whether a log exists at all, so
// the line goes to the console, if no other use has its port.
void tell(char *line)
{
    // Text from the air must not control a terminal.
    for (char *c = line; *c; ++c)
        if (*c < ' ' || *c > '~')
            *c = '.';
    if (auto *console = fw::bus::consoleStream())
        console->println(line);
    else
        log_e("%s", line);
}

// While any station may command the device: at the start of the mode or of the
// device, and then all the time.
void warnOften(uint32_t now)
{
    static bool warned = false;
    static uint32_t last = 0;
    if (config.message_commands != CommandMode::Insecure)
        warned = false;
    else if (!warned || now - last >= warnEvery)
    {
        char line[] = "WARNING: INSECURE, any station can change and restart this device by APRS message";
        tell(line);
        warned = true;
        last = now;
    }
}

// A command takes any number, but the web pages know which ones do harm. An interval of 0
// would keep the transmitter on, also after a restart.
struct Problem
{
    char *text;
    size_t size;
};
bool noProblem(const Configuration &before, const Configuration &now, void *problem)
{
    return !fw::settings::checkChange(before, now, [](const fw::settings::Refused &refused, void *context) {
        auto &first = *static_cast<Problem *>(context);
        if (first.size)
            snprintf(first.text, first.size, "%s %s %s", refused.in.key, refused.field.key, fw::settings::issueName(refused.issue));
        first.size = 0;
    }, problem);
}

struct Device final : Board
{
    HangTimer hang;

    void run(const char *command, char *reply, size_t size) override
    {
        strlcpy(reply, handleATCommand(command, AtSource::Message, 0).c_str(), size);
    }
    void reply(const char *to, const char *text, bool repeat) override
    {
        if (repeat)
            sendAPRSMessage(to, text, false);
        else
            sendAPRSMessageOnce(to, text);
    }
    bool txIdle() override { return ::txIdle(); }
    bool lockSettings() override { return fw::settings::lockIfSaved(); }
    void unlockSettings() override { fw::settings::unlockSaves(); }
    bool updateRuns() override { return fw::updateRuns(); }
    bool holdUpdates() override { return fw::beginUpdate() != UpdateStart::Busy; }
    void releaseUpdates() override { fw::endUpdate(); }
    bool settingsUntouched() override { return fw::settings::settingsUntouched(); }
    bool beginBatch() override { return fw::settings::copySettings(fw::settings::Copy::Batch); }
    bool accept(char *problem, size_t size) override
    {
        Problem first{problem, size};
        return fw::settings::keepOrRestore(fw::settings::Copy::Batch, noProblem, &first);
    }
    void undoBatch() override { fw::settings::restoreSettings(fw::settings::Copy::Batch); }
    void endBatch(bool onTrial) override
    {
        if (onTrial)
            fw::settings::moveCopy(fw::settings::Copy::Batch, fw::settings::Copy::Old);
        else
            fw::settings::dropCopy(fw::settings::Copy::Batch);
    }
    void undoTrial(bool inFlash) override
    {
        fw::settings::restoreSettings(fw::settings::Copy::Old);
        fw::settings::unlockSaves();
        if (inFlash && !fw::settings::save())
            log_e("%s", "The settings of an unsigned trial may still be stored");
    }
    bool captureSettings() override { return fw::settings::copySettings(fw::settings::Copy::Trial); }
    bool keepSettings() override { return fw::settings::saveAndUnlock(); }
    bool radiosFree() override
    {
        for (uint8_t channel = 1; channel <= radioCount; ++channel)
            if (APRS_txUnderWay(channel))
                return false;
        return true;
    }
    // Only src/radio/setup.cpp sets the chips up, as for every other writer.
    Radios radios() override
    {
        const RadioConfig *const second = secondRadio(config);
        const bool wanted[] = {config.rf.en, second && second->en};
        Radios all = Radios::Work;
        for (uint8_t i = 0; i < radioCount; ++i)
        {
            // Before the status, which belongs to the old settings until then.
            if (fw::radio::setupPending(i + 1))
                return Radios::Pending;
            const fw::radio::RadioStatus now = APRS_radioStatus(i + 1);
            if (!wanted[i])
                continue;
            if (now.state == fw::radio::LinkState::Off)
                return Radios::Pending; // A setup is running.
            if (now.state == fw::radio::LinkState::Failed || now.receiveOnly)
                all = Radios::Refused;
        }
        return all;
    }
    void applyWifi() override
    {
        wifiConfigApplyRequest();
    }
    void restart() override { systemRestart("user request (signed AT command)"); }
    bool markRestart() override { return writeOrdered(true); }
    void unmarkRestart() override { writeOrdered(false); }
    bool restartAfter(uint32_t ms) override { return hang.set(ms); }
    void ranPlain(const char *from, const char *command, const char *answer) override
    {
        char line[2 * replyChars + callSize + 40];
        snprintf(line, sizeof(line), "INSECURE command from %s: %s -> %s", from, command, answer);
        tell(line);
    }
} device;

std::unique_ptr<Receiver> receiver; // Exists while the feature is on and has a key.
std::unique_ptr<PlainReceiver> plain; // Exists while any station may command the device.
std::unique_ptr<BatchSender> sender; // Exists from the first pasted batch on.

// Under guard.
void dropReceiver()
{
    if (!receiver)
        return;
    receiver.reset();
    fw::memory::noteBlock("Signed commands", nullptr, 0);
}
Session session(device);
Confirmation confirmation;
Session::Status shown{};
bool unusable = false; // No key or a failed store. Until the next upload or start.

const char *deviceId()
{
    static char id[deviceIdSize];
    if (!id[0])
    {
        uint8_t mac[6];
        uint64_t value = 0;
        if (esp_efuse_mac_get_default(mac) != ESP_OK)
            return ""; // The receiver accepts nothing then.
        for (const uint8_t byte : mac)
            value = value << 8 | byte;
        writeDeviceId(value, id);
    }
    return id;
}
} // namespace

OwnerActs::OwnerActs()
{
    turn.lock();
    const uint32_t now = millis();
    session.endPlainTrial(now);
    std::lock_guard<fw::TaskMutex> lock(guard);
    shown = session.status(now);
}
OwnerActs::~OwnerActs() { turn.unlock(); }

bool mayAllow() { return !fw::settings::strangersCanLogIn(); }

Switched setMode(CommandMode mode, bool agreed)
{
    if (mode == CommandMode::Insecure && !agreed)
        return Switched::NotAgreed;
    const OwnerActs owner;
    fw::settings::Edit edit;
    if (!edit)
        return Switched::NotSaved;
    if (mode != CommandMode::Off && !mayAllow())
        return Switched::FactoryPassword;
    if (fw::settings::savesLocked())
        return Switched::OnTrial;
    config.message_commands = mode;
    return edit.save() ? Switched::Ok : Switched::NotSaved;
}

Upload uploadKey(const char *line)
{
    if (!mayAllow())
        return Upload::FactoryPassword;
    Key key;
    if (!readKey(line, key))
        return Upload::BadLine;
    std::lock_guard<fw::TaskMutex> lock(guard);
    KeyBook book;
    const Info::Store store = readBook(book);
    if (store == Info::Store::Failed)
        return Upload::FlashFailed;
    if (store == Info::Store::Empty)
        book = {};
    if (!book.install(key))
        return Upload::Full;
    if (!writeBook(book))
        return Upload::FlashFailed;
    dropReceiver();
    unusable = false;
    return Upload::Ok;
}

bool forgetKey()
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    KeyBook book;
    const Info::Store store = readBook(book);
    if (store == Info::Store::Ready && book.inUse())
    {
        book.retire();
        if (!writeBook(book))
            return false;
    }
    dropReceiver();
    return store != Info::Store::Failed;
}

Info info()
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    Info out{};
    KeyBook book;
    Key key;
    strlcpy(out.device, deviceId(), sizeof(out.device));
    out.store = readBook(book);
    if (out.store == Info::Store::Ready && book.current(key))
    {
        for (int i = 0; i < 4; ++i)
            snprintf(out.keyId + 2 * i, 3, "%02x", key.lms[lms::keyIdAt + i]);
        out.next = key.next;
        out.total = 1u << lms::height(key.lms);
    }
    else if (out.store == Info::Store::Ready)
        out.store = Info::Store::Empty;
    out.trial = shown;
    return out;
}

Receiver::Taken offer(std::string_view sentBy, std::string_view content, std::string_view number)
{
    char from[callSize + 1], text[replyChars + 1];
    if (content.empty() || content.size() >= sizeof(text) || sentBy.size() >= sizeof(from))
        return Receiver::Taken::Chat;
    snprintf(from, sizeof(from), "%.*s", static_cast<int>(sentBy.size()), sentBy.data());
    if (content[0] == 'A' && config.message_commands == CommandMode::Insecure)
    {
        std::lock_guard<fw::TaskMutex> lock(guard);
        if (!plain)
            plain.reset(new (std::nothrow) PlainReceiver);
        return plain ? plain->receive(from, content, number, millis()) : Receiver::Taken::Chat;
    }
    if (content[0] != '#')
        return Receiver::Taken::Chat;
    snprintf(text, sizeof(text), "%.*s", static_cast<int>(content.size()), content.data());
    std::lock_guard<fw::TaskMutex> lock(guard);
    if (sender)
        sender->receive(from, text, millis()); // An answer is shown as chat too.
    if (config.message_commands == CommandMode::Off)
        return Receiver::Taken::Chat;
    const Receiver::Taken confirmed = confirmation.receive(from, text, millis());
    if (confirmed != Receiver::Taken::Chat || unusable)
        return confirmed;
    if (!receiver)
    {
        Key key;
        unusable = readBook(flash.book) != Info::Store::Ready || !flash.book.current(key);
        if (!unusable)
        {
            receiver.reset(new (std::nothrow) Receiver(key, deviceId(), flash));
            fw::memory::noteBlock("Signed commands", receiver.get(), sizeof(Receiver));
        }
        if (!receiver)
            return Receiver::Taken::Chat;
    }
    return receiver->receive(config.msg_mycall, from, text, millis());
}

// What a batch or a confirmation asks for now. Not inlined: the second Event would
// stay on the stack below the command that service() runs.
__attribute__((noinline)) static Event nextEvent(uint32_t now)
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    if (config.message_commands == CommandMode::Off)
        dropReceiver();
    if (config.message_commands != CommandMode::Insecure)
        plain.reset();
    Event event = confirmation.poll();
    if (event.kind == Event::Kind::None && plain)
        event = plain->poll(session.ready());
    if (event.kind == Event::Kind::None && receiver && session.readyForSigned())
    {
        const time_t clock = time(nullptr);
        event = receiver->poll(now, clock > 1700000000 ? clock : 0);
    }
    return event;
}

void service()
{
    static uint32_t last = 0;
    const uint32_t now = millis();
    if (now - last < 250)
        return;
    last = now;
    // Before nextEvent(), so that no command waits outside of the receivers.
    const std::unique_lock<fw::TaskMutex> mine(turn, std::try_to_lock);
    if (!mine)
        return; // The owner is at work.
    static bool begun = false;
    if (!begun)
    {
        session.begin(now, strangersStarted(), esp_random());
        begun = true;
    }
    warnOften(now);
    char text[replyChars + 1], to[callSize] = "";
    const bool idle = ::txIdle();
    const Event event = nextEvent(now);
    {
        std::lock_guard<fw::TaskMutex> lock(guard);
        if (sender && sender->poll(now, idle, text))
            strcpy(to, sender->target());
    }
    if (to[0])
        sendAPRSMessageOnce(to, text);
    session.handle(event, now);
    session.poll(now);
    std::lock_guard<fw::TaskMutex> lock(guard);
    confirmation.follow(session.confirmable());
    shown = session.status(now);
}

PasteError sendPasted(const char *text, size_t size, const char *target, uint32_t pace, unsigned &line)
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    line = 0;
    if (!sender)
    {
        sender.reset(new (std::nothrow) BatchSender);
        fw::memory::noteBlock("Signed batch sender", sender.get(), sizeof(BatchSender));
    }
    if (!sender)
        return PasteError::NoMemory;
    const PasteError error = sender->load(text, size, target, config.msg_mycall, line);
    if (error == PasteError::None)
        sender->start(pace, millis());
    return error;
}

PasteError sendConfirmation(const char *text, size_t size)
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    return sender ? sender->confirm(text, size, millis()) : PasteError::NoParts;
}

void cancelSending()
{
    std::lock_guard<fw::TaskMutex> lock(guard);
    if (sender)
        sender->cancel(millis());
}

void sending(Sending &out)
{
    out = {};
    std::lock_guard<fw::TaskMutex> lock(guard);
    if (!sender)
        return;
    out.progress = sender->progress(millis());
    strlcpy(out.answer, out.progress.answer, sizeof(out.answer));
    strlcpy(out.target, sender->target(), sizeof(out.target));
    out.progress.answer = out.answer;
}
} // namespace fw::signed_at
