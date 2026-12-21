// Host tests for the UI position decisions in include/position/ui.h and the
// base capture in src/position/ui.cpp. GNSS reads and the settings mutex are
// replaced by in-process fakes; nothing here touches hardware.
#include "config.h"
#include "config_persistence.h"
#include "position/gnss.h"
#include "position/ui.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using fw::data::ReadStatus;
using fw::position::PositionData;
using fw::position::PositionSnapshot;
using fw::position::UiBase;

Configuration config{};

namespace {

struct GnssFake
{
    ReadStatus status = ReadStatus::Empty;
    PositionSnapshot snapshot{};
    int reads = 0;
} gnssFake;

// A non-recursive mutex taken without waiting, like the settings data mutex.
struct SettingsFake
{
    bool available = true;
    bool held = false;
    int takes = 0;
    int gives = 0;
} settingsFake;

PositionData fix(double latitude, double longitude)
{
    PositionData value{};
    value.latitude = latitude;
    value.longitude = longitude;
    value.source = fw::position::Source::Gnss;
    value.valid = true;
    return value;
}

void reset(ReadStatus status, const PositionData &value)
{
    gnssFake = GnssFake{};
    gnssFake.status = status;
    gnssFake.snapshot.value = value;
    settingsFake = SettingsFake{};
    config.igate_lat = 13.75f;
    config.igate_lon = 100.5f;
}

} // namespace

namespace fw::gnss {

// Only the bounded read is defined, so a wait-0 copyLatest call fails to link.
fw::data::ReadStatus capturePosition(fw::position::PositionSnapshot &out)
{
    ++gnssFake.reads;
    if (gnssFake.status == ReadStatus::Ok)
        out = gnssFake.snapshot;
    return gnssFake.status;
}

} // namespace fw::gnss

namespace fw::settings {

bool editsAvailable()
{
    return settingsFake.available;
}

Edit::Edit(bool wait)
{
    assert(!wait);
    if (settingsFake.available && !settingsFake.held)
    {
        settingsFake.held = true;
        ++settingsFake.takes;
        locked_ = true;
    }
}

Edit::~Edit()
{
    unlock();
}

void Edit::unlock()
{
    if (locked_)
    {
        assert(settingsFake.held);
        settingsFake.held = false;
        ++settingsFake.gives;
        locked_ = false;
    }
}

} // namespace fw::settings

static void testUnavailableText()
{
    assert(std::strcmp(fw::position::kUiUnavailable, "--") == 0);
}

static void testFieldsNeedOkRead()
{
    PositionData all = fix(1, 2);
    all.altitudeValid = all.dateValid = all.timeValid = true;
    all.qualityValid = all.motionValid = true;
    for (ReadStatus status : {ReadStatus::Busy, ReadStatus::Empty, ReadStatus::ConfigChanged})
    {
        const auto shown = fw::position::uiFields(status, all);
        assert(!shown.location && !shown.altitude && !shown.quality && !shown.motion);
        assert(!shown.date && !shown.time);
    }

    const auto shown = fw::position::uiFields(ReadStatus::Ok, all);
    assert(shown.location && shown.altitude && shown.quality && shown.motion && shown.date && shown.time);
}

static void testFieldsFollowValidBits()
{
    // GGA before RMC: time without date. Each value follows its own bit.
    PositionData value{};
    value.timeValid = true;
    auto shown = fw::position::uiFields(ReadStatus::Ok, value);
    assert(!shown.location && !shown.altitude && !shown.date && shown.time);
    // Zero SAT, HDOP, speed and course before their first commit are
    // placeholders, so an Ok read must not show them.
    assert(!shown.quality && !shown.motion);

    // A GGA-only receiver: fix, altitude, SAT and HDOP, never speed or course.
    value = PositionData{};
    value.valid = value.altitudeValid = value.qualityValid = true;
    shown = fw::position::uiFields(ReadStatus::Ok, value);
    assert(shown.location && shown.altitude && shown.quality && !shown.motion);

    // No fix yet, but a no-fix GGA reported satellites and HDOP.
    value = PositionData{};
    value.qualityValid = true;
    shown = fw::position::uiFields(ReadStatus::Ok, value);
    assert(!shown.location && shown.quality && !shown.motion);

    // RMC with fix: motion follows its own bit, not the location bit.
    value = PositionData{};
    value.motionValid = true;
    shown = fw::position::uiFields(ReadStatus::Ok, value);
    assert(!shown.location && shown.motion && !shown.quality);

    value = PositionData{};
    value.dateValid = true;
    value.altitudeValid = true;
    shown = fw::position::uiFields(ReadStatus::Ok, value);
    assert(!shown.location && shown.altitude && shown.date && !shown.time);
}

static void testBaseSelection()
{
    const PositionData valid = fix(1, 2);
    const PositionData noFix{};
    assert(fw::position::selectUiBase(ReadStatus::Ok, valid) == UiBase::Gnss);
    assert(fw::position::selectUiBase(ReadStatus::Ok, noFix) == UiBase::Fixed);
    // Empty ignores the value: nothing was published.
    assert(fw::position::selectUiBase(ReadStatus::Empty, valid) == UiBase::Fixed);
    assert(fw::position::selectUiBase(ReadStatus::Busy, valid) == UiBase::Unavailable);
    assert(fw::position::selectUiBase(ReadStatus::Busy, noFix) == UiBase::Unavailable);
    assert(fw::position::selectUiBase(ReadStatus::ConfigChanged, valid) == UiBase::Unavailable);
}

static void testCaptureGnss()
{
    reset(ReadStatus::Ok, fix(18.5, 99.25));
    double latitude = -1, longitude = -1;
    assert(fw::position::captureUiBasePosition(latitude, longitude));
    assert(latitude == 18.5 && longitude == 99.25);
    assert(gnssFake.reads == 1);
    // A GNSS base never touches the settings lock.
    assert(settingsFake.takes == 0);
}

static void testCaptureFixedWithoutFix()
{
    for (ReadStatus status : {ReadStatus::Ok, ReadStatus::Empty})
    {
        reset(status, PositionData{});
        double latitude = -1, longitude = -1;
        assert(fw::position::captureUiBasePosition(latitude, longitude));
        assert(latitude == 13.75 && longitude == 100.5);
        assert(gnssFake.reads == 1);
        assert(settingsFake.takes == 1 && settingsFake.gives == 1 && !settingsFake.held);
    }
}

static void testBusyNeverFallsBack()
{
    reset(ReadStatus::Busy, fix(18.5, 99.25));
    double latitude = -1, longitude = -2;
    assert(!fw::position::captureUiBasePosition(latitude, longitude));
    assert(latitude == -1 && longitude == -2);
    assert(gnssFake.reads == 1);
    assert(settingsFake.takes == 0);
}

static void testSettingsBusy()
{
    reset(ReadStatus::Empty, PositionData{});
    settingsFake.held = true; // another task is editing
    double latitude = -1, longitude = -2;
    assert(!fw::position::captureUiBasePosition(latitude, longitude));
    assert(latitude == -1 && longitude == -2);
    assert(settingsFake.takes == 0 && settingsFake.held);
}

static void testNestedGuardFailsInsteadOfBlocking()
{
    // Calling with a Read already held by the same task: the inner try-lock
    // of a non-recursive mutex fails, so the base reads as unavailable.
    reset(ReadStatus::Ok, PositionData{});
    {
        const fw::settings::Read outer;
        assert(outer);
        double latitude = -1, longitude = -2;
        assert(!fw::position::captureUiBasePosition(latitude, longitude));
        assert(latitude == -1 && longitude == -2);
    }
    assert(!settingsFake.held && settingsFake.takes == 1 && settingsFake.gives == 1);
}

static void testSettingsUnavailable()
{
    // No data mutex: boot settings are read-only and used directly.
    reset(ReadStatus::Empty, PositionData{});
    settingsFake.available = false;
    double latitude = -1, longitude = -2;
    assert(fw::position::captureUiBasePosition(latitude, longitude));
    assert(latitude == 13.75 && longitude == 100.5);
}

int main()
{
    testUnavailableText();
    testFieldsNeedOkRead();
    testFieldsFollowValidBits();
    testBaseSelection();
    testCaptureGnss();
    testCaptureFixedWithoutFix();
    testBusyNeverFallsBack();
    testSettingsBusy();
    testNestedGuardFailsInsteadOfBlocking();
    testSettingsUnavailable();
    std::puts("position_ui: all tests passed");
    return 0;
}
