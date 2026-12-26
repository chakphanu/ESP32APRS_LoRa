// The heard stations as JSON for the dashboard.
#include "stations.h"
#include "json_object.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"
#include <cstdio>
#include <cstring>

namespace fw::web {
namespace {

// Splits the header of the packet for the parser.
bool parse(StationWork &work)
{
    pbuf_t &frame = work.frame;
    // The caller reads the result also when the header is refused here.
    std::memset(static_cast<void *>(&frame), 0, sizeof(frame));
    work.source[0] = work.destination[0] = work.path[0] = '\0';
    size_t length = work.packet.length - 1;
    if (length > sizeof(frame.data) - 1)
        length = sizeof(frame.data) - 1;
    std::memcpy(frame.data, work.raw, length);
    frame.data[length] = '\0';
    frame.packet_len = length;
    frame.buf_len = sizeof(frame.data);

    char *const data = frame.data;
    const char *const to = std::strchr(data, '>');
    const char *const info = std::strchr(data, ':');
    if (!to || !info || to == data || info <= to + 1 || to - data >= long(sizeof(work.source)) - 1)
        return false;
    const char *comma = std::strchr(to, ',');
    const char *const end = comma && comma < info ? comma : info;
    if (end - to > long(sizeof(work.destination)))
        return false;
    std::snprintf(work.source, sizeof(work.source), "%.*s", int(to - data), data);
    std::snprintf(work.destination, sizeof(work.destination), "%.*s", int(end - to - 1), to + 1);
    if (end < info)
        std::snprintf(work.path, sizeof(work.path), "%.*s", int(info - end - 1), end + 1);

    const char *const dash = std::strchr(to, '-');
    frame.srccall_end = to;
    frame.dstname = to + 1;
    frame.dstname_len = end - to;
    frame.dstcall_end = end;
    frame.dstcall_end_or_ssid = dash && dash <= end ? dash : end;
    frame.info_start = info + 1;
    return ParseAPRS::parse_aprs(&frame);
}

bool hasObject(const pbuf_t &frame)
{
    return frame.packettype & (T_OBJECT | T_ITEM) && frame.srcname && frame.srcname_len && frame.srcname_len < 10;
}

// Only a radio measures anything, and only LoRa the SNR and the frequency error.
bool onRadio(const pkgListType &packet) { return packet.rfch == 1 || packet.rfch == 2; }
bool onLora(const pkgListType &packet, const StationView &view) { return onRadio(packet) && view.lora[packet.rfch - 1]; }

// What the list and the detail have in common.
void describe(JsonObject &json, const StationWork &work, const StationView &view)
{
    const pbuf_t &frame = work.frame;
    const pkgListType &packet = work.packet;
    json.number("time", packet.time);
    json.text("call", work.source);
    if (hasObject(frame))
        json.text("object", frame.srcname, frame.srcname_len);
    json.flag("killed", frame.flags & F_KILLED);
    json.text("symbol", frame.symbol[1] ? frame.symbol : "");
    json.text("path", work.path);
    // 1 and 2 are the radios. 0 came from the Internet or a connected TNC.
    json.number("radio", packet.rfch);

    const bool placed = frame.flags & F_HASPOS;
    json.flag("position", placed);
    json.number("ambiguity", frame.pos_ambiguity);
    const bool measured = placed && view.based;
    json.real("distance", measured, measured ? ParseAPRS::distance(view.longitude, view.latitude, frame.lng, frame.lat) : 0, 1);
    json.real("bearing", measured, measured ? ParseAPRS::direction(view.longitude, view.latitude, frame.lng, frame.lat) : 0, 0);

    json.number("count", packet.pkg);
    const bool heard = onRadio(packet);
    json.real("rssi", heard, packet.rssi, 1);
    json.real("freq_error", onLora(packet, view), packet.freqErr, 0);
    json.real("snr", onLora(packet, view), packet.snr, 1);
    // 0 = the frame did not tell it.
    json.real("airtime", heard && packet.airtimeMs, packet.airtimeMs, 0);
    json.real("coding_rate", heard && packet.codingRate, packet.codingRate, 0);
}

// What the radio of the row has heard of the station: the statistics, which leave out
// the digipeated frames, and the last frames as [time, RSSI, SNR, digipeated].
void describeSignal(JsonObject &json, StationWork &work, const StationView &view)
{
    aprs::HeardSignal &signal = work.signal;
    if (!onRadio(work.packet) || !snapshotSignal(work.packet.calsign, work.packet.rfch, signal))
        return;
    const bool direct = signal.direct, snr = direct && onLora(work.packet, view);
    const double count = direct ? signal.direct : 1;
    json.beginObject("signal");
    json.number("direct", signal.direct);
    json.number("digipeated", signal.digipeated);
    json.real("airtime", signal.airtimeMs, signal.airtimeMs, 0);
    json.real("rssi_min", direct, signal.rssiMin10 / 10.0, 1);
    json.real("rssi_avg", direct, signal.rssiSum10 / 10.0 / count, 1);
    json.real("rssi_max", direct, signal.rssiMax10 / 10.0, 1);
    json.real("snr_min", snr, signal.snrMin4 / 4.0, 1);
    json.real("snr_avg", snr, signal.snrSum4 / 4.0 / count, 1);
    json.real("snr_max", snr, signal.snrMax4 / 4.0, 1);
    json.beginList("samples");
    for (unsigned i = 0; i < signal.count; ++i)
    {
        const aprs::SignalSample &sample = signal.sample(i);
        json.beginRow();
        json.item(static_cast<long long>(sample.time));
        json.itemReal(true, sample.rssi10 / 10.0, 1);
        json.itemReal(onLora(work.packet, view), sample.snr4 / 4.0, 1);
        json.item(int{sample.digipeated});
        json.endRow();
    }
    json.endList();
    json.endItem();
}

void describeWeather(JsonObject &json, const fap_wx_report_t &wx)
{
    // The names are those of the weather settings.
    const struct { uint32_t flag; const char *key; double value; } fields[] = {
        {W_WD, "wind_dir", double(wx.wind_dir)}, {W_WS, "wind_speed", wx.wind_speed}, {W_WG, "wind_gust", wx.wind_gust},
        {W_TEMP, "temperature", wx.temp}, {W_R1H, "rain", wx.rain_1h}, {W_R24H, "rain_24h", wx.rain_24h},
        {W_RMN, "rain_midnight", wx.rain_midnight}, {W_HUM, "humidity", wx.humidity}, {W_BAR, "pressure", wx.pressure},
        {W_PAR, "luminosity", double(wx.luminosity)}, {W_SNOW, "snow", double(wx.snow)}, {W_SOIL_TEMP, "soil_temp", wx.soil_temp},
        {W_SOIL_HUM, "soil_moisture", wx.soil_moisture}, {W_WATER_TEMP, "water_temp", wx.water_temp},
        {W_WATER_TDS, "water_tds", double(wx.water_tds)}, {W_WATER_LVL, "water_level", double(wx.water_level)},
        {W_PM25, "pm25", double(wx.pm25)}, {W_PM100, "pm10", double(wx.pm100)}, {W_CO2, "co2", double(wx.co2)},
        {W_CH2O, "ch2o", double(wx.ch2o)}, {W_TVOC, "tvoc", double(wx.tvoc)}, {W_UV, "uv", double(wx.uv)}};
    json.beginList("weather");
    for (const auto &field : fields)
        if (wx.flags & field.flag)
            json.item(float(field.value), field.key);
    json.endList();
}

// The packet has the numbers. Their names, units and factors came in earlier ones.
void describeTelemetry(JsonObject &json, StationWork &work)
{
    TelemetryType &now = work.telemetry;
    if (!overlayTelemetry(now, work.raw, work.packet.length - 1, work.frame) || (!now.ch_mask && !now.bits_valid))
        return;
    json.number("sequence", now.seq);
    if (now.owner.kind != aprs::TelemetryKind::Station)
        json.text("telemetry_object", now.owner.name);
    json.text("telemetry_of", now.owner.callsign);
    json.beginList("channels");
    for (unsigned i = 0; i < 5; ++i)
    {
        if (!(now.ch_mask & (1u << i)))
            continue;
        double value;
        aprs::telemetryValue(now, i, value);
        json.beginItem();
        json.number("channel", i + 1);
        json.text("name", now.PARM[i]);
        json.text("unit", now.UNIT[i]);
        json.real("raw", now.VAL[i]);
        json.real("value", float(value));
        json.endItem();
    }
    json.endList();
    if (now.bits_valid)
    {
        char bits[9] = "";
        for (unsigned i = 0; i < 8; ++i)
            bits[i] = aprs::telemetryBit(now.BITS, i) ? '1' : '0';
        json.text("bits", bits);
    }
}

} // namespace

bool StationWork::load(int row)
{
    parsed = false;
    if (!snapshotPacket(row, packet, raw, sizeof(raw), &telemetry) || packet.time <= 0)
        return false;
    parsed = parse(*this);
    return true;
}

size_t writeStation(StationWork &work, int row, const StationView &view, char *out, size_t capacity)
{
    if (!work.load(row) || !work.parsed)
        return 0;
    for (int tries = 0; tries < 2; ++tries)
    {
        JsonObject json(out, capacity);
        json.number("row", row);
        describe(json, work, view);
        if (const size_t length = json.finish())
            return length;
        // Only a path of strange bytes is so long.
        std::strcpy(work.path, "?");
    }
    return 0;
}

size_t writeStationDetail(StationWork &work, int row, const StationView &view, char *out, size_t capacity)
{
    if (!work.load(row))
        return 0;
    const pbuf_t &frame = work.frame;
    const pkgListType &packet = work.packet;
    JsonObject json(out, capacity);
    json.flag("parsed", work.parsed);
    describe(json, work, view);
    json.text("destination", work.destination);

    const struct { uint16_t flag; const char *name; } types[] = {
        {T_POSITION, "position"}, {T_OBJECT, "object"}, {T_ITEM, "item"}, {T_MESSAGE, "message"}, {T_STATUS, "status"},
        {T_WX, "weather"}, {T_TELEMETRY, "telemetry"}, {T_QUERY, "query"}, {T_THIRDPARTY, "thirdparty"}};
    json.beginList("types");
    for (const auto &type : types)
        if (frame.packettype & type.flag)
            json.item(type.name);
    json.endList();

    const bool placed = frame.flags & F_HASPOS, moving = frame.flags & F_CSRSPD;
    json.real("lat", placed, frame.lat, 5);
    json.real("lon", placed, frame.lng, 5);
    json.real("altitude", frame.flags & F_ALT, frame.altitude, 1);
    json.real("speed", moving, frame.speed, 1);
    json.real("course", moving && frame.course, frame.course, 0);
    if (frame.comment)
        json.text("comment", frame.comment, frame.comment_len);
    if (frame.packettype & T_MESSAGE && frame.msg.body)
    {
        json.text("to", frame.dstname ? frame.dstname : "", frame.dstname ? frame.dstname_len : 0);
        json.text("message", frame.msg.body, frame.msg.body_len);
    }
    if (frame.packettype & T_WX)
        describeWeather(json, frame.wx_report);
    if (work.parsed)
        describeTelemetry(json, work);
    describeSignal(json, work, view);
    json.number("length", packet.length - 1);
    json.text("raw", work.raw);
    return json.finish();
}

} // namespace fw::web
