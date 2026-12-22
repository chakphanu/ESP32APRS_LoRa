#include "reports.h"
#include "weather.h"
#include "weather/report.h"
#include "config.h"
#include "config_persistence.h"
#include "aprs/line.h"
#include "aprs/position.h"
#include "aprs/path.h"
#include "aprs/tx.h"
#include "main.h"
#include "position/gnss.h"
#include <stdio.h>
#include <string.h>

namespace {

template <size_t N>
void copyText(char (&out)[N], const char *in, size_t inCapacity)
{
    const size_t length = strnlen(in, inCapacity < N - 1 ? inCapacity : N - 1);
    memcpy(out, in, length);
    out[length] = '\0';
}

} // namespace

bool fw::aprs::captureWeatherPlan(fw::wx::ReportPlan &plan)
{
    {
        const fw::settings::Read read;
        if (!read && fw::settings::editsAvailable())
            return false;

        fw::wx::readBindings(plan.bindings);
        plan.inputsVersion = fw::sensor::requestedInputsVersion();
        plan.interval = config.wx_interval;

        plan.gnss = config.wx_gps;
        plan.lat = config.wx_lat;
        plan.lon = config.wx_lon;
        plan.alt = config.wx_alt;

        copyText(plan.mycall, config.wx_mycall, sizeof(config.wx_mycall));
        plan.ssid = config.wx_ssid;
        plan.path = config.wx_path;
        plan.pathText[0] = '\0';
        if (plan.path >= 13 && plan.path <= 16)
            copyText(plan.pathText, config.path[plan.path - 13], sizeof(config.path[0]));
        copyText(plan.comment, config.wx_comment, sizeof(config.wx_comment));

        const size_t objectLength = strnlen(config.wx_object, sizeof(config.wx_object));
        plan.objectReport = objectLength >= 3;
        memset(plan.object, 0, sizeof(plan.object));
        plan.objectLength = 0;
        if (plan.objectReport)
        {
            const size_t capacity = sizeof(plan.object) - 1;
            plan.objectLength = uint8_t(objectLength < capacity ? objectLength : capacity);
            memset(plan.object, 0x20, capacity);
            memcpy(plan.object, config.wx_object, plan.objectLength);
        }
        // Object reports always carry a timestamp; the stored flag follows below.
        plan.timestamp = plan.objectReport || config.wx_timestamp;

        plan.channels = 0;
        if (config.wx_2rf)
            plan.channels |= RF_CHANNEL;
        if (config.wx_2inet)
            plan.channels |= INET_CHANNEL;
#ifdef RF2
        if (config.wx_2rf2)
            plan.channels |= RF2_CHANNEL;
#endif
#ifdef MQTT
        plan.mqtt = config.en_mqtt && (config.mqtt_topic_flag & MQTT_TOPIC_WX);
#else
        plan.mqtt = false;
#endif
        plan.log = (config.log & LOG_WX) != 0;

        auto &columns = plan.columns;
        columns.shortAverage = 0;
        for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        {
            const auto &sensor = config.sensor[row];
            copyText(columns.units[row], sensor.unit, sizeof(sensor.unit));
            if (sensor.averagerate <= sensor.samplerate)
                columns.shortAverage |= uint16_t(1u << row);
        }
        columns.timeZone = config.timeZone;

        plan.flagsStale = fw::wx::reportFlagsStale(plan.objectReport);
    }
    if (plan.flagsStale)
        fw::wx::forceReportFlags(plan.objectReport);
    return true;
}

bool fw::aprs::selectWeatherPosition(fw::wx::ReportFrame &frame)
{
    using fw::data::ReadStatus;
    const auto &plan = frame.plan;
    frame.gnss = {};
    frame.gnssBusy = false;
    fw::position::PositionSnapshot position;

    if (!plan.gnss)
    {
        frame.station = fw::position::fixed(plan.lat, plan.lon, plan.alt);
        mslAltitude = plan.alt;
        if (plan.log)
        {
            // The log keeps taking its clock and motion from the receiver.
            const auto status = fw::gnss::capturePosition(position);
            if (status == ReadStatus::Ok)
                frame.gnss = position.value;
            frame.gnssBusy = status == ReadStatus::Busy;
        }
        return true;
    }

    // Busy, Empty and no fix all defer the report; never reuse an old fix.
    if (fw::gnss::capturePosition(position) != ReadStatus::Ok || !position.value.valid)
        return false;
    frame.station = position.value;
    frame.gnss = position.value;
    // SAT and HDOP come from the same publication as the coordinates. A
    // placeholder or aged reading keeps the previous altitude.
    const auto &value = position.value;
    if (value.qualityValid && value.altitudeValid && value.quality.satellites > 5 &&
        value.quality.hdop() < 5)
        mslAltitude = value.altitudeM();
    return true;
}

size_t fw::aprs::formatWeatherReport(fw::wx::ReportFrame &frame)
{
    const auto &plan = frame.plan;
    const double lat = frame.station.latitude;
    const double lon = frame.station.longitude;
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    const char lat_ns = lat < 0 ? 'S' : 'N';
    const char lon_ew = lon < 0 ? 'W' : 'E';
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);

    LineWriter text(frame.text, sizeof(frame.text));
    // The plan holds its own copy of a user path.
    const bool userPath = plan.path >= 13 && plan.path <= 16;
    appendHeader(text, {plan.mycall, plan.ssid, plan.path, userPath ? plan.pathText : getPathView(plan.path)}, "APE32L");

    if (plan.objectReport || plan.timestamp)
    {
        const String stamp = getTimeStamp();
        if (plan.objectReport)
            text.format(";%s*%s", plan.object, stamp.c_str());
        else
            text.format("@%s", stamp.c_str());
    }
    else
    {
        text.append("!");
    }
    text.format("%02d%02d.%02d%c/%03d%02d.%02d%c_", lat_dd, lat_mm, lat_ss, lat_ns,
                lon_dd, lon_mm, lon_ss, lon_ew);

    // The payload is written in place after the header.
    const size_t length = text.ok() ? fw::wx::renderAprs(frame, text.tail(), text.space()) : 0;
    if (!length)
        text.fail();
    text.advance(length);
    text.append(plan.comment);
    return text.length();
}

fw::aprs::WeatherAttempt fw::aprs::prepareWeatherReport()
{
    WeatherAttempt attempt;
    attempt.frame = fw::wx::reportFrame();
    if (!attempt.frame)
        return attempt;
    auto &frame = *attempt.frame;
    attempt.planned = captureWeatherPlan(frame.plan);
    if (!attempt.planned)
        return attempt;
    // Empty, Busy or ConfigChanged: nothing advances. The next attempt
    // recaptures the plan, and with it the expected inputs version.
    attempt.sensors = fw::wx::readSensors(frame);
    if (attempt.sensors != fw::data::ReadStatus::Ok)
        return attempt;
    attempt.positioned = selectWeatherPosition(frame);
    if (!attempt.positioned)
        return attempt;
    fw::wx::advanceCycle(frame);
    attempt.length = formatWeatherReport(frame);
    return attempt;
}
