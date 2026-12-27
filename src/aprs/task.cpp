#include "aprs/task.h"
#include "main.h"
#include "aprs/beacon.h"
#include "aprs/station.h"
#include "aprs/telemetry.h"
#include "aprs/uplink.h"
#include "board/power_state.h"
#include "board/profile.h"
#include "app/power_activity.h"
#include "commands/bt.h"
#include "config_persistence.h"
#include "display/queue.h"
#include "display/present.h"
#include "digirepeater.h"
#include "downlink.h"
#include "at_command.h"
#include "messaging/signed_at.h"
#include "igate.h"
#include "intervals.h"
#include "message.h"
#include "millis_timer.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position_read.h"
#include "position_text.h"
#include "radio/setup.h"
#include "reports.h"
#include "rx_internal.h"
#include "serial_mirror.h"
#include "sensor.h"
#include "storage/log.h"
#include "telemetry_internal.h"
#include "tx_internal.h"
#include "weather.h"
#include "weather/report.h"
#include "web/events.h"
#include <KISS.h>
#include <LibAPRSesp.h>
#include <radio_policy.h>
#include <atomic>
#include "core/features.h"

AX25Msg incomingPacket;
// Only taskAPRS adds received packets to the history with this one.
static fw::aprs::HistoryWorkspace rxHistory;
long sendTimer = 0;
long timeAprs;
unsigned long timerAPRS;
unsigned long timerAPRS_old;
uint32_t timeSlot;
// Every schedule counts the elapsed time, so it goes on across the wrap of millis(), and one
// that was off for weeks is due at once.
static MillisTimer weatherTimer, weatherAverageTimer;
int trkTlmInvCount = 0;
int igateTlmInvCount = 0;
int digiTlmInvCount = 0;

namespace {

void publishTnc2(const String &tnc2)
{
    if constexpr (fw::feature::mqtt)
    {
        if (!config.en_mqtt || !fw::network::mqttConnected() || !(config.mqtt_topic_flag & MQTT_TOPIC_TNC))
            return;
        log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, tnc2.c_str());
        fw::network::mqttPublish(config.mqtt_topic, tnc2.c_str());
    }
}

void publishWeather(fw::wx::ReportFrame &frame)
{
    if constexpr (fw::feature::mqtt)
    {
        if (!frame.plan.mqtt || !fw::network::mqttConnected())
            return;
        if (!fw::wx::renderJson(frame, false, frame.text, sizeof(frame.text)))
            return;
        log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, frame.text);
        fw::network::mqttPublish(config.mqtt_topic, frame.text);
    }
}

// The 600 s average reads its own snapshot and never advances the history.
// False asks for a retry in 10 s.
bool publishWeatherAverage()
{
    if constexpr (fw::feature::mqtt)
    {
        auto *frame = fw::wx::reportFrame();
        if (!frame || !fw::aprs::captureWeatherPlan(frame->plan))
            return false;
        if (!frame->plan.mqtt || !fw::network::mqttConnected())
            return true;
        if (fw::wx::readSensors(*frame) != fw::data::ReadStatus::Ok)
            return false;
        char topic[100];
        if (!frame->plan.objectReport)
            snprintf(topic, sizeof(topic), "/%s/WEATHER/average", frame->plan.mycall);
        else
            snprintf(topic, sizeof(topic), "/%.*s/WEATHER/average", int(frame->plan.objectLength),
                     frame->plan.object);
        if (fw::wx::renderJson(*frame, true, frame->text, sizeof(frame->text)))
        {
            log_d("Publish MQTT Topic: %s Payload: %s", topic, frame->text);
            fw::network::mqttPublish(topic, frame->text);
        }
        return true;
    }
    return true;
}

// One scheduled WX attempt. The sample and average MQTT renderers reuse
// frame.text. Only taskAPRS owns the one rejected line waiting for a slot.
struct WeatherRetry
{
    char text[sizeof(txQueueType::Info)];
    char mycall[sizeof(fw::wx::ReportFrame::plan.mycall)];
    uint8_t channels;
    size_t length;
    uint32_t intervalMs;
    uint32_t startedMs;
    uint32_t generation;
};

void finishWeather(uint32_t intervalMs)
{
    weatherTimer.restart(millis(), intervalMs);
    Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_WX), std::memory_order_relaxed);
}

bool queueWeather(const char *text, size_t length, uint8_t channels, const char *mycall,
                  uint32_t intervalMs, char *sts)
{
    if (!pkgTxPush(text, length, 0, channels))
    {
        // The queue already counts an oversized line.
        if (length < sizeof(txQueueType::Info))
            ++status.dropCount;
        weatherTimer.restart(millis(), 10000);
        return false;
    }
    finishWeather(intervalMs);
    fw::power::noteStandbyActivity(5000);
    log_d("WX_REPORT: %s", text);
    if constexpr (fw::display::oled)
    {
        sprintf(sts, "--src call--\n%s\nDelay: %ums.", mycall, unsigned(intervalMs));
        pushTxDisp(TXCH_RF, "WX REPORT", sts);
    }
    return true;
}

void weatherCycle(char *sts, WeatherRetry &retry)
{
    const uint32_t generation = fw::settings::generation();
    if (retry.length)
    {
        // Never transmit a cached route after a settings change, or keep
        // an old observation beyond the next sample or the TX age limit.
        const uint32_t now = millis();
        if (retry.generation == generation && now - retry.startedMs <= retry.intervalMs &&
            !fw::radio::txExpired(now, retry.startedMs))
        {
            if (queueWeather(retry.text, retry.length, retry.channels, retry.mycall, retry.intervalMs, sts))
                retry.length = 0;
            return;
        }
        retry.length = 0;
    }

    const auto attempt = fw::aprs::prepareWeatherReport();
    if (!attempt.sensorsReady())
    {
        log_d("WX: not ready (plan %d, sensors %d), retry", int(attempt.planned), int(attempt.sensors));
        return;
    }
    auto *frame = attempt.frame;
    const auto &plan = frame->plan;
    if (attempt.positioned && plan.log)
    {
        const fw::storage::WeatherLog report{frame->sensors, frame->station, plan.bindings.fields,
                                             fw::wx::fieldCount, plan.columns};
        logWeather(report);
    }
    const uint32_t intervalMs = uint32_t(plan.interval) * 1000;
    if (attempt.positioned && !plan.channels)
    {
        // Local logging and MQTT need no queue slot or TX notification.
        finishWeather(intervalMs);
    }
    else if (attempt.length && !queueWeather(frame->text, attempt.length, plan.channels,
                                             plan.mycall, intervalMs, sts))
    {
        if (attempt.length < sizeof(retry.text))
        {
            memcpy(retry.text, frame->text, attempt.length + 1);
            memcpy(retry.mycall, plan.mycall, sizeof(retry.mycall));
            retry.channels = plan.channels;
            retry.length = attempt.length;
            retry.intervalMs = intervalMs;
            retry.startedMs = millis();
            retry.generation = generation;
        }
        else
        {
            // A line that can never fit has already been dropped. Do not
            // sample and log it again every ten seconds.
            weatherTimer.restart(millis(), intervalMs);
        }
    }
    // On every attempt with a snapshot. The text buffer is reused for it.
    publishWeather(*frame);
}

// Format and queue one position report. The line lives on the stack of these
// leaf calls, not in the frame of the task. Without a fix the tracker reports
// the position of its settings.
__attribute__((noinline)) void queueTrackerReport(const fw::position::PositionData *fix, std::string_view extra)
{
    char line[sizeof(txQueueType::Info)];
    const size_t length = fix ? trackerReport(*fix, extra, line, sizeof(line))
                              : fixedTrackerReport(extra, line, sizeof(line));
    log_d("TRACKER RAW: %s\n", line);
    if (length)
        pkgTxPush(line, length, 0, fw::aprs::trackerChannels());
}

// A fresh RMC can keep the position valid after the last GGA altitude
// has expired. Station reports omit the altitude extension at zero.
StationPosition stationFix(const fw::position::PositionData &fix)
{
    return {fix.latitude, fix.longitude, fix.altitudeValid ? fix.altitudeM() : 0};
}

__attribute__((noinline)) void queueStationReport(size_t (*format)(const StationPosition &, std::string_view, char *, size_t),
                                                  const StationPosition &position, std::string_view telemetry, uint8_t channels)
{
    char line[sizeof(txQueueType::Info)];
    const size_t length = format(position, telemetry, line, sizeof(line));
    log_d("%s_POSITION: %s", format == igateReport ? "IGATE" : "DIGI", line);
    if (length)
        pkgTxPush(line, length, 0, channels);
}

[[maybe_unused]] void showTrackerReport(bool gps, char *sts)
{
    if (gps)
        sprintf(sts, "POSITION GPS\nSPD %dkPh/%d\nINTERVAL %ds", SB_SPEED.load(), SB_HEADING, tx_interval);
    else
        sprintf(sts, "POSITION FIX\nINTERVAL %ds", tx_interval);
    char name[sizeof(txDisp::name)];
    fw::aprs::LineWriter label(name, sizeof(name));
    fw::aprs::appendPositionIdentity(label, fw::aprs::trackerRoute(), config.trk_item, config.trk_timestamp);
    pushTxDisp(TXCH_RF, name, sts);
}

// The settings and counters belong to the indicated role. These bindings do
// not copy the settings or change the placement of the retained sequences.
struct PositionTelemetrySchedule
{
    int &reports;
    uint16_t &sequence;
    const uint8_t &interval;
    const uint8_t (&sensors)[fw::aprs::telemetryBase91Channels];
    const uint8_t (&precision)[fw::aprs::telemetryBase91Channels];
    const float (&factor)[fw::aprs::telemetryBase91Channels];
    const float (&offset)[fw::aprs::telemetryBase91Channels];
    void (*sendMetadata)(const fw::aprs::PositionTelemetryChannels &);
};

constexpr PositionTelemetrySchedule trackerTelemetry{
    trkTlmInvCount, TLM_SEQ, config.trk_tlm_interval, config.trk_tlm_sensor,
    config.trk_tlm_precision, config.trk_tlm_factor, config.trk_tlm_offset, sendTelemetry_trk_metadata};
constexpr PositionTelemetrySchedule igateTelemetry{
    igateTlmInvCount, IGATE_TLM_SEQ, config.igate_tlm_interval, config.igate_tlm_sensor,
    config.igate_tlm_precision, config.igate_tlm_factor, config.igate_tlm_offset, sendTelemetry_igate_metadata};
constexpr PositionTelemetrySchedule digiTelemetry{
    digiTlmInvCount, DIGI_TLM_SEQ, config.digi_tlm_interval, config.digi_tlm_sensor,
    config.digi_tlm_precision, config.digi_tlm_factor, config.digi_tlm_offset, sendTelemetry_digi_metadata};

constexpr uint16_t metadataPeriod = 100;
constexpr uint16_t lastPositionSequence = 8279;

void requestPositionMetadata(const PositionTelemetrySchedule &role)
{
    role.sequence = (role.sequence + metadataPeriod - 1) / metadataPeriod * metadataPeriod;
    // Past the last number the names would go out now and again after the wrap.
    if (role.sequence > lastPositionSequence)
        role.sequence = 0;
}

void appendScheduledTelemetry(fw::aprs::LineWriter &line, const PositionTelemetrySchedule &role,
                              bool standing = false)
{
    const uint8_t interval = role.interval;
    if (!interval)
        return;
    if (role.reports + 1 < interval && role.sequence && !standing)
    {
        ++role.reports;
        return;
    }

    // A busy settings read leaves this report due. An empty channel list
    // starts the next interval but does not consume a sequence number.
    fw::aprs::PositionTelemetryPlan plan;
    if (!fw::aprs::capturePositionTelemetryPlan(plan, role.sensors, role.precision, role.factor, role.offset))
        return;
    role.reports = 0;
    if (!plan.channels.count)
        return;

    // Metadata belongs to the old sequence. A missing sensor reading can
    // omit the comment, but the sequence has still advanced.
    if (role.sequence % metadataPeriod == 0)
        role.sendMetadata(plan.channels);
    if (++role.sequence > lastPositionSequence)
        role.sequence = 0;
    fw::aprs::appendPositionTelemetry(line, role.sequence, plan);
}

} // namespace

static std::atomic<uint8_t> reportRequests{0};
void reportAgain(uint8_t reports) { reportRequests |= reports; }

void taskAPRS(void *pvParameters)
{
    char sts[50];
    static WeatherRetry weatherRetry;
    weatherRetry.length = 0;
    MillisTimer tickTimer, igateTimer, digiTimer;
    MillisTimer igateStatusTimer, digiStatusTimer, trackerStatusTimer;
    MillisTimer messageTimer, telemetryNamesTimer, telemetryTimer;

    log_d("Task APRS has been start");

    if constexpr (fw::board::profile.radioEnable >= 0)
    {
        pinMode(fw::board::profile.radioEnable, OUTPUT);
        digitalWrite(fw::board::profile.radioEnable, HIGH);
    }
    fw::radio::startRadios();
    // APRS_setCallsign(config.igate_mycall, config.igate_ssid);
    sendTimer = millis() - (fw::aprs::igateInterval() * 1000) + 30000;
    // igateTLM.TeleTimeout = millis() + 60000; // 1Min

    timeAprs = 0;
    timeSlot = millis();

    // History compares timestamps in whole seconds. The ACK timeout belongs
    // to each row, not to the scheduler's millisecond clock.
    constexpr uint32_t messageScanMs = 1000;
    messageTimer.restart(millis(), messageScanMs);

    tx_interval = fw::aprs::trackerInterval();
    reportAgain(AllReports);
    // Only taskAPRS owns this scratch line. Queues and history keep their own copies.
    String tnc2;
    if (!tnc2.reserve(fw::aprs::tnc2Capacity))
        log_w("TNC2 reserve failed, growing the buffer on demand");
    AFSKInitAct = true;
    weatherAverageTimer.restart(millis(), 600 * 1000);
    weatherTimer.restart(millis(), fw::aprs::weatherInterval() * 1000);
    log_d("Task APRS init susses....");
    for (;;)
    {
        const uint32_t now = millis();
        // wdtSensorTimer = now;
        time_t timeStamp;
        time(&timeStamp);
        if (const uint8_t asked = reportRequests.exchange(0))
        {
            const bool start = (asked & AllReports) == AllReports;
            // A user changes one part after the other.
            const uint32_t wait = start ? 10000 : 30000, at = millis();
            if (asked & TrackerReports)
            {
                if (start)
                    tickTimer.restart(at, wait);
                tx_counter = tx_interval > wait / 1000 ? tx_interval - wait / 1000 : 0;
                trackerStatusTimer.restart(at, wait + 5000);
            }
            if (asked & IgateReports)
            {
                igateTimer.restart(at, wait);
                igateStatusTimer.restart(at, wait + 5000);
            }
            if (asked & DigiReports)
            {
                digiTimer.restart(at, wait);
                digiStatusTimer.restart(at, wait + 5000);
            }
            if ((asked & WeatherReport) && !start)
                weatherTimer.restart(at, wait);
            if (asked & SystemTelemetry)
            {
                // The names go first, or a receiver shows the new numbers with the old ones.
                telemetryNamesTimer.restart(at, 20000);
                telemetryTimer.restart(at, 30000);
            }
            // A sequence number that ends with 00 brings the names.
            if (asked & IgateNames)
                requestPositionMetadata(igateTelemetry);
            if (asked & DigiNames)
                requestPositionMetadata(digiTelemetry);
            if (asked & TrackerNames)
                requestPositionMetadata(trackerTelemetry);
        }
        if (igateBeaconRequest.exchange(false))
            igateTimer.restart(millis(), 10000);
        timerAPRS = micros() - timerAPRS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerAPRS_old = micros();

        if (messageTimer.due(now))
        {
            messageTimer.restart(now, messageScanMs);
            sendAPRSMessageRetry();
        }
        fw::signed_at::service();

        serviceBluetooth();

        if ((int32_t)(millis() - timeSlot) >= 0)
        {
            pkgTxSend();
            timeSlot = millis() + 100;
        }

        if (config.trk_en)
        { // TRACKER MODE
            const bool trackerGps = config.trk_gps;
            fw::aprs::PassPosition position;
            if (config.trk_sts_interval > 10)
            {
                if (trackerStatusTimer.due(millis()))
                {
                    trackerStatusTimer.restart(millis(), config.trk_sts_interval * 1000);
                    tracker_status(config.trk_status);
                }
            }
            // A busy GNSS read defers the whole tick to the next pass:
            // tickTimer, tx_counter and the SmartBeacon state stay as they
            // are, as if the tick had not come due yet.
            if (tickTimer.due(millis()) && (!trackerGps || position.get()))
            {
                tickTimer.restart(millis(), 1000);

                tx_counter++;
                // log_d("TRACKER tx_counter=%d\t INTERVAL=%d\n", tx_counter, tx_interval);
                //   Check interval timeout
                if (config.trk_smartbeacon && trackerGps)
                {
                    // Placeholder SAT/HDOP (no GGA yet, or aged out) is not a
                    // reading and never passes the quality gate.
                    const auto &fix = *position.get();
                    if (fix.qualityValid && (fix.quality.satellites > 3) && (fix.quality.hdop() < 10))
                    {
                        if (tx_counter > tx_interval)
                        {
                            if (tx_counter > fw::aprs::turnInterval())
                                EVENT_TX_POSITION = 4;
                        }
                        else
                        {
                            if (tx_counter >= (tx_interval + 5))
                            {
                                EVENT_TX_POSITION = 5;
                            }
                        }
                    }
                }
                else if (tx_counter > tx_interval)
                {
                    // if (tx_counter > config.trk_slowinterval)
                    //{
                    EVENT_TX_POSITION = 6;
                    tx_interval = fw::aprs::trackerInterval();
                    //}
                }

                if (trackerGps)
                {
                    const auto &fix = *position.get();
                    SB_SPEED_OLD = SB_SPEED.load();
                    if (!fix.motionValid)
                    {
                        // No current speed/course reading (no RMC with a fix,
                        // or aged out): forget the old speed and keep the
                        // heading out of corner pegging.
                        SB_SPEED = 0;
                    }
                    else if (fix.qualityValid && fix.quality.satellites > 3 && fix.quality.hdop() < 10)
                    {
                        // High Speed can be 1000 km/h. Bound the receiver value before conversion.
                        const double speed = fix.speedKmh();
                        if (!(speed > 0))
                            SB_SPEED = 0;
                        else
                            SB_SPEED = speed >= UINT16_MAX ? UINT16_MAX : static_cast<uint16_t>(speed);
                        if (speed > config.trk_lspeed)
                            SB_HEADING = (int16_t)fix.courseDeg;
                    }
                    else
                    {
                        if (SB_SPEED_OLD > 0)
                            SB_SPEED = SB_SPEED_OLD - 1;
                    }
                    if (config.trk_smartbeacon && !fix.motionValid)
                    {
                        // Without motion the rate falls back to the slow
                        // interval: no stop beacon and no corner pegging.
                        tx_interval = fw::aprs::standingInterval();
                    }
                    else if (config.trk_smartbeacon) // SMART BEACON CAL
                    {
                        if (SB_SPEED < config.trk_lspeed && SB_SPEED_OLD > config.trk_lspeed) // Speed slow down to STOP
                        {                                                                     // STOPING
                            SB_SPEED_OLD = 0;
                            if (tx_counter > fw::aprs::turnInterval())
                            {
                                EVENT_TX_POSITION = 7;
                                tx_interval = fw::aprs::standingInterval();
                            }
                        }
                        else
                        {
                            smartbeacon();
                        }
                    }
                    else if (tx_counter > tx_interval)
                    { // send gps location
                        // An unknown HDOP does not hold back a valid fix.
                        if (fix.valid && (!fix.qualityValid || fix.quality.hdop() < 10))
                        {
                            EVENT_TX_POSITION = 8;
                            tx_interval = fw::aprs::trackerInterval();
                        }
                    }
                }
            }

            // Both beacon forms read GNSS: the fixed Mic-E form carries the
            // receiver altitude. A busy read keeps EVENT_TX_POSITION set and
            // retries on the next pass before any counter or state changes.
            if (EVENT_TX_POSITION > 0 && position.get())
            {
                const auto &fix = *position.get();
                char extraText[fw::aprs::telemetryBase91Capacity + sizeof(" ?RSSI ?SNR ?FREQ")];
                fw::aprs::LineWriter extra(extraText, sizeof(extraText));
                Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_TRACKER), std::memory_order_relaxed);
                fw::power::noteStandbyActivity(5000);
                appendScheduledTelemetry(extra, trackerTelemetry,
                                         config.trk_smartbeacon && tx_interval == fw::aprs::standingInterval());

                if (config.trk_loc2rf)
                {
                    if (config.trk_rssi)
                    {
                        extra.append(" ?RSSI");
                    }
                    if (config.trk_snr)
                    {
                        extra.append(" ?SNR");
                    }
                    if (config.trk_freqerr)
                    {
                        extra.append(" ?FREQ");
                    }
                }

                if (trackerGps) // TRACKER by GPS
                {
                    queueTrackerReport(&fix, extraText);
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(fix);
                    }
                }
                else // TRACKER by FIX position
                {
                    queueTrackerReport(nullptr, extraText);
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(fw::position::fixed(config.trk_lat, config.trk_lon, config.trk_alt));
                    }
                }

                log_d("TRACKER EVENT_TX_POSITION=%d\t INTERVAL=%d\n", EVENT_TX_POSITION, tx_interval);
                tx_counter = 0;
                EVENT_TX_POSITION = 0;
                last_heading = SB_HEADING;
                if constexpr (fw::display::present)
                    showTrackerReport(trackerGps, sts);
            }
        }

        // LOAD DATA incomming
        bool newIGatePkg = false;
        bool newDigiPkg = false;
        uint16_t rxType = 0;
        if (rxPkgType inPkg; receiveRxPacket(inPkg))
        {
            prepareRxMessage(incomingPacket, inPkg);
            const rfRxInfoType rxInfo = inPkg.rf;
            // A short frame may still be valid for KISS or RF forwarding.
            const bool hasTnc2 = packet2Raw(tnc2, incomingPacket) > 0;
            newIGatePkg = true;
            newDigiPkg = true;
            {
                uint8_t pkg[KISS_MAX_PACKET_LEN];
                // A frame without a radio came from that TNC. It would send its own frame again.
                if (rxInfo.rfch)
                    mirrorExternalTnc(pkg, inPkg.body, tnc2, hasTnc2);
                mirrorToBluetooth(pkg, inPkg.body, tnc2, hasTnc2);
            }

            if (hasTnc2)
                publishTnc2(tnc2);

            // Classify the decoded field once, including frames too short for TNC2.
            rxType = pkgType(reinterpret_cast<const char *>(incomingPacket.info), incomingPacket.len);
            if (hasTnc2)
            {
                log_d("RX: %s", tnc2.c_str());
                fw::aprs::noteHeard(incomingPacket, rxInfo.rfch);
                char call[11];
                if (incomingPacket.src.ssid > 0)
                    snprintf(call, sizeof(call), "%s-%d", incomingPacket.src.call, incomingPacket.src.ssid);
                else
                    snprintf(call, sizeof(call), "%s", incomingPacket.src.call);

                const int idx = pkgListUpdate(rxHistory, call, tnc2.c_str(), rxType, 0, &rxInfo);
                if constexpr (fw::display::present)
                    if (idx >= 0 && config.dispRF)
                        pushRxDisp(tnc2.c_str(), tnc2.length(), rxType);
                if (config.msg_enable && (rxType & FILTER_MESSAGE))
                    handleIncomingAPRS(tnc2.c_str());

                handle_ws(tnc2, rxInfo, rxInfo.rfch != 0);
            }
        }

        // IGate Process
        if (config.igate_en)
        {
            if (config.igate_sts_interval > 10)
            {
                if (igateStatusTimer.due(millis()))
                {
                    igateStatusTimer.restart(millis(), config.igate_sts_interval * 1000);
                    igate_status(config.igate_status);
                }
            }
            // IGATE Position
            if (config.igate_bcn)
            {
                if (igateTimer.due(millis()))
                {
                    StationPosition position{};
                    bool positioned = false;
                    if (config.igate_gps)
                    { // IGATE Send GPS position
                        // Busy leaves no position, so the beacon retries on
                        // the next pass like a missing fix.
                        fw::position::PositionData fix;
                        if (fw::aprs::readGnss(fix) && fix.valid)
                        {
                            position = stationFix(fix);
                            positioned = true;
                            if (config.log & LOG_IGATE)
                            {
                                logIGate(fix);
                            }
                        }
                    }
                    else
                    { // IGATE Send fix position
                        position = {config.igate_lat, config.igate_lon, config.igate_alt};
                        positioned = true;
                        if (config.log & LOG_IGATE)
                        {
                            logIGate(fw::position::fixed(config.igate_lat, config.igate_lon, config.igate_alt));
                        }
                    }
                    if (positioned)
                    {
                        char telemetryText[fw::aprs::telemetryBase91Capacity];
                        fw::aprs::LineWriter telemetry(telemetryText, sizeof(telemetryText));
                        igateTimer.restart(millis(), fw::aprs::igateInterval() * 1000);
                        Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_IGATE), std::memory_order_relaxed);
                        fw::power::noteStandbyActivity(5000);
                        appendScheduledTelemetry(telemetry, igateTelemetry);
                        if (config.igate_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", int(fw::aprs::igateInterval()));
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", int(fw::aprs::igateInterval()));

                        queueStationReport(igateReport, position, telemetryText, fw::aprs::igateChannels());
                        if constexpr (fw::display::present)
                            pushTxDisp(TXCH_RF, "TX IGATE", sts);
                    }
                }
            }
            // IGATE send to inet
            if (newIGatePkg)
            {
                newIGatePkg = false;
                if (config.rf2inet)
                {
                    // IGate Filter RF->INET
                    const bool wanted = fw::aprs::uplinkWanted(config.rf2inetFilter, rxType);
                    if (!wanted || !igateProcess(incomingPacket))
                        status.dropCount++;
                }
            }
        }

        // Digi Repeater Process
        if (config.digi_en || (config.digi_auto && !aprsFeedActive()))
        {
            if (config.digi_sts_interval > 10)
            {
                if (digiStatusTimer.due(millis()))
                {
                    digiStatusTimer.restart(millis(), config.digi_sts_interval * 1000);
                    digi_status(config.digi_status);
                }
            }
            // DIGI Position
            if (config.digi_bcn)
            {
                // A missing fix still spends the interval; a busy GNSS read
                // does not and retries on the next pass.
                fw::position::PositionData fix{};
                if (digiTimer.due(millis()) && (!config.digi_gps || fw::aprs::readGnss(fix)))
                {
                    digiTimer.restart(millis(), fw::aprs::digiInterval() * 1000);
                    StationPosition position{};
                    bool positioned = false;
                    if (config.digi_gps)
                    { // DIGI Send GPS position
                        if (fix.valid)
                        {
                            position = stationFix(fix);
                            positioned = true;
                            if (config.log & LOG_DIGI)
                            {
                                logDigi(fix);
                            }
                        }
                    }
                    else
                    { // DIGI Send fix position
                        position = {config.digi_lat, config.digi_lon, config.digi_alt};
                        positioned = true;
                        if (config.log & LOG_DIGI)
                        {
                            logDigi(fw::position::fixed(config.digi_lat, config.digi_lon, config.digi_alt));
                        }
                    }
                    if (positioned)
                    {
                        char telemetryText[fw::aprs::telemetryBase91Capacity];
                        fw::aprs::LineWriter telemetry(telemetryText, sizeof(telemetryText));
                        Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_DIGI), std::memory_order_relaxed);
                        fw::power::noteStandbyActivity(5000);
                        appendScheduledTelemetry(telemetry, digiTelemetry);
                        if (config.digi_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", int(fw::aprs::digiInterval()));
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", int(fw::aprs::digiInterval()));

                        queueStationReport(digiReport, position, telemetryText, fw::aprs::digiChannels());
                        if constexpr (fw::display::present)
                            pushTxDisp(TXCH_RF, "TX DIGI POS", sts);
                    }
                }
            }

            // Repeater packet
            if (newDigiPkg)
            {
                newDigiPkg = false;
                Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_DIGI), std::memory_order_relaxed);
                fw::power::noteStandbyActivity();
                // Digi repeater filter
                if ((rxType & config.digiFilter))
                {
                    // Capture the original destination before digiProcess edits the SSID.
                    const DigiKey key = DigiKey::from(incomingPacket);
                    int dlyFlag = suppressDigi(incomingPacket, key) ? 0 : digiProcess(incomingPacket);
                    if (dlyFlag > 0)
                    {
                        int digiDelay;
                        if (dlyFlag == 1)
                        {
                            digiDelay = 0;
                        }
                        else
                        {
                            if (config.digi_delay == 0)
                            { // Auto mode
                              // if (digiCount > 20)
                              //   digiDelay = random(5000);
                              // else if (digiCount > 10)
                              //   digiDelay = random(3000);
                              // else if (digiCount > 0)
                              //   digiDelay = random(1500);
                              // else
                                digiDelay = random(100);
                            }
                            else
                            {
                                digiDelay = random(config.digi_delay);
                            }
                        }

                        // The receive consumers have finished. Format the updated path in place.
                        const int length = packet2Raw(tnc2, incomingPacket);
                        if (length > 0 && pkgTxPush(tnc2.c_str(), length, digiDelay, RF_CHANNEL, &key))
                        {
                            log_d("DIGI_REPEAT: %s", tnc2.c_str());
                            log_d("DIGI delay=%d ms.", digiDelay);
                            status.digiCount++;
                            if constexpr (fw::display::present)
                            {
                                sprintf(sts, "--src call--\n%s\nDelay: %dms.", incomingPacket.src.call, digiDelay);
                                pushTxDisp(TXCH_DIGI, "DIGI REPEAT", sts);
                            }
                        }
                        else if (tnc2.length() < sizeof(txQueueType::Info))
                            status.dropCount++;
                    }
                }
            }
        }

        // Weather
        if (!config.wx_en)
            weatherRetry.length = 0;
        else
        {
            if (weatherTimer.due(millis()))
            {
                // Retry transient failures after 10 s.
                weatherTimer.restart(millis(), 10 * 1000);
                weatherCycle(sts, weatherRetry);
            }
            if (weatherAverageTimer.due(millis()))
            {
                weatherAverageTimer.restart(millis(), 600 * 1000);
                if (!publishWeatherAverage())
                    weatherAverageTimer.restart(millis(), 10 * 1000);
            }
        }

        if (config.tlm0_en)
        {
            if (telemetryNamesTimer.due(millis()))
            {
                telemetryNamesTimer.restart(millis(), fw::aprs::telemetryNamesInterval() * 1000);
                sendTelemetry_0_metadata();
            }

            if (telemetryTimer.due(millis()))
            {
                telemetryTimer.restart(millis(), fw::aprs::telemetryInterval() * 1000);
                Sleep_Activate.fetch_and(static_cast<uint8_t>(~ACTIVATE_TELEMETRY), std::memory_order_relaxed);
                fw::power::noteStandbyActivity(5000);
                if (systemTLM.Sequence >= 999)
                    systemTLM.Sequence = 0;
                else
                    systemTLM.Sequence++;
                getTelemetry_0();
                sendTelemetry_0_data();
            }
        }
    }
}
