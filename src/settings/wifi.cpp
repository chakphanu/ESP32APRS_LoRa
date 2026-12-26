#include "core/chip.h"
#include "core/features.h"
#include "core/table.h"
#include "commands/ble_power.h"
#include "config.h"
#include "network/tx_power.h"
#include "settings/groups.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fw::settings {
namespace {

// Both networks are bits of one byte.
template <uint8_t bit> bool isOn(const Configuration &c) { return c.wifi_mode & bit; }
template <uint8_t bit> void turn(Configuration &c, bool on)
{
    c.wifi_mode = on ? c.wifi_mode | bit : c.wifi_mode & ~bit;
}

struct Client
{
    bool enable;
    int8_t power;
};
constexpr Field clientFields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Client, enable)},
    {"wifi_power", nullptr, Kind::Number, 8, 78, Whole, SETTINGS_MEMBER(Client, power)},
};
// wifi_power_t, in quarters of a dBm.
constexpr Option powers[] = {{8, "2 dBm"}, {20, "5 dBm"}, {28, "7 dBm"}, {34, "8.5 dBm"}, {44, "11 dBm"},
                             {52, "13 dBm"}, {60, "15 dBm"}, {68, "17 dBm"}, {74, "18.5 dBm"}, {76, "19 dBm"}, {78, "19.5 dBm"}};

void narrowClient(unsigned index, const void *, Limits &limits)
{
    if (index == 1)
        limits.options = wifiPowerOptions;
}
void readClient(const void *live, void *draft, unsigned)
{
    const auto &c = *static_cast<const Configuration *>(live);
    // What the radio uses, so that an old value such as -4 (-1 dBm) saves again.
    *static_cast<Client *>(draft) = {isOn<WIFI_STA_FIX>(c), fw::network::txPower(c.wifi_power)};
}
void writeClient(void *live, const void *draft, unsigned)
{
    auto &c = *static_cast<Configuration *>(live);
    const auto &client = *static_cast<const Client *>(draft);
    turn<WIFI_STA_FIX>(c, client.enable);
    c.wifi_power = client.power;
}

// A shorter password than 8 characters would keep the own network from starting.
constexpr Field stationFields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(wifiSTA, enable)},
    {"network", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(wifiSTA, wifi_ssid)},
    {"wifi_password", nullptr, Kind::Secret, 8, 0, 0, SETTINGS_MEMBER(wifiSTA, wifi_pass)},
};

struct Own
{
    bool enable;
    char network[sizeof(Configuration::wifi_ap_ssid)];
    char password[sizeof(Configuration::wifi_ap_pass)];
};
constexpr Field ownFields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Own, enable)},
    {"network", nullptr, Kind::Text, 0, 0, Needed, SETTINGS_MEMBER(Own, network)},
    {"wifi_password", nullptr, Kind::Secret, 8, 0, 0, SETTINGS_MEMBER(Own, password)},
};
void readOwn(const void *live, void *draft, unsigned)
{
    const auto &c = *static_cast<const Configuration *>(live);
    auto &own = *static_cast<Own *>(draft);
    own.enable = isOn<WIFI_AP_FIX>(c);
    std::memcpy(own.network, c.wifi_ap_ssid, sizeof(own.network));
    std::memcpy(own.password, c.wifi_ap_pass, sizeof(own.password));
}
void writeOwn(void *live, const void *draft, unsigned)
{
    auto &c = *static_cast<Configuration *>(live);
    const auto &own = *static_cast<const Own *>(draft);
    turn<WIFI_AP_FIX>(c, own.enable);
    std::memcpy(c.wifi_ap_ssid, own.network, sizeof(own.network));
    std::memcpy(c.wifi_ap_pass, own.password, sizeof(own.password));
}

struct Bluetooth
{
    bool enable;
    uint8_t protocol;
    int8_t power;
    char name[sizeof(Configuration::bt_name)];
    char pin[11]; // any number that an AT command can store
    char service[sizeof(Configuration::bt_uuid)], receive[sizeof(Configuration::bt_uuid)], send[sizeof(Configuration::bt_uuid)];
};
constexpr Field allBluetoothFields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Bluetooth, enable)},
    {"bt_mode", nullptr, Kind::Number, 0, 3, Whole, SETTINGS_MEMBER(Bluetooth, protocol)},
    {"bt_name", nullptr, Kind::Text, 0, 0, Needed, SETTINGS_MEMBER(Bluetooth, name)},
    {"bt_pin", nullptr, Kind::Secret, 6, 6, Digits, SETTINGS_MEMBER(Bluetooth, pin)},
    fw::table::from<Field>(!fw::chip::esp32),
    {"bt_power", nullptr, Kind::Number, fw::ble::lowestPower, fw::ble::highestPower, Whole, SETTINGS_MEMBER(Bluetooth, power)},
    {"bt_service", nullptr, Kind::Text, 36, 0, Needed | Advanced, SETTINGS_MEMBER(Bluetooth, service)},
    {"bt_receive", nullptr, Kind::Text, 36, 0, Needed | Advanced, SETTINGS_MEMBER(Bluetooth, receive)},
    {"bt_send", nullptr, Kind::Text, 36, 0, Needed | Advanced, SETTINGS_MEMBER(Bluetooth, send)},
    fw::table::from<Field>(true),
};
constexpr auto bluetoothFields = fw::table::kept<allBluetoothFields>();
static_assert(sizeof(Bluetooth) <= maxDraft);

constexpr Option blePowers[] = {{-12, "-12 dBm"}, {-9, "-9 dBm"}, {-6, "-6 dBm"}, {-3, "-3 dBm"},
                                {0, "0 dBm"}, {3, "3 dBm"}, {6, "6 dBm"}, {9, "9 dBm"}};
void narrowBluetooth(unsigned index, const void *, Limits &limits)
{
    if (!std::strcmp(bluetoothFields[index].key, "bt_power"))
        limits.options = blePowerOptions;
}

// 0 stands for no PIN.
void pinText(uint32_t pin, char (&text)[11])
{
    std::memset(text, 0, sizeof(text));
    if (pin)
        std::snprintf(text, sizeof(text), "%06lu", static_cast<unsigned long>(pin));
}
void readBluetooth(const void *live, void *draft, unsigned)
{
    const auto &c = *static_cast<const Configuration *>(live);
    auto &bt = *static_cast<Bluetooth *>(draft);
    bt.enable = c.bt_master;
    bt.protocol = c.bt_mode;
    bt.power = fw::ble::txPower(c.bt_power);
    std::memcpy(bt.name, c.bt_name, sizeof(bt.name));
    pinText(c.bt_pin, bt.pin);
    if constexpr (!fw::chip::esp32)
    {
        std::memcpy(bt.service, c.bt_uuid, sizeof(bt.service));
        std::memcpy(bt.receive, c.bt_uuid_rx, sizeof(bt.receive));
        std::memcpy(bt.send, c.bt_uuid_tx, sizeof(bt.send));
    }
}
void writeBluetooth(void *live, const void *draft, unsigned)
{
    auto &c = *static_cast<Configuration *>(live);
    const auto &bt = *static_cast<const Bluetooth *>(draft);
    c.bt_master = bt.enable;
    c.bt_mode = bt.protocol;
    c.bt_power = bt.power;
    std::memcpy(c.bt_name, bt.name, sizeof(bt.name));
    c.bt_pin = std::strtoul(bt.pin, nullptr, 10);
    if constexpr (!fw::chip::esp32)
    {
        std::memcpy(c.bt_uuid, bt.service, sizeof(bt.service));
        std::memcpy(c.bt_uuid_rx, bt.receive, sizeof(bt.receive));
        std::memcpy(c.bt_uuid_tx, bt.send, sizeof(bt.send));
    }
}

} // namespace

extern const Options wifiPowerOptions{powers, sizeof(powers) / sizeof(powers[0])};
extern const Options blePowerOptions{blePowers, sizeof(blePowers) / sizeof(blePowers[0])};
extern const Group wifiGroup{clientFields, 2, sizeof(Client), narrowClient, readClient, writeClient};
extern const Group wifiStationGroup{stationFields, 3, sizeof(wifiSTA)};
extern const Group wifiOwnGroup{ownFields, 3, sizeof(Own), nullptr, readOwn, writeOwn};
extern const Group bluetoothGroup{bluetoothFields.data(), bluetoothFields.size(), sizeof(Bluetooth), narrowBluetooth,
                                  readBluetooth, writeBluetooth};

} // namespace fw::settings
