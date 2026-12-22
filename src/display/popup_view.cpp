#include "popup_view.h"
#include "aprs/history.h"
#include "aprs/phg.h"
#include "display/queue.h"
#include "parse_aprs.h"
#include "position/ui.h"

#include <algorithm>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace fw::display {
namespace {

template <size_t N> void copy(char (&out)[N], std::string_view text)
{
    out[text.copy(out, N - 1)] = '\0';
}

// Up to the end or to a NUL that the packet carries.
std::string_view packetText(const char *text, int length)
{
    return text && length > 0 ? std::string_view(text, strnlen(text, length)) : std::string_view();
}

const char *compassPoint(unsigned degrees)
{
    static const char *const names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return names[(degrees + 22) / 45 % 8];
}

class Rows
{
public:
    explicit Rows(PopupView &view) : view(view) { view.rowCount = 0; }

    void add(PopupItem item, const char *format, ...) __attribute__((format(printf, 3, 4)))
    {
        va_list values;
        va_start(values, format);
        write(item, "", format, values);
        va_end(values);
    }

    void place(PopupItem item, const char *label, const char *format, ...) __attribute__((format(printf, 4, 5)))
    {
        va_list values;
        va_start(values, format);
        write(item, label, format, values);
        va_end(values);
    }

private:
    void write(PopupItem item, const char *label, const char *format, va_list values)
    {
        if (view.rowCount == std::size(view.rows))
            return;
        PopupRow &row = view.rows[view.rowCount++];
        row.item = item;
        row.label = label;
        vsnprintf(row.text, sizeof(row.text), format, values);
    }

    PopupView &view;
};

void waveRows(const fap_wave_report_t &wave, Rows &rows)
{
    if (wave.flags & O_TEMP)
        rows.add(PopupItem::WaveTemperature, "%.2fC", wave.Temp);
    if (wave.flags & O_HS)
        rows.add(PopupItem::Wave, "Hs:%.1f M", wave.Hs / 100);
    if (wave.flags & O_TZ)
        rows.add(PopupItem::Wave, "Tz: %.1f S", wave.Tz);
    if (wave.flags & O_BAT)
        rows.add(PopupItem::Wave, "BAT: %.2fV", wave.Bat);
}

// These rows have at most eleven characters, as the panels have room for.
void weatherRows(const fap_wx_report_t &wx, Rows &rows)
{
    if (wx.flags & W_TEMP)
        rows.add(PopupItem::Temperature, "%.1fC", wx.temp);
    if (wx.flags & W_HUM)
        rows.add(PopupItem::Humidity, wx.humidity_tenths ? "%.1f%%" : "%.0f%%", wx.humidity);
    if (wx.flags & W_BAR)
        rows.add(PopupItem::Pressure, "%.1fhPa", wx.pressure);
    if (wx.flags & W_R24H)
        rows.add(PopupItem::Rain, "%.1fmm.", wx.rain_24h);
    if ((wx.flags & W_PAR) && (wx.flags & W_UV))
        rows.add(PopupItem::Light, wx.luminosity > 999 && wx.uv > 9 ? "%uW/mUV%u" : "%uW/m UV%u", wx.luminosity, wx.uv);
    else if (wx.flags & W_PAR)
        rows.add(PopupItem::Light, "%uW/m", wx.luminosity);
    if (wx.flags & W_WS)
        rows.add(PopupItem::Wind, wx.wind_speed < 99.95 ? "%.1fkPh(%s)" : "%.0fkPh(%s)", wx.wind_speed,
                 wx.flags & W_WD ? compassPoint(wx.wind_dir) : fw::position::kUiUnavailable);
}

void stationRows(const pbuf_t &packet, const PopupView &view, Rows &rows)
{
    rows.place(PopupItem::Place, "LAT:", "%.5f", packet.lat);
    rows.place(PopupItem::Place, "LON:", "%.5f", packet.lng);
    rows.place(PopupItem::Distance, "DX: ", "%s", view.distance);
    if (packet.flags & F_CSRSPD)
    {
        rows.add(PopupItem::Detail, "SPD %.1fkPh", packet.speed);
        rows.add(PopupItem::Detail, "CSD %u(%s)", packet.course, compassPoint(packet.course));
    }
    if (packet.flags & F_ALT)
        rows.add(PopupItem::Detail, "ALT %.1fM", packet.altitude);
    if (packet.flags & F_PHG)
    {
        const auto phg = fw::aprs::decodePhg(packet.phg);
        if (phg.heightFeet >= 0)
            rows.add(PopupItem::Detail, "PHG %dM.", int(phg.heightMeters()));
        if (phg.powerWatts >= 0)
            rows.add(PopupItem::Detail, "PWR %dWatt", int(phg.powerWatts));
        if (phg.gainDb >= 0)
            rows.add(PopupItem::Detail, "ANT %ddBi", int(phg.gainDb));
    }
    if (packet.flags & F_RNG)
        rows.add(PopupItem::Detail, "RNG %uKm", packet.radio_range);
}

double distanceTo(const pbuf_t &packet, const PopupBase &base)
{
    return ParseAPRS::distance(base.longitude, base.latitude, packet.lng, packet.lat);
}

void setBearing(const PopupInput &input, PopupView &view)
{
    const pbuf_t &packet = input.packet;
    view.hasBearing = input.base != nullptr;
    if (!input.base)
    {
        copy(view.distance, fw::position::kUiUnavailable);
        return;
    }
    const double km = distanceTo(packet, *input.base);
    // With ambiguity the station is somewhere in an area (APRS101 page 24): 185 m
    // for one digit, 1.85 km for two.
    const bool wide = packet.pos_ambiguity > 1 || km >= 99.95;
    const char *format = km > 999 ? "%.fKm" : !packet.pos_ambiguity ? "%.1fKm" : wide ? "~%.fKm" : "~%.1fKm";
    snprintf(view.distance, sizeof(view.distance), format, km);
    double bearing = ParseAPRS::direction(input.base->longitude, input.base->latitude, packet.lng, packet.lat);
    bearing -= input.heading;
    view.bearing = bearing < 0 ? bearing + 360 : bearing;
}

void setTelemetry(const TelemetryType &row, const char *call, PopupView &view)
{
    copy(view.owner, strcmp(row.owner.callsign, call) ? row.owner.callsign : "");
    for (int i = 0; i < 5; ++i)
    {
        PopupView::Cell &cell = view.cells[i];
        cell.known = row.ch_mask >> i & 1;
        fw::aprs::telemetryValue(row, i, cell.value);
        copy(cell.name, row.PARM[i]);
        copy(cell.unit, row.UNIT[i]);
    }
    view.hasBits = row.bits_valid;
    view.bits = row.BITS;
}

// With two decimals at most, less if they are zero or the space is short.
template <size_t N> void writeNumber(char (&out)[N], double value, size_t width)
{
    for (int decimals = 2; decimals >= 0; --decimals)
    {
        size_t length = snprintf(out, N, "%.*f", decimals, value);
        while (decimals && length < N && out[length - 1] == '0')
            out[--length] = '\0';
        if (length < N && out[length - 1] == '.')
            out[--length] = '\0';
        if (length <= width)
        {
            if (!strcmp(out, "-0"))
                copy(out, "0");
            return;
        }
    }
    snprintf(out, N, "%.0e", value);
}

PopupView::Body bodyOf(const pbuf_t &packet)
{
    using Body = PopupView::Body;
    if (packet.packettype & T_TELEMETRY)
        return Body::Telemetry;
    if (packet.packettype & T_STATUS)
        return Body::Status;
    if (packet.packettype & T_QUERY)
        return Body::Query;
    if (packet.packettype & T_MESSAGE)
        return Body::Message;
    return packet.packettype & T_WX ? Body::Weather : Body::Station;
}

} // namespace

bool popupWanted(const pbuf_t &packet)
{
    if (packet.flags & F_KILLED)
        return false;
    return bodyOf(packet) != PopupView::Body::Message || !(packet.msg.is_ack || packet.msg.is_rej);
}

bool popupNeedsTelemetry(const pbuf_t &packet) { return bodyOf(packet) == PopupView::Body::Telemetry; }

bool popupInRange(const pbuf_t &packet, const PopupBase *base, uint32_t limit)
{
    // The far side of the earth can give no number, which is not in range.
    return !limit || !base || !(packet.flags & F_HASPOS) || distanceTo(packet, *base) <= limit;
}

void formatPopup(const PopupInput &input, PopupView &view)
{
    const pbuf_t &packet = input.packet;
    view.body = bodyOf(packet);
    memcpy(view.symbol, packet.symbol, sizeof(view.symbol));
    const auto name = packetText(packet.srcname, packet.srcname_len);
    copy(view.title, name.empty() ? input.call : name);
    copy(view.sender, name.empty() ? "" : input.call);

    switch (view.body)
    {
    case PopupView::Body::Status:
    case PopupView::Body::Query:
        view.text = packet.comment ? packet.comment : "";
        break;
    case PopupView::Body::Message:
        view.text = packetText(packet.msg.body, packet.msg.body_len);
        copy(view.recipient, packetText(packet.dstname, packet.dstname_len));
        copy(view.number, packetText(packet.msg.msgid, packet.msg.msgid_len));
        break;
    case PopupView::Body::Telemetry:
        setTelemetry(*input.telemetry, input.call, view);
        break;
    case PopupView::Body::Weather:
    case PopupView::Body::Station:
    {
        view.hasPosition = packet.flags & F_HASPOS;
        if (view.hasPosition)
            setBearing(input, view);
        Rows rows(view);
        if (packet.packettype & T_WAVE)
            waveRows(packet.wave_report, rows);
        if (view.body == PopupView::Body::Weather)
            weatherRows(packet.wx_report, rows);
        else if (view.hasPosition)
            stationRows(packet, view, rows);
        break;
    }
    }
}

PopupCellText popupCellText(const PopupView::Cell &cell, bool named, size_t width)
{
    char number[28];
    if (cell.known)
        writeNumber(number, cell.value, width);
    else
        copy(number, fw::position::kUiUnavailable);
    size_t room = width - std::min(width, strlen(number));
    const size_t full = named ? strlen(cell.name) : 0;
    const size_t shortest = full ? std::min<size_t>(full, 3) + 1 : 0;
    const bool unit = cell.known && shortest + strlen(cell.unit) <= room;
    if (unit)
        room -= strlen(cell.unit);
    const size_t name = std::min(full, room ? room - 1 : 0);
    PopupCellText out;
    snprintf(out.text, sizeof(out.text), "%.*s%s%s%s", int(name), cell.name, name ? ":" : "", number, unit ? cell.unit : "");
    return out;
}

TxPopupWords txPopupWords(uint8_t channel)
{
    switch (channel)
    {
    case TXCH_TCP:
        return {"TCP", "IP", "TCP"};
    case TXCH_RF:
        return {"SEND", "RF", "RF"};
    case TXCH_DIGI:
        return {"RPT", "RF", "RPT"};
    case TXCH_3PTY:
        return {"FWD", "RF", "IP>RF"};
    default:
        return {"", "", ""};
    }
}

bool nextPopupLine(std::string_view &rest, std::string_view &line)
{
    while (!rest.empty())
    {
        const size_t end = std::min(rest.find('\n'), rest.size());
        line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        if (!line.empty())
            return true;
    }
    return false;
}

} // namespace fw::display
