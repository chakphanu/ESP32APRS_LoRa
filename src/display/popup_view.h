#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string_view>

struct pbuf_t;
struct Telemetry_struct;

// What a popup shows, without where. The same for every panel. No display,
// clock, setting or lock: tests/popup checks it through the real renderer.
namespace fw::display {

enum class PopupItem : uint8_t
{
    Temperature,
    Humidity,
    Pressure,
    Rain,
    Light,
    Wind,
    WaveTemperature,
    Wave,
    Place, // Latitude and longitude, with a label of their own.
    Distance,
    Detail,
};

struct PopupRow
{
    PopupItem item;
    const char *label; // Static text, or empty.
    char text[24];
};

struct PopupView
{
    enum class Body : uint8_t
    {
        Status,
        Query,
        Message,
        Telemetry,
        Weather,
        Station,
    };
    Body body;

    char symbol[2]; // Table or overlay, and code.
    char title[12]; // The call sign, or the name of the object or item.
    char sender[12]; // Who sent the object or item, else empty.

    // Status, query and message. The text belongs to the packet.
    std::string_view text;
    char recipient[12];
    char number[6]; // Message number, or empty.

    // Telemetry
    struct Cell
    {
        double value; // After the equation of the station.
        char name[10];
        char unit[10];
        bool known;
    } cells[5];
    char owner[10]; // Only if it is not the sender.
    bool hasBits;
    uint8_t bits; // B1 is the most significant bit.

    // Weather and station
    PopupRow rows[14];
    uint8_t rowCount;
    bool hasPosition;
    char distance[12]; // From the reference position.
    bool hasBearing;
    double bearing; // Degrees, clockwise from the top of the panel.
};

// Where distance and bearing start.
struct PopupBase
{
    double latitude, longitude;
};

struct PopupInput
{
    const char *call; // Sender of the packet.
    const pbuf_t &packet;
    const Telemetry_struct *telemetry; // Needed if popupNeedsTelemetry().
    const PopupBase *base;             // Null if it is not known.
    double heading;                    // Direction at the top of the panel. North is 0.
};

// False for a killed object or item, which leaves the screen (APRS101 page
// 57), and for ACK and REJ.
bool popupWanted(const pbuf_t &packet);
bool popupNeedsTelemetry(const pbuf_t &packet);
// False if the packet has a position that is more than limit km away. A limit of 0 is
// none, and a distance that is not known is in range.
bool popupInRange(const pbuf_t &packet, const PopupBase *base, uint32_t limit);
// The view borrows text from the packet.
void formatPopup(const PopupInput &input, PopupView &view);

// One channel in at most width characters, with up to two decimals. If they do not
// fit, the name is cut to three characters, then the unit goes, then the rest of the
// name, then the decimals. A number that is still too long is rounded to one digit,
// like 1e+06. Shorter than -1e+06 it cannot be.
struct PopupCellText
{
    char text[48];
};
PopupCellText popupCellText(const PopupView::Cell &cell, bool named, size_t width);

// The kind of a transmission: an action with its target, or one short word.
struct TxPopupWords
{
    const char *action, *target, *brief;
};
TxPopupWords txPopupWords(uint8_t channel);
// Take the next line that is not empty. False at the end.
bool nextPopupLine(std::string_view &rest, std::string_view &line);

} // namespace fw::display
