#if defined OLED || defined ST7735_160x80
#include "main.h"
#include "aprs/beacon.h"
#include "aprs/symbol.h"
#include "compass.h"
#include "fonts.h"
#include "parse_aprs.h"
#include "popup_layout.h"
#include "popup_view.h"
#include "position/ui.h"
#include "ui.h"

using namespace fw::display;

namespace {

constexpr const PopupLayout &layout = popupLayout;
constexpr bool smallPanel = SCREEN_HEIGHT < 64;
constexpr int charWidth = 6; // Of the small font, with the gap to the next.

// Only the display loop uses these. The view borrows text from the packet.
pbuf_t packet{};
TelemetryType telemetry{};
PopupView view{};

bool panelReady()
{
#ifdef OLED
    return oledInitialized();
#else
    return true;
#endif
}

// Only a received text goes on in the next line. Everything else ends at the
// edge instead of running over what is on the left.
void clearPanel()
{
    display.setTextWrap(false);
#ifdef OLED
    display.clearDisplay();
#else
    display.fillScreen(BLACK);
    ledcWrite(ST7735_LED_K_Pin, config.disp_brightness);
#endif
}

PopupResult flushPopup()
{
    display.setTextWrap(true); // As the pages expect it.
    return flushDisplay() ? PopupResult::Rendered : PopupResult::Deferred;
}

void print(std::string_view text)
{
    display.write(reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

void printAt(At at, std::string_view text)
{
    display.setCursor(at.x, at.y);
    print(text);
}

// A name in the bold font with the baseline at the given place, or in a narrow
// one if it is too long for that.
void printName(At at, std::string_view name)
{
    if (smallPanel)
        return printAt(at, name);
    int width = 0;
    for (const unsigned char c : name)
        if (c >= FreeSansBold9pt7b.first && c <= FreeSansBold9pt7b.last)
            width += FreeSansBold9pt7b.glyph[c - FreeSansBold9pt7b.first].xAdvance;
    if (at.x + width <= SCREEN_WIDTH)
    {
        display.setFont(&FreeSansBold9pt7b);
        printAt(at, name);
        return display.setFont();
    }
    const int size = at.x + 2 * charWidth * int(name.size()) <= SCREEN_WIDTH ? 2 : 1;
    display.setTextSize(size);
    printAt({at.x, int16_t(at.y + 1 - 7 * size)}, name);
    display.setTextSize(1);
}

// The outline with a white bar for the heading, which is black.
void drawFrame(const Box &frame, const Box &bar)
{
    if (frame.w)
        display.drawRoundRect(frame.x, frame.y, frame.w, frame.h, frame.radius, WHITE);
    display.fillRoundRect(bar.x, bar.y, bar.w, bar.h, bar.radius, WHITE);
}

void drawHeading(At at, std::string_view text)
{
    drawFrame(layout.frame, layout.bar);
    display.setTextColor(BLACK);
    printAt(at, text);
}

void drawSymbol(const char (&symbol)[2])
{
    char set = symbol[0];
    uint8_t index = symbol[1] - '!';
    if (index > 95)
        index = 0;
    if (set != '/' && set != '\\' && !fw::aprs::isSymbolOverlay(set))
    {
        set = 'N';
        index = '&' - '!';
    }
    display.drawYBitmap(0, 0, set == '/' ? Icon_TableA[index] : Icon_TableB[index], 16, 16, layout.colour.symbol);
    if (set != '/' && set != '\\')
    {
        display.drawChar(5, 4, set, BLACK, WHITE, 1);
        display.drawChar(6, 5, set, BLACK, WHITE, 1);
    }
}

void drawTitle()
{
    display.setTextSize(1);
    display.setTextColor(layout.colour.title);
    printName(layout.title, view.title);
}

void drawTelemetry()
{
    drawHeading(view.owner[0] ? layout.owner : layout.telemetry, view.owner[0] ? layout.ownerPrefix : "TELEMETRY");
    print(view.owner);
    display.setTextColor(WHITE);
    for (int i = 0; i < 5; ++i)
    {
        const int width = i < 4 ? layout.cellWidth : layout.lastCellWidth;
        printAt(layout.cells[i], popupCellText(view.cells[i], layout.cellNames, width).text);
    }
    if (smallPanel || !view.hasBits)
        return;
    printAt(layout.bits, "BIT");
    for (int i = 0; i < 8; ++i)
    {
        if (fw::aprs::telemetryBit(view.bits, i))
            display.fillCircle(30 + i * 12, layout.bits.y + 3, 3, WHITE);
        else
            display.drawCircle(30 + i * 12, layout.bits.y + 3, 3, WHITE);
    }
}

void drawText()
{
    const bool status = view.body == PopupView::Body::Status;
    drawHeading(status ? layout.status : layout.query, status ? "STATUS" : "?QUERY?");
    display.setTextColor(WHITE);
    display.setTextWrap(true);
    printAt(status ? layout.statusText : layout.queryText, view.text);
}

void drawMessage()
{
    drawHeading(layout.message, "MESSAGE");
    if (!smallPanel)
    {
        if (view.number[0])
        {
            printAt(layout.number, "{");
            print(view.number);
            print("}");
        }
        display.setTextColor(WHITE);
        printAt(layout.recipient, "To: ");
        print(view.recipient);
    }
    display.setTextColor(WHITE);
    display.setTextWrap(true);
    printAt(layout.messageText, "Msg: ");
    print(view.text);
}

void drawIcon(int x, int y, const uint8_t *icon) { display.drawYBitmap(x, y, icon, 5, 8, WHITE); }

// The colour of the current text is that of places and waves.
void drawRow(const PopupRow &row, int y, bool beside)
{
    static constexpr char sun[] = {0x0f, 0};
    const auto weather = [&](const Column &column, const uint8_t *icon) {
        display.setTextColor(WHITE);
        if (icon)
            drawIcon(column.icon, y, icon);
        else
            printAt({column.icon, int16_t(y)}, sun);
        printAt({column.text, int16_t(y)}, row.text);
    };
    switch (row.item)
    {
    case PopupItem::Temperature:
        return weather(layout.temperature, Temperature_Symbol);
    case PopupItem::Humidity:
        return weather(beside ? layout.humidity : layout.weather, Humidity_Symbol);
    case PopupItem::Pressure:
        return weather(layout.weather, Pressure_Symbol);
    case PopupItem::Rain:
        return weather(layout.weather, Rain_Symbol);
    case PopupItem::Light:
        return weather(layout.wind, nullptr);
    case PopupItem::Wind:
        return weather(layout.wind, Wind_Symbol);
    case PopupItem::WaveTemperature:
        drawIcon(layout.waveTemperature.icon, y, Temperature_Symbol);
        return printAt({layout.waveTemperature.text, int16_t(y)}, row.text);
    case PopupItem::Wave:
        return printAt({layout.wave, int16_t(y)}, row.text);
    case PopupItem::Place:
    case PopupItem::Distance:
    {
        // A long value takes the space of the end of its label.
        const int value = layout.placeValue - (layout.placeValueEndsThere ? charWidth * strlen(row.text) : 0);
        printAt({layout.place, int16_t(y)}, std::string_view(row.label).substr(0, (value - layout.place) / charWidth));
        return printAt({int16_t(value), int16_t(y)}, row.text);
    }
    case PopupItem::Detail:
        display.setTextColor(WHITE);
        return printAt({layout.detail, int16_t(y)}, row.text);
    }
}

void drawRows(int y)
{
    for (int i = 0; i < view.rowCount; ++i)
    {
        const auto &row = view.rows[i];
        if (row.item == PopupItem::Distance && layout.compass)
            continue; // It is below the compass.
        // Humidity shares the line of the temperature, if there is one.
        const bool beside = layout.humidityBesideTemperature && row.item == PopupItem::Humidity && i &&
                            view.rows[i - 1].item == PopupItem::Temperature;
        drawRow(row, beside ? y - layout.rowHeight : y, beside);
        if (!beside)
            y += layout.rowHeight;
    }
}

void drawCompass(uint16_t textColour, bool headingUp, double heading)
{
    const bool weather = view.body == PopupView::Body::Weather;
    display.setTextColor(textColour);
    if (!view.hasPosition)
    {
        if (weather)
            printAt({20, 30}, "NO\nPOSITION");
        return;
    }
    const At dial = weather ? layout.weatherCompass : layout.stationCompass;
    const Scale &scale = weather ? layout.weatherScale : layout.stationScale;
    const double north = heading > 0 ? 360 - heading : 0;
    compass_label(dial.x, dial.y, layout.compassRadius, north, layout.colour.compass);
    if (headingUp)
        printAt({0, 17}, "H");
    if (view.hasBearing)
        compass_arrow(dial.x, dial.y, layout.compassRadius - 3, view.bearing, layout.colour.compass);
    if (scale.width)
    {
        display.drawFastHLine(1, scale.line, scale.width, WHITE);
        display.drawFastVLine(1, scale.marks, 5, WHITE);
        display.drawFastVLine(1 + scale.width, scale.marks, 5, WHITE);
    }
    if (weather)
        return printAt(layout.weatherDistance, view.distance);
    display.setTextColor(layout.colour.distance);
    // The label stays only if both end left of the divider.
    const int length = strlen(layout.stationDistanceLabel) + strlen(view.distance);
    const bool labelled = layout.stationDistance.x + length * charWidth <= layout.divider + 1;
    printAt(layout.stationDistance, labelled ? layout.stationDistanceLabel : "");
    print(view.distance);
}

void drawData(bool headingUp, double heading)
{
    display.drawFastHLine(0, 16, layout.ruler, WHITE);
    if (layout.divider)
        display.drawFastVLine(layout.divider, 16, SCREEN_HEIGHT - 16, WHITE);
    uint16_t colour = layout.colour.value;
    int y = layout.firstRow;
    if (view.sender[0] && layout.sender.w)
    {
        y += layout.rowHeight;
        const Box &box = layout.sender;
        display.fillRoundRect(box.x, box.y, box.w, box.h, box.radius, WHITE);
        display.setTextColor(BLACK);
        printAt(layout.senderText, "By ");
        print(view.sender);
        colour = WHITE;
    }
    display.setTextColor(colour);
    drawRows(y);
    if (layout.compass)
        drawCompass(view.body == PopupView::Body::Weather ? uint16_t(WHITE) : colour, headingUp, heading);
}

// Load the packet of a TNC2 line and leave its sender in call. False if no
// popup is due.
bool loadPacket(const char *line, char (&call)[12])
{
    size_t length = strlen(line);
    const auto payload = fw::aprs::tnc2Payload(line, length);
    if (payload.source && *payload.info != '}')
    {
        length -= payload.source - line;
        line = payload.source;
    }
    const char *const callEnd = strchr(line, '>');
    if (!callEnd || callEnd - line < 3 || callEnd - line >= int(sizeof(call)))
        return false;
    memcpy(call, line, callEnd - line);
    call[callEnd - line] = '\0';

    packet.buf_len = sizeof(packet.data);
    packet.packet_len = std::min(length, sizeof(packet.data) - 1);
    memcpy(packet.data, line, packet.packet_len);
    packet.data[packet.packet_len] = '\0';
    // Every offset stays inside the data, also for a malformed line.
    const char *const colon = strchr(packet.data, ':');
    const int info = colon ? colon - packet.data : packet.packet_len - 1;
    int destination = callEnd - line;
    if (destination >= info)
        destination = 0;
    const char *const comma = strchr(packet.data + (callEnd - line), ',');
    const int end = comma && comma - packet.data <= info ? comma - packet.data : info;
    const char *const dash = strchr(packet.data + (callEnd - line), '-');
    packet.srccall_end = packet.data + destination;
    packet.dstname = packet.data + destination + 1;
    packet.dstname_len = end > destination ? end - destination : 0;
    packet.dstcall_end = packet.data + end;
    packet.dstcall_end_or_ssid = dash && dash - packet.data < destination + 10 ? dash : packet.dstcall_end;
    packet.info_start = packet.data + info + 1;
    return ParseAPRS::parse_aprs(&packet) && popupWanted(packet);
}

} // namespace

PopupResult dispTxWindow(txDisp txs)
{
    if (!config.tx_display)
        return PopupResult::Skipped;
    if (!panelReady())
        return PopupResult::Deferred;
    const unsigned long deadline = millis() + config.dispDelay * 1000;
    const TxPopupWords words = txPopupWords(txs.tx_ch);
    const auto &tx = layout.tx;

    clearPanel();
    if (smallPanel)
        drawFrame(tx.frame, tx.bar);
    display.setTextColor(tx.name);
    printName(tx.title, {txs.name, strnlen(txs.name, sizeof(txs.name) - 1)});

    display.setTextColor(tx.action);
    display.setFont(&FreeSerifItalic9pt7b);
    if (txs.tx_ch < std::size(tx.actionX))
        printAt({tx.actionX[txs.tx_ch], tx.actionY}, smallPanel ? words.brief : words.action);
    if (!smallPanel)
        printAt(tx.target, words.target);
    display.setFont();
    display.setTextColor(WHITE);

    if (!smallPanel)
    {
        drawFrame(tx.frame, tx.bar);
        display.setTextColor(BLACK);
        printAt(tx.heading, "TX STATUS");
        display.setTextColor(WHITE);
        std::string_view rest(txs.info, strnlen(txs.info, sizeof(txs.info))), line;
        for (At at = tx.lines; nextPopupLine(rest, line); at.y += tx.lineHeight)
            printAt(at, line.substr(0, (SCREEN_WIDTH + 1 - at.x) / charWidth)); // Whole characters only.
    }
    const PopupResult result = flushPopup();
    if (result == PopupResult::Rendered)
        timeHalfSec = deadline;
    return result;
}

PopupResult dispWindow(const char *line)
{
    if (!config.rx_display)
        return PopupResult::Skipped;
    if (!panelReady())
        return PopupResult::Deferred;
    char call[12];
    if (!loadPacket(line, call))
        return PopupResult::Skipped;

    // Take every value before the first drawing.
    PopupBase base;
    const bool haveBase = (packet.flags & F_HASPOS) &&
                          fw::position::captureUiBasePosition(base.latitude, base.longitude);
    if (!popupInRange(packet, haveBase ? &base : nullptr, config.filterDistant))
        return PopupResult::Skipped;
    if (popupNeedsTelemetry(packet))
        displayTelemetry(telemetry, line, strlen(line), packet);
    const bool headingUp = config.h_up;
    const double heading = headingUp ? SB_HEADING : 0;
    formatPopup({call, packet, &telemetry, haveBase ? &base : nullptr, heading}, view);

#ifdef OLED
    if (!sendOledCommand(0xE4))
        return PopupResult::Deferred;
    delay(10);
#endif
    clearPanel();
    timeHalfSec = millis() + config.dispDelay * 1000;
    // On the small panel a text needs the place of the symbol and the title.
    if (!smallPanel || view.body == PopupView::Body::Weather || view.body == PopupView::Body::Station)
    {
        drawSymbol(view.symbol);
        drawTitle();
    }
    switch (view.body)
    {
    case PopupView::Body::Status:
    case PopupView::Body::Query:
        drawText();
        break;
    case PopupView::Body::Message:
        drawMessage();
        break;
    case PopupView::Body::Telemetry:
        drawTelemetry();
        break;
    case PopupView::Body::Weather:
    case PopupView::Body::Station:
        drawData(headingUp, heading);
        break;
    }
    return flushPopup();
}
#endif
