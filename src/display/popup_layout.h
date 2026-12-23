#pragma once

#include "driver.h"

// Where and in which colour each panel draws the parts of a popup.
namespace fw::display {

struct At
{
    int16_t x, y;
};

struct Box
{
    int16_t x, y, w, h, radius;
};

// A line under the distance, with a mark at both ends.
struct Scale
{
    int16_t line, marks, width;
};

// A row with an icon left of its text.
struct Column
{
    int16_t icon, text;
};

struct PopupLayout
{
    struct
    {
        uint16_t symbol, title, value, compass, distance;
    } colour;

    // Received packets
    At title;
    Box frame, bar;                                 // Outline of a text, and its heading
    At status, query, message, number, telemetry;   // Texts in the heading
    const char *ownerPrefix;                        // Telemetry of another station
    At owner;
    At statusText, queryText, recipient, messageText;
    At cells[5];
    int16_t cellWidth, lastCellWidth; // Characters
    bool cellNames;
    At bits;

    // Weather and station
    int16_t ruler;  // Length of the line below the title
    int16_t divider; // Left of the rows
    int16_t firstRow, rowHeight;
    Box sender;
    At senderText;
    Column temperature, humidity, weather, wind, waveTemperature;
    bool humidityBesideTemperature;
    int16_t wave, place, placeValue, detail;
    bool placeValueEndsThere; // placeValue is the right edge
    bool compass;
    int16_t compassRadius;
    At weatherCompass, stationCompass;
    Scale weatherScale, stationScale;
    At weatherDistance, stationDistance;
    const char *stationDistanceLabel;

    // Transmitted packets
    struct
    {
        uint16_t name, action;
        At title;
        Box frame, bar;
        At heading;
        int16_t actionX[4]; // By TXCH_*
        int16_t actionY;
        At target;
        At lines;
        int16_t lineHeight;
    } tx;
};

inline constexpr PopupLayout colourLayout = {
    .colour = {ST77XX_BLUE, ST77XX_RED, ST77XX_CYAN, ST77XX_GREEN, ST77XX_ORANGE},
    .title = {20, 13},
    .frame = {0, 16, 160, 64, 5},
    .bar = {1, 17, 158, 10, 2},
    .status = {58, 18},
    .query = {58, 18},
    .message = {58, 18},
    .number = {100, 18},
    .telemetry = {50, 18},
    .ownerPrefix = "TLM ",
    .owner = {50, 18},
    .statusText = {2, 30},
    .queryText = {2, 30},
    .recipient = {2, 30},
    .messageText = {2, 40},
    .cells = {{2, 28}, {81, 28}, {2, 37}, {81, 37}, {2, 46}},
    .cellWidth = 12,
    .lastCellWidth = 26,
    .cellNames = true,
    .bits = {4, 55},
    .ruler = 160,
    .divider = 53,
    .firstRow = 18,
    .rowHeight = 9,
    .sender = {61, 16, 99, 9, 2},
    .senderText = {63, 17},
    .temperature = {61, 68},
    .humidity = {115, 122},
    .weather = {61, 68},
    .wind = {61, 68},
    .waveTemperature = {61, 68},
    .humidityBesideTemperature = true,
    .wave = 68,
    .place = 60,
    .placeValue = 85,
    .detail = 61,
    .placeValueEndsThere = false,
    .compass = true,
    .compassRadius = 20,
    .weatherCompass = {25, 37},
    .stationCompass = {25, 43},
    .weatherScale = {73, 68, 55},
    .stationScale = {},
    .weatherDistance = {4, 65},
    .stationDistance = {0, 70},
    .stationDistanceLabel = "DX:",
    .tx = {
        .name = ST77XX_BLUE,
        .action = ST77XX_RED,
        .title = {0, 14},
        .frame = {0, 18, 160, 62, 5},
        .bar = {1, 19, 158, 10, 2},
        .heading = {50, 22},
        .actionX = {5, 3, 3, 3},
        .actionY = 52,
        .target = {15, 67},
        .lines = {60, 35},
        .lineHeight = 10,
    },
};
inline constexpr PopupLayout smallLayout = {
    .colour = {WHITE, WHITE, WHITE, WHITE, WHITE},
    .title = {16, 4},
    .frame = {},
    .bar = {0, 0, 72, 9, 0},
    .status = {10, 1},
    .query = {10, 1},
    .message = {10, 1},
    .number = {},
    .telemetry = {10, 1},
    .ownerPrefix = "T:",
    .owner = {0, 1},
    .statusText = {0, 10},
    .queryText = {2, 10},
    .recipient = {},
    .messageText = {2, 10},
    .cells = {{0, 12}, {36, 12}, {0, 22}, {36, 22}, {0, 32}},
    .cellWidth = 5,
    .lastCellWidth = 12,
    .cellNames = false,
    .bits = {},
    .ruler = 70,
    .divider = 0,
    .firstRow = 17,
    .rowHeight = 8,
    .sender = {},
    .senderText = {},
    .temperature = {0, 8},
    .humidity = {0, 8},
    .weather = {0, 8},
    .wind = {0, 7},
    .waveTemperature = {51, 0},
    .humidityBesideTemperature = false,
    .wave = 0,
    .place = 0,
    .placeValue = 72,
    .detail = 0,
    .placeValueEndsThere = true,
    .compass = false,
    .compassRadius = 0,
    .weatherCompass = {},
    .stationCompass = {},
    .weatherScale = {},
    .stationScale = {},
    .weatherDistance = {},
    .stationDistance = {},
    .stationDistanceLabel = "",
    .tx = {
        .name = BLACK,
        .action = WHITE,
        .title = {0, 1},
        .frame = {},
        .bar = {0, 0, 72, 9, 0},
        .heading = {},
        .actionX = {10, 15, 10, 0},
        .actionY = 30,
        .target = {},
        .lines = {},
        .lineHeight = 0,
    },
};
inline constexpr PopupLayout oledLayout = {
    .colour = {WHITE, WHITE, WHITE, WHITE, WHITE},
    .title = {20, 13},
    .frame = {0, 16, 128, 48, 5},
    .bar = {1, 17, 126, 10, 2},
    .status = {48, 18},
    .query = {48, 18},
    .message = {36, 18},
    .number = {84, 18},
    .telemetry = {40, 18},
    .ownerPrefix = "TLM ",
    .owner = {40, 18},
    .statusText = {2, 30},
    .queryText = {2, 30},
    .recipient = {2, 30},
    .messageText = {2, 40},
    .cells = {{2, 28}, {65, 28}, {2, 37}, {65, 37}, {2, 46}},
    .cellWidth = 10,
    .lastCellWidth = 20,
    .cellNames = true,
    .bits = {4, 55},
    .ruler = 128,
    .divider = 48,
    .firstRow = 18,
    .rowHeight = 9,
    .sender = {51, 16, 77, 9, 2},
    .senderText = {53, 17},
    .temperature = {51, 58},
    .humidity = {93, 99},
    .weather = {51, 58},
    .wind = {51, 58},
    .waveTemperature = {51, 58},
    .humidityBesideTemperature = true,
    .wave = 58,
    .place = 50,
    .placeValue = 128,
    .detail = 51,
    .placeValueEndsThere = true,
    .compass = true,
    .compassRadius = 15,
    .weatherCompass = {25, 37},
    .stationCompass = {25, 37},
    .weatherScale = {63, 58, 45},
    .stationScale = {55, 55, 45},
    .weatherDistance = {4, 55},
    .stationDistance = {4, 57},
    .stationDistanceLabel = "",
    .tx = {
        .name = WHITE,
        .action = WHITE,
        .title = {0, 14},
        .frame = {0, 16, 128, 48, 5},
        .bar = {1, 17, 126, 10, 2},
        .heading = {40, 18},
        .actionX = {5, 3, 3, 3},
        .actionY = 42,
        .target = {15, 57},
        .lines = {50, 30},
        .lineHeight = 9,
    },
};

inline constexpr const PopupLayout &popupLayout = panelKind == PanelKind::Colour      ? colourLayout
                                                  : panelKind == PanelKind::SmallOled ? smallLayout
                                                                                      : oledLayout;

} // namespace fw::display
