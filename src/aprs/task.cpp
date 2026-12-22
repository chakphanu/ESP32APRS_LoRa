#include "aprs/task.h"
#include "main.h"
#include "aprs/beacon.h"
#include "aprs/station.h"
#include "aprs/telemetry.h"
#include "board/power_state.h"
#include "board/boot_pin.h"
#include "app/power_activity.h"
#include "commands/bt.h"
#include "display/queue.h"
#include "digirepeater.h"
#include "handleATCommand.h"
#include "messaging/signed_at.h"
#include "igate.h"
#include "intervals.h"
#include "message.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position_read.h"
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
#include <atomic>

#ifdef BLUETOOTH
#if !defined(CONFIG_IDF_TARGET_ESP32)
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#else
#include <BluetoothSerial.h>
#endif
#endif

AX25Msg incomingPacket;
// Only taskAPRS adds received packets to the history with this one.
static fw::aprs::HistoryWorkspace rxHistory;
long sendTimer = 0;
long timeAprs;
unsigned long timerAPRS_old;
uint32_t timeSlot;
unsigned long WxInterval;
unsigned long WxIntervalAvg = 0;
unsigned long msgInterval;
int trkTlmInvCount = 0;
int igateTlmInvCount = 0;
int digiTlmInvCount = 0;

namespace {

// One scheduled WX attempt. Every output is rendered from one frame: one plan,
// one sensor snapshot, one position and the summary of at most one advance.
void weatherCycle(char *sts)
{
    const auto attempt = fw::aprs::prepareWeatherReport();
    if (!attempt.sensorsReady())
    {
        log_d("WX: not ready (plan %d, sensors %d), retry", int(attempt.planned), int(attempt.sensors));
        return;
    }
    auto *frame = attempt.frame;
    const auto &plan = frame->plan;
#ifdef LOG_FILE
    if (attempt.positioned && plan.log)
    {
        const fw::storage::WeatherLog report{frame->sensors, frame->station, frame->gnss,
                                             plan.bindings.fields, fw::wx::fieldCount,
                                             plan.columns, frame->gnssBusy};
        logWeather(report);
    }
#endif
    if (attempt.length)
    {
        WxInterval = millis() + (plan.interval * 1000);
        Sleep_Activate &= ~ACTIVATE_WX;
        fw::power::noteStandbyActivity(5000);
        log_d("WX_REPORT: %s", frame->text);
        pkgTxPush(frame->text, attempt.length, 0, plan.channels);
#ifdef OLED
        sprintf(sts, "--src call--\n%s\nDelay: %dms.", plan.mycall, (plan.interval * 1000));
        pushTxDisp(TXCH_RF, "WX REPORT", sts);
#endif
    }
#ifdef MQTT
    // The sample is published on every attempt with a snapshot, as before,
    // from the same snapshot. The text buffer is reused for it.
    if (plan.mqtt && fw::network::mqttConnected())
    {
        if (fw::wx::renderJson(*frame, false, frame->text, sizeof(frame->text)))
        {
            log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, frame->text);
            fw::network::mqttPublish(config.mqtt_topic, frame->text);
        }
    }
#endif
    (void)sts;
}

#ifdef MQTT
// The 600 s average reads its own snapshot and never advances the history.
// False asks for a retry in 10 s.
bool publishWeatherAverage()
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
#endif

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

__attribute__((noinline)) void queueStationReport(size_t (*format)(const StationPosition &, std::string_view, char *, size_t),
                                                  const StationPosition &position, std::string_view telemetry, uint8_t channels)
{
    char line[sizeof(txQueueType::Info)];
    const size_t length = format(position, telemetry, line, sizeof(line));
    log_d("%s_POSITION: %s", format == igateReport ? "IGATE" : "DIGI", line);
    if (length)
        pkgTxPush(line, length, 0, channels);
}

} // namespace

static std::atomic<uint8_t> reportRequests{0};
void reportAgain(uint8_t reports) { reportRequests |= reports; }

void taskAPRS(void *pvParameters)
{
#ifdef BLUETOOTH
    static KissParser bluetoothKiss;
#endif
    char sts[50];
    unsigned long tickInterval = 0;
    unsigned long DiGiInterval = 0;

    unsigned long igateSTSInterval = 0;
    unsigned long digiSTSInterval = 0;
    unsigned long trkSTSInterval = 0;

    log_d("Task APRS has been start");

#ifdef T_BEAM_S3_BPF
    pinMode(fw::board::bpfTaskOutputPin, OUTPUT);
    digitalWrite(fw::board::bpfTaskOutputPin, HIGH);
#endif
    fw::radio::startRadios();
    // APRS_setCallsign(config.igate_mycall, config.igate_ssid);
    sendTimer = millis() - (fw::aprs::igateInterval() * 1000) + 30000;
    // igateTLM.TeleTimeout = millis() + 60000; // 1Min

    timeAprs = 0;
    timeSlot = millis();

    msgInterval = millis() + 30000;

    tx_interval = fw::aprs::trackerInterval();
    reportAgain(AllReports);
    // Only taskAPRS owns this scratch line. Queues and history keep their own copies.
    String tnc2;
    if (!tnc2.reserve(fw::aprs::tnc2Capacity))
        log_w("TNC2 reserve failed, growing the buffer on demand");
    AFSKInitAct = true;
    WxIntervalAvg = millis() + (600 * 1000);
    WxInterval = millis() + (fw::aprs::weatherInterval() * 1000);
    log_d("Task APRS init susses....");
    for (;;)
    {
        long now = millis();
        // wdtSensorTimer = now;
        time_t timeStamp;
        time(&timeStamp);
        if (const uint8_t asked = reportRequests.exchange(0))
        {
            const bool start = (asked & AllReports) == AllReports;
            // A user changes one part after the other.
            const uint32_t wait = start ? 10000 : 30000, first = millis() + wait;
            if (asked & TrackerReports)
            {
                if (start)
                    tickInterval = first;
                tx_counter = tx_interval > wait / 1000 ? tx_interval - wait / 1000 : 0;
                trkSTSInterval = first + 5000;
            }
            if (asked & IgateReports)
            {
                iGatetickInterval = first;
                igateSTSInterval = first + 5000;
            }
            if (asked & DigiReports)
            {
                DiGiInterval = first;
                digiSTSInterval = first + 5000;
            }
            if ((asked & WeatherReport) && !start)
                WxInterval = first;
            if (asked & SystemTelemetry)
            {
                // The names go first, or a receiver shows the new numbers with the old ones.
                systemTLM.ParmTimeout = millis() + 20000;
                systemTLM.TeleTimeout = millis() + 30000;
            }
            // A sequence number that ends with 00 brings the names.
            if (asked & IgateNames)
                IGATE_TLM_SEQ = (IGATE_TLM_SEQ + 99) / 100 * 100;
            if (asked & DigiNames)
                DIGI_TLM_SEQ = (DIGI_TLM_SEQ + 99) / 100 * 100;
            if (asked & TrackerNames)
                TLM_SEQ = (TLM_SEQ + 99) / 100 * 100;
        }
        timerAPRS = micros() - timerAPRS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerAPRS_old = micros();

        if (now > msgInterval)
        {
            msgInterval = millis() + config.msg_interval;
            sendAPRSMessageRetry();
        }
        fw::signed_at::service();

#ifdef BLUETOOTH
#if !defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32C6)
        if (NuSerial.isConnected())
        {
            if (NuSerial.available())
            {
                log_d("Bluetooth RX Data: %d Byte", NuSerial.available());
                if (config.bt_mode == 1)
                { // TNC2RAW MODE
                    String rxValue = NuSerial.readString();
                    uint8_t SendMode = 0;
                    if (config.igate_loc2rf)
                        SendMode |= RF_CHANNEL;
                    if (config.igate_loc2inet)
                        SendMode |= INET_CHANNEL;
#ifdef RF2
                    if (config.igate_loc2rf2)
                        SendMode |= RF2_CHANNEL;
#endif
                    pkgTxPush(rxValue.c_str(), rxValue.length(), 1, SendMode);
                }
                else if (config.bt_mode == 2)
                {
                    // KISS MODE
                    size_t num = NuSerial.available();
                    for (int i = 0; i < num; i++)
                    {
                        bluetoothKiss.feed((uint8_t)NuSerial.read());
                    }
                }
                else if (config.bt_mode == 3)
                { // AT COMMAND
                    String cmd = NuSerial.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()), AtSource::Bluetooth, bleReplyLimit());
                    if (ret != "")
                        NuSerial.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
        }
#else
        if (SerialBT.available())
        {
            log_d("Bluetooth RX Data: %d Byte", SerialBT.available());
            if (config.bt_mode == 1)
            { // TNC2RAW MODE
                String rxValue = SerialBT.readString();
                uint8_t SendMode = 0;
                if (config.igate_loc2rf)
                    SendMode |= RF_CHANNEL;
                if (config.igate_loc2inet)
                    SendMode |= INET_CHANNEL;
#ifdef RF2
                if (config.igate_loc2rf2)
                    SendMode |= RF2_CHANNEL;
#endif
                pkgTxPush(rxValue.c_str(), rxValue.length(), 1, SendMode);
            }
            else if (config.bt_mode == 2)
            {
                // KISS MODE
                size_t num = SerialBT.available();
                for (int i = 0; i < num; i++)
                {
                    bluetoothKiss.feed((uint8_t)SerialBT.read());
                }
            }
            else if (config.bt_mode == 3)
            { // AT COMMAND
                String cmd = SerialBT.readStringUntil('\n');
                cmd.trim();
                String ret = handleATCommand(String((char *)cmd.c_str()), AtSource::Bluetooth);
                if (ret != "")
                    SerialBT.println(ret);
                log_d("AT-Command response: %s", ret.c_str());
            }
        }
#endif
#endif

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
                if (millis() > trkSTSInterval)
                {
                    trkSTSInterval = millis() + (config.trk_sts_interval * 1000);
                    tracker_status(config.trk_status);
                }
            }
            // A busy GNSS read defers the whole tick to the next pass:
            // tickInterval, tx_counter and the SmartBeacon state stay as they
            // are, as if the tick had not come due yet.
            if (millis() > tickInterval && (!trackerGps || position.get()))
            {
                tickInterval = millis() + 1000;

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
                    SB_SPEED_OLD = SB_SPEED;
                    if (!fix.motionValid)
                    {
                        // No current speed/course reading (no RMC with a fix,
                        // or aged out): forget the old speed and keep the
                        // heading out of corner pegging.
                        SB_SPEED = 0;
                    }
                    else if (fix.qualityValid && fix.quality.satellites > 3 && fix.quality.hdop() < 10)
                    {
                        SB_SPEED = (unsigned char)fix.speedKmh();
                        if (fix.speedKmh() > config.trk_lspeed)
                            SB_HEADING = (int16_t)fix.courseDeg;
                    }
                    else
                    {
                        if (SB_SPEED > 0)
                            SB_SPEED--;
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
                Sleep_Activate &= ~ACTIVATE_TRACKER;
                fw::power::noteStandbyActivity(5000);
                if (config.trk_tlm_interval > 0)
                {
                    trkTlmInvCount++;
                    if ((trkTlmInvCount >= config.trk_tlm_interval) || (TLM_SEQ == 0) || (config.trk_smartbeacon && (tx_interval == fw::aprs::standingInterval())))
                    {
                        fw::aprs::PositionTelemetryPlan plan;
                        if (fw::aprs::capturePositionTelemetryPlan(
                                plan, config.trk_tlm_sensor, config.trk_tlm_precision, config.trk_tlm_factor,
                                config.trk_tlm_offset))
                            trkTlmInvCount = 0;
                        else
                            --trkTlmInvCount;
                        if (plan.channels.count)
                        {
                            if ((TLM_SEQ % 100) == 0)
                                sendTelemetry_trk_metadata(plan.channels);

                            if (++TLM_SEQ > 8279)
                                TLM_SEQ = 0;
                            fw::aprs::appendPositionTelemetry(extra, TLM_SEQ, plan);
                        }
                    }
                }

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
#ifdef LOG_FILE
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(fix);
                    }
#endif
                }
                else // TRACKER by FIX position
                {
                    queueTrackerReport(nullptr, extraText);
#ifdef LOG_FILE
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(fw::position::fixed(config.trk_lat, config.trk_lon, config.trk_alt));
                    }
#endif
                }

                log_d("TRACKER EVENT_TX_POSITION=%d\t INTERVAL=%d\n", EVENT_TX_POSITION, tx_interval);
                tx_counter = 0;
                EVENT_TX_POSITION = 0;
                last_heading = SB_HEADING;
#if defined OLED || defined ST7735_160x80
                if (trackerGps)
                {
                    sprintf(sts, "POSITION GPS\nSPD %dkPh/%d\nINTERVAL %ds", SB_SPEED, SB_HEADING, tx_interval);
                    // else
                    //     sprintf(sts, "POSITION GPS\nGPS INVALID\nINTERVAL %ds", tx_interval);
                }
                else
                {
                    sprintf(sts, "POSITION FIX\nINTERVAL %ds", tx_interval);
                }
                char name[sizeof(txDisp::name)];
                fw::aprs::LineWriter label(name, sizeof(name));
                if (strlen(config.trk_item) > 3)
                    label.append(config.trk_item);
                else
                    appendStation(label, fw::aprs::trackerRoute());
                pushTxDisp(TXCH_RF, name, sts);
#endif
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
                mirrorExternalTnc(pkg, inPkg.body, tnc2, hasTnc2);
#ifdef BLUETOOTH
                if (config.bt_master)
                { // Output TNC2RAW to BT Serial
                  // SerialBT.println(tnc2);
                    if (hasTnc2 && (config.bt_mode == 1 || config.bt_mode == 3))
                    {
                        const auto *bytes = reinterpret_cast<const uint8_t *>(tnc2.c_str());
#if defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6)
                        SerialBT.write(bytes, tnc2.length());
#else
                        if (NuSerial.isConnected())
                        {
                            NuSerial.write(bytes, tnc2.length());
                        }
#endif
                    }
                    else if (config.bt_mode == 2)
                    { // KISS
                        const size_t sz = kiss_wrapper(pkg, inPkg.body);
#if defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6)
                        SerialBT.write(pkg, sz);
#else
                        if (NuSerial.isConnected())
                        {
                            NuSerial.write(pkg, sz);
                        }
#endif
                    }
                }
#endif
            }

#ifdef MQTT
            if (hasTnc2 && config.en_mqtt && fw::network::mqttConnected() && (config.mqtt_topic_flag & MQTT_TOPIC_TNC))
            {
                log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, tnc2.c_str());
                fw::network::mqttPublish(config.mqtt_topic, tnc2.c_str());
            }
#endif

            // Classify the decoded field once, including frames too short for TNC2.
            rxType = pkgType(reinterpret_cast<const char *>(incomingPacket.info), incomingPacket.len);
            if (hasTnc2)
            {
                log_d("RX: %s", tnc2.c_str());
                char call[11];
                if (incomingPacket.src.ssid > 0)
                    snprintf(call, sizeof(call), "%s-%d", incomingPacket.src.call, incomingPacket.src.ssid);
                else
                    snprintf(call, sizeof(call), "%s", incomingPacket.src.call);

                const int idx = pkgListUpdate(rxHistory, call, tnc2.c_str(), rxType, 0, &rxInfo);
#if defined OLED || defined ST7735_160x80
                if (idx >= 0 && config.dispRF)
                    pushRxDisp(tnc2.c_str(), tnc2.length(), rxType);
#endif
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
                if (millis() > igateSTSInterval)
                {
                    igateSTSInterval = millis() + (config.igate_sts_interval * 1000);
                    igate_status(config.igate_status);
                }
            }
            // IGATE Position
            if (config.igate_bcn)
            {
                if (millis() > iGatetickInterval)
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
                            position = {fix.latitude, fix.longitude, fix.altitudeM()};
                            positioned = true;
#ifdef LOG_FILE
                            if (config.log & LOG_IGATE)
                            {
                                logIGate(fix);
                            }
#endif
                        }
                    }
                    else
                    { // IGATE Send fix position
                        position = {config.igate_lat, config.igate_lon, config.igate_alt};
                        positioned = true;
#ifdef LOG_FILE
                        if (config.log & LOG_IGATE)
                        {
                            logIGate(fw::position::fixed(config.igate_lat, config.igate_lon, config.igate_alt));
                        }
#endif
                    }
                    if (positioned)
                    {
                        char telemetryText[fw::aprs::telemetryBase91Capacity];
                        fw::aprs::LineWriter telemetry(telemetryText, sizeof(telemetryText));
                        iGatetickInterval = millis() + (fw::aprs::igateInterval() * 1000);
                        Sleep_Activate &= ~ACTIVATE_IGATE;
                        fw::power::noteStandbyActivity(5000);
                        if (config.igate_tlm_interval > 0)
                        {
                            igateTlmInvCount++;
                            if ((igateTlmInvCount >= config.igate_tlm_interval) || (IGATE_TLM_SEQ == 0))
                            {
                                fw::aprs::PositionTelemetryPlan plan;
                                if (fw::aprs::capturePositionTelemetryPlan(
                                        plan, config.igate_tlm_sensor, config.igate_tlm_precision, config.igate_tlm_factor,
                                        config.igate_tlm_offset))
                                    igateTlmInvCount = 0;
                                else
                                    --igateTlmInvCount;
                                if (plan.channels.count)
                                {
                                    if ((IGATE_TLM_SEQ % 100) == 0)
                                        sendTelemetry_igate_metadata(plan.channels);

                                    if (++IGATE_TLM_SEQ > 8279)
                                        IGATE_TLM_SEQ = 0;
                                    fw::aprs::appendPositionTelemetry(telemetry, IGATE_TLM_SEQ, plan);
                                }
                            }
                        }
                        if (config.igate_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", int(fw::aprs::igateInterval()));
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", int(fw::aprs::igateInterval()));

                        queueStationReport(igateReport, position, telemetryText, fw::aprs::igateChannels());
#if defined OLED || defined ST7735_160x80
                        pushTxDisp(TXCH_RF, "TX IGATE", sts);
#endif
                    }
                }
            }
            // IGATE send to inet
            if ((newIGatePkg && aprsUplinkActive() == true))
            {
                newIGatePkg = false;
                // if (config.rf2inet && aprsClient.connected())
                if (config.rf2inet)
                {
                    int ret = 0;
                    // IGate Filter RF->INET
                    if ((config.rf2inetFilter & FILTER_ENABLE_ALL) || (rxType & config.rf2inetFilter))
                        ret = igateProcess(incomingPacket);
                    if (ret == 0)
                    {
                        status.dropCount++;
                        // igateTLM.DROP++;
                    }
                    else
                    {
                        status.rf2inet++;
                        // igateTLM.RF2INET++;
                    }
                }
            }
        }

        // Digi Repeater Process
        if (config.digi_en || (config.digi_auto && !aprsFeedActive()))
        {
            if (config.digi_sts_interval > 10)
            {
                if (millis() > digiSTSInterval)
                {
                    digiSTSInterval = millis() + (config.digi_sts_interval * 1000);
                    digi_status(config.digi_status);
                }
            }
            // DIGI Position
            if (config.digi_bcn)
            {
                // A missing fix still spends the interval; a busy GNSS read
                // does not and retries on the next pass.
                fw::position::PositionData fix{};
                if (millis() > DiGiInterval && (!config.digi_gps || fw::aprs::readGnss(fix)))
                {
                    DiGiInterval = millis() + (fw::aprs::digiInterval() * 1000);
                    StationPosition position{};
                    bool positioned = false;
                    if (config.digi_gps)
                    { // DIGI Send GPS position
                        if (fix.valid)
                        {
                            position = {fix.latitude, fix.longitude, fix.altitudeM()};
                            positioned = true;
#ifdef LOG_FILE
                            if (config.log & LOG_DIGI)
                            {
                                logDigi(fix);
                            }
#endif
                        }
                    }
                    else
                    { // DIGI Send fix position
                        position = {config.digi_lat, config.digi_lon, config.digi_alt};
                        positioned = true;
#ifdef LOG_FILE
                        if (config.log & LOG_DIGI)
                        {
                            logDigi(fw::position::fixed(config.digi_lat, config.digi_lon, config.digi_alt));
                        }
#endif
                    }
                    if (positioned)
                    {
                        char telemetryText[fw::aprs::telemetryBase91Capacity];
                        fw::aprs::LineWriter telemetry(telemetryText, sizeof(telemetryText));
                        Sleep_Activate &= ~ACTIVATE_DIGI;
                        fw::power::noteStandbyActivity(5000);
                        if (config.digi_tlm_interval > 0)
                        {
                            digiTlmInvCount++;
                            if ((digiTlmInvCount >= config.digi_tlm_interval) || (DIGI_TLM_SEQ == 0))
                            {
                                fw::aprs::PositionTelemetryPlan plan;
                                if (fw::aprs::capturePositionTelemetryPlan(
                                        plan, config.digi_tlm_sensor, config.digi_tlm_precision, config.digi_tlm_factor,
                                        config.digi_tlm_offset))
                                    digiTlmInvCount = 0;
                                else
                                    --digiTlmInvCount;
                                if (plan.channels.count)
                                {
                                    if ((DIGI_TLM_SEQ % 100) == 0)
                                        sendTelemetry_digi_metadata(plan.channels);

                                    if (++DIGI_TLM_SEQ > 8279)
                                        DIGI_TLM_SEQ = 0;
                                    fw::aprs::appendPositionTelemetry(telemetry, DIGI_TLM_SEQ, plan);
                                }
                            }
                        }
                        if (config.digi_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", int(fw::aprs::digiInterval()));
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", int(fw::aprs::digiInterval()));

                        queueStationReport(digiReport, position, telemetryText, fw::aprs::digiChannels());
#if defined OLED || defined ST7735_160x80
                        pushTxDisp(TXCH_RF, "TX DIGI POS", sts);
#endif
                    }
                }
            }

            // Repeater packet
            if (newDigiPkg)
            {
                newDigiPkg = false;
                Sleep_Activate &= ~ACTIVATE_DIGI;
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
#if defined OLED || defined ST7735_160x80
                            sprintf(sts, "--src call--\n%s\nDelay: %dms.", incomingPacket.src.call, digiDelay);
                            pushTxDisp(TXCH_DIGI, "DIGI REPEAT", sts);
#endif
                        }
                        else if (tnc2.length() < sizeof(txQueueType::Info))
                            status.dropCount++;
                    }
                }
            }
        }

        // Weather
        if (config.wx_en)
        {
            if (millis() > WxInterval)
            {
                // Retry in 10 s unless a report was queued.
                WxInterval = millis() + (10 * 1000);
                weatherCycle(sts);
            }
#ifdef MQTT
            if (millis() > WxIntervalAvg)
            {
                WxIntervalAvg = millis() + (600 * 1000);
                if (!publishWeatherAverage())
                    WxIntervalAvg = millis() + (10 * 1000);
            }
#endif
        }

        if (config.tlm0_en)
        {
            if (systemTLM.ParmTimeout < millis())
            {
                systemTLM.ParmTimeout = millis() + (fw::aprs::telemetryNamesInterval() * 1000);
                sendTelemetry_0_metadata();
            }

            if (systemTLM.TeleTimeout < millis())
            {
                systemTLM.TeleTimeout = millis() + (fw::aprs::telemetryInterval() * 1000);
                Sleep_Activate &= ~ACTIVATE_TELEMETRY;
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
