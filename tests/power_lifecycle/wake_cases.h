// Exercise the production coordinator and poll task using mock task and clock
// boundaries. The radio barrier waits outside the activity critical section.
struct PollBarrier
{
    std::mutex mutex;
    std::condition_variable cv;
    bool entered = false;
    bool released = false;

    void producer()
    {
        std::unique_lock<std::mutex> lock(mutex);
        entered = true;
        cv.notify_all();
        cv.wait(lock, [&] { return released; });
    }

    void wait()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&] { return entered; });
    }

    void release()
    {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        cv.notify_all();
    }
};
PollBarrier *pollBarrier;
void holdPoll() { pollBarrier->producer(); }

void expectStayAwake()
{
    const auto offs = count(Event::PowerOff);
    const auto ons = count(Event::PowerOn);
    check(!fw::power::activityPending(), "Wake request leaked into awake phase");
    advance(1001);
    check(awake() && count(Event::PowerOff) == offs && count(Event::PowerOn) == ons,
          "Entered sleep before new standby deadline");
}

void parkA(uint16_t hold = 60)
{
    config.pwr_stanby_delay = hold;
    begin(MODE_A);
    servicePower();
    check(fw::power::isPowerSaving() && !pwr_status, "Expected ParkedA");
}

void lateWake(bool forced, bool producerFirst)
{
    parkA(2);
    receiveRadio();
    check(fw::power::activityPending(), "Radio did not request wake");
    PollBarrier barrier;
    pollBarrier = &barrier;
    // The mocked lock allows preemption just before or just after the real
    // production noteActivity critical section.
    onPollResult = producerFirst
        ? +[] { afterActivityLock = holdPoll; }
        : +[] { beforeActivityLock = holdPoll; };
    std::thread radio(receiveRadio);
    barrier.wait();
    try
    {
        if (forced)
        {
            config.pwr_mode = MODE_B;
            pendingInet = true;
            timeSleep = now + 60000;
            servicePower();
            config.pwr_mode = MODE_A;
            pendingInet = false;
            timeSleep = now;
        }
        else
            advance(1001);
        checkWake(MODE_A);
    }
    catch (...)
    {
        barrier.release();
        radio.join();
        throw;
    }
    const auto restoredAt = now;
    barrier.release();
    radio.join();
    onPollResult = nullptr;
    check(fw::power::standbyDeadline() == restoredAt + 2000,
          "Late radio publication shortened the renewed standby");
    expectStayAwake();
}

void awakeActivity(bool button)
{
    config.pwr_stanby_delay = 60;
    begin(MODE_A);
    if (button) pressButton(1);
    else receiveRadio();
    check(!fw::power::activityPending() && fw::power::standbyDeadline() == now + 60000,
          "Awake activity did not renew standby");
    servicePower();
    expectStayAwake();
}

void radioOrButtonWake(bool button)
{
    parkA();
    if (button) pressButton(1);
    else receiveRadio();
    pendingInet = true;
    advance(1001);
    check(fw::power::activityPending() && fw::power::isPowerSaving() && !pwr_status,
          "Normal wake request lost while TX pending");
    pendingInet = false;
    advance(1001);
    checkWake(MODE_A);
    expectStayAwake();
}

void admissionBoundary(bool after)
{
    config.pwr_stanby_delay = 60;
    begin(MODE_A);
    if (after) onSensorPark = receiveRadio;
    else onTxIdle = receiveRadio;
    servicePower();
    onSensorPark = nullptr;
    if (after)
    {
        check(fw::power::activityPending() && fw::power::isPowerSaving(),
              "Wake on the parked side of A commit was lost");
        advance(1001);
        checkWake(MODE_A);
    }
    else
    {
        CHECK_POWER(Awake, EnterA, Activity, Deferred, 0);
        check(awake() && !count(Event::PowerOff), "A ignored activity before commit");
    }
    expectStayAwake();
}

void noRadioActivity()
{
    parkA();
    const auto deadline = fw::power::standbyDeadline();
    pollResult = false;
    receiveRadio();
    check(!fw::power::activityPending() && deadline == fw::power::standbyDeadline(),
          "Empty poll changed standby");
    advance(1001);
    check(fw::power::isPowerSaving(), "Empty poll woke A");
    advance(1001);
    checkWake(MODE_A);
    expectStayAwake();
}

void chargingActivity(bool parked)
{
    if (parked)
    {
        parkA();
        PMU.charging = true;
        advance(3000);
        check(fw::power::isPowerSaving() && !pwr_status, "Charging woke A by itself");
        receiveRadio();
        advance(1001);
        checkWake(MODE_A);
    }
    else
    {
        config.pwr_stanby_delay = 60;
        begin(MODE_A);
        PMU.charging = true;
        servicePower();
        check(awake() && !count(Event::PowerOff), "Charging did not defer A");
    }
    expectStayAwake();
}

void retryAfterActivity(const std::string &cause, const std::string &activity)
{
    config.pwr_stanby_delay = 60;
    begin(MODE_B);
    if (cause == "pause") pauseAllowed = false;
    else if (cause == "network") networkIdle = false;
    else if (cause == "manual") vTaskSuspend(taskNetworkHandle);
    else if (cause == "socket") busy = true;
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    servicePower();
    check(awake() && !count(Event::PowerOff) && !pauseHeld &&
          taskNetworkHandle == network && taskSensorHandle == sensor,
          "Fixture failed to defer admission");
    pauseAllowed = true;
    networkIdle = true;
    busy = false;
    if (cause == "manual") vTaskResume(taskNetworkHandle);
    if (activity == "radio") receiveRadio();
    else if (activity == "button") pressButton(1);
    else if (activity == "charging") PMU.charging = true;
    else if (activity == "plain")
        fw::power::noteStandbyActivity();
    if (activity == "idle")
    {
        advance(1001);
        checkWake(MODE_B);
        check(count(Event::LightSleep) == 1, "Due retry without activity was lost");
        return;
    }
    expectStayAwake();
    PMU.charging = false;
    now = std::max<unsigned long>(fw::power::standbyDeadline() + 1, timeSleep + 1);
    servicePower();
    checkWake(MODE_B);
}

// The mock writer updates the live configuration under its edit guard.
void commitStandbyEdit(uint16_t seconds)
{
    config.pwr_stanby_delay = seconds;
    fw::settings::publishStandbyDelay(seconds);
}

void activityDuringPause(int mode, const std::string &kind)
{
    config.pwr_stanby_delay = 60;
    begin(mode);
    if (kind == "radio") onPause = receiveRadio;
    else if (kind == "button") onPause = [] { pressButton(1); };
    else if (kind == "plain") onPause = [] { fw::power::noteStandbyActivity(); };
    else if (kind == "charging")
    {
        onPause = [] {
            commitStandbyEdit(20);
            PMU.charging = true;
        };
    }
    else if (kind == "network_claim")
        onNetworkState = receiveRadio;
    else if (kind == "config") onPause = [] { config.pwr_mode = MODE_A; };
    else if (kind == "off") onPause = [] { config.pwr_en = false; };
    else if (kind == "read") onPause = [] { readAllowed = false; };
    else if (kind == "tx") onPause = [] { pendingInet = true; };
    else if (kind == "activate") onPause = [] { Sleep_Activate = ACTIVATE_WIFI; };
    else if (kind == "tick") onPause = [] { timeSleep.store(now + 5000); };
    else if (kind == "network_tick") onNetworkState = [] { timeSleep.store(now + 5000); };
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    servicePower();
    check(awake() && taskNetworkHandle == network && taskSensorHandle == sensor &&
          networkIdle && !pauseHeld && count(Event::Pause) == 1 && count(Event::Unpause) == 1 &&
          !count(Event::PowerOff) && !count(Event::NetworkDelete) && !count(Event::SensorDelete),
          "Revalidation failed to cancel admission without losing resource ownership");
    if (kind == "tick" || kind == "network_tick")
        check(timeSleep.load() == now + 5000, "Admission cleared a tracker postponement");
    if (kind == "charging")
        check(fw::power::standbyDeadline() == now + 20000,
              "Post-Pause charging used stale settings");
    if (kind == "radio" || kind == "plain" || kind == "button" || kind == "charging" ||
        kind == "network_claim" || kind == "activate" || kind == "tick" || kind == "network_tick")
    {
        const auto snap = powerSnapshotForTest();
        check(snap.reason == fw::power::Reason::Activity && snap.lastOutcome == fw::fsm::Outcome::Deferred,
              "Admission activity reason not published");
    }
}

void activityDuringFailedSocket()
{
    config.pwr_stanby_delay = 60;
    begin(MODE_B);
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    busy = true;
    beforeSocketTake = receiveRadio;
    servicePower();
    CHECK_POWER(Awake, EnterB, SocketBusy, Retry, 1);
    check(awake() && taskNetworkHandle == network && taskSensorHandle == sensor &&
          networkIdle && !pauseHeld && !count(Event::NetworkDelete) &&
          fw::power::standbyDeadline() == now + 60000,
          "Failed socket claim lost newly published activity or resource ownership");
    busy = false;
    expectStayAwake();
    now = fw::power::standbyDeadline() + 1;
    servicePower();
    checkWake(MODE_B);
}

void crossTaskDeadline()
{
    config.pwr_stanby_delay = 60;
    begin(MODE_B);
    const auto start = now;
    std::thread web([&] { fw::power::noteStandbyActivity(); });
    web.join();
    check(fw::power::standbyDeadline() == start + 60000, "Web deadline lost");
    std::thread aprs([&] { fw::power::noteStandbyActivity(5000); });
    aprs.join();
    check(fw::power::standbyDeadline() == start + 5000, "Earlier APRS replacement lost");
    servicePower();
    expectStayAwake();
    now = start + 5000;
    servicePower();
    check(awake() && !count(Event::PowerOff), "B entered at equal deadline");
    now = timeSleep + 1;
    servicePower();
    checkWake(MODE_B);
}

void publishedStandbyTransition(int mode, bool raising)
{
    const uint16_t before = raising ? 0 : 9999;
    const uint16_t after = raising ? 60 : 0;
    config.pwr_stanby_delay = before;
    begin(mode);
    commitStandbyEdit(after);
    receiveRadio();
    check(fw::power::standbyDeadline() == now + after * 1000UL,
          "RF used the stale delay after settings edit completed");
    fw::power::noteStandbyActivity();
    check(fw::power::standbyDeadline() == now + after * 1000UL,
          "Web/APRS used the stale delay after settings edit completed");
    pressButton(1);
    check(fw::power::standbyDeadline() == now + after * 1000UL,
          "Button used the stale delay after settings edit completed");
    servicePower();
    check(awake() && !count(Event::PowerOff), "Admission ignored deadline equality or hold");
    if (raising)
    {
        expectStayAwake();
        return;
    }
    try { advance(1001); }
    catch (const DeepSleep &) {}
    if (mode == MODE_A)
        check(fw::power::isPowerSaving() && !pwr_status, "New zero delay did not admit A");
    else if (mode == MODE_B)
        checkWake(MODE_B);
    else
        check(count(Event::DeepSleep) == 1, "New zero delay did not admit C");
}

void cachedStandby()
{
    config.pwr_stanby_delay = 60;
    begin(MODE_A);
    config.pwr_stanby_delay = 10;
    readAllowed = false;
    receiveRadio();
    check(fw::power::standbyDeadline() == now + 60000, "Poll used unpublished config");
    servicePower();
    CHECK_POWER(Awake, SleepCheck, SettingsBusy, Deferred, 0);
    commitStandbyEdit(10);
    receiveRadio();
    check(fw::power::standbyDeadline() == now + 10000, "Settings edit did not publish delay");
    readAllowed = true;
    advance(1001);
    check(awake() && !count(Event::PowerOff), "Cached activity did not defer admission");
}

void liveStandbyRestore(bool modeB)
{
    config.pwr_stanby_delay = 60;
    begin(modeB ? MODE_B : MODE_A);
    if (modeB)
    {
        onLightReturn = [] {
            radioHalBusy = true;
            readAllowed = false;
        };
    }
    else
    {
        servicePower();
        receiveRadio();
        radioHalBusy = true;
        readAllowed = false;
    }
    advance(3000);
    check(fw::power::isPowerSaving() && !pwr_status && !restoreGuardHeld,
          "Fixture did not defer restore under radio contention");
    config.pwr_gpio = 12;
    config.pwr_active = false;
    commitStandbyEdit(20);
    radioHalBusy = false;
    // A save completed while the board was settling; the original rail
    // control must still be restored, and the new standby delay must apply.
    onDelay = [] { commitStandbyEdit(7); };
    advance(1000);
    checkWake(modeB ? MODE_B : MODE_A);
    check(!restoreGuardHeld && fw::power::standbyDeadline() == now + 7000,
          "Restore renewed standby with a stale settings snapshot");
    for (const auto &entry : trace)
        if (entry.event == Event::ControlOn)
            check(entry.value == powerControlValue({40, true}),
                  "Live edit replaced parked rail control");
}

void liveStandbyCharging(int mode)
{
    config.pwr_stanby_delay = 0;
    begin(mode);
    PMU.charging = true;
    onChargingRead = [] { commitStandbyEdit(60); };
    servicePower();
    check(awake() && !count(Event::PowerOff) &&
          fw::power::standbyDeadline() == now + 60000,
          "Charging renewed standby with a stale settings snapshot");
}

void gnssActivity()
{
    parkA();
    config.pwr_mode = MODE_B;
    config.gnss_enable = true;
    gpsStatus = fw::data::ReadStatus::Ok;
    gpsSnapshot.value.source = fw::position::Source::Gnss;
    gpsSnapshot.value.valid = true;
    gpsSnapshot.value.quality = {4, 400};
    gpsSnapshot.value.speedCentiKnots = 594;
    gpsSnapshot.value.qualityValid = gpsSnapshot.value.motionValid = true;
    config.trk_en = true;
    config.trk_gps = true;
    config.trk_slowinterval = 19;
    const auto update = [] {
        const unsigned copies = gpsCopies;
        updatePowerActivity();
        check(gpsCopies == copies + 1, "GNSS power decision did not acquire one snapshot");
    };
    const auto oldDeadline = fw::power::standbyDeadline();

    SB_SPEED = 10;
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "Slow tracker changed standby");
    SB_SPEED = 11;

    config.gnss_enable = false;
    const unsigned copies = gpsCopies;
    updatePowerActivity();
    check(gpsCopies == copies && fw::power::standbyDeadline() == oldDeadline,
          "Disabled GNSS changed standby or acquired a snapshot");
    config.gnss_enable = true;

    for (auto status : {fw::data::ReadStatus::Busy, fw::data::ReadStatus::Empty})
    {
        gpsStatus = status;
        update();
        check(fw::power::standbyDeadline() == oldDeadline && !fw::power::activityPending(),
              "Unavailable GNSS changed standby or requested wake");
    }
    gpsStatus = fw::data::ReadStatus::Ok;
    gpsSnapshot.value.quality = {0, 9999};
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "No-fix quality changed standby");

    gpsSnapshot.value.quality = {3, 400};
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "Satellite threshold changed standby");
    gpsSnapshot.value.quality = {4, 500};
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "HDOP threshold changed standby");
    gpsSnapshot.value.quality = {4, 400};
    gpsSnapshot.value.speedCentiKnots = 539;
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "GPS speed threshold changed standby");
    gpsSnapshot.value.speedCentiKnots = 540;
    // Kept values that would pass are no reading once a bit is withdrawn.
    gpsSnapshot.value.qualityValid = false;
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "Placeholder SAT/HDOP changed standby");
    gpsSnapshot.value.qualityValid = true;
    gpsSnapshot.value.motionValid = false;
    update();
    check(fw::power::standbyDeadline() == oldDeadline, "Placeholder speed changed standby");
    gpsSnapshot.value.motionValid = true;
    update();
    check(fw::power::standbyDeadline() == now + 19000 && !fw::power::activityPending(),
          "GNSS slow tracker branch changed wake policy");
    config.trk_gps = false;
    config.trk_interval = 7;
    update();
    check(fw::power::standbyDeadline() == now + 8000 && fw::power::activityPending(),
          "GNSS tracker did not replace deadline and request wake");
    config.trk_en = false;
    config.igate_gps = true;
    config.igate_interval = 9;
    update();
    check(fw::power::standbyDeadline() == now + 10000, "GNSS igate deadline changed");
    config.igate_en = false;
    config.digi_en = config.digi_gps = true;
    config.digi_interval = 12;
    update();
    check(fw::power::standbyDeadline() == now + 13000, "GNSS digi deadline changed");
    config.pwr_mode = MODE_A;
    const unsigned beforeModeA = gpsCopies;
    updatePowerActivity();
    check(gpsCopies == beforeModeA && fw::power::standbyDeadline() == now + 13000,
          "Mode A applied GNSS standby policy");
    advance(1001);
    checkWake(MODE_A);
    expectStayAwake();
}

void restoreActivity(bool modeB)
{
    config.pwr_stanby_delay = 60;
    begin(modeB ? MODE_B : MODE_A);
    if (modeB)
    {
        onLightReturn = [] {
            receiveRadio();
            check(!fw::power::activityPending(), "Light sleep activity latched A wake");
            radioHalBusy = true;
        };
    }
    else
    {
        servicePower();
        receiveRadio();
        radioHalBusy = true;
    }
    advance(3000);
    check(fw::power::isPowerSaving() && !fw::power::activityPending(),
          "Restoring lifecycle accepted stale wake");
    receiveRadio();
    check(!fw::power::activityPending(), "Restore accepted wake latch");
    radioHalBusy = false;
    failSensor = modeB;
    advance(1000);
    if (modeB)
    {
        CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 1);
        check(!fw::power::isPowerSaving(), "Starting published parked state");
        receiveRadio();
        check(!fw::power::activityPending(), "Starting accepted wake latch");
        failSensor = false;
        advance(1000);
    }
    checkWake(modeB ? MODE_B : MODE_A);
    expectStayAwake();
}

bool wakeCase(const std::string &name)
{
    if (name == "late") lateWake(false, false);
    else if (name == "late_forced") lateWake(true, false);
    else if (name == "serialized") lateWake(false, true);
    else if (name == "serialized_forced") lateWake(true, true);
    else if (name == "awake_radio") awakeActivity(false);
    else if (name == "awake_button") awakeActivity(true);
    else if (name == "normal_tx") radioOrButtonWake(false);
    else if (name == "button_tx") radioOrButtonWake(true);
    else if (name == "before_commit") admissionBoundary(false);
    else if (name == "after_commit") admissionBoundary(true);
    else if (name == "empty_poll") noRadioActivity();
    else if (name == "charging_awake") chargingActivity(false);
    else if (name == "charging_parked") chargingActivity(true);
    else if (name == "retry_radio") retryAfterActivity("pause", "radio");
    else if (name == "retry_button") retryAfterActivity("pause", "button");
    else if (name == "retry_idle") retryAfterActivity("pause", "idle");
    else if (name == "retry_charge") retryAfterActivity("pause", "charging");
    else if (name == "retry_network") retryAfterActivity("network", "radio");
    else if (name == "retry_socket") retryAfterActivity("socket", "plain");
    else if (name == "retry_manual") retryAfterActivity("manual", "button");
    else if (name == "pause_radio") activityDuringPause(MODE_B, "radio");
    else if (name == "pause_button") activityDuringPause(MODE_B, "button");
    else if (name == "pause_plain") activityDuringPause(MODE_B, "plain");
    else if (name == "pause_tick") activityDuringPause(MODE_B, "tick");
    else if (name == "network_tick") activityDuringPause(MODE_B, "network_tick");
    else if (name == "pause_charge") activityDuringPause(MODE_B, "charging");
    else if (name == "network_claim") activityDuringPause(MODE_B, "network_claim");
    else if (name == "socket_rollback") activityDuringFailedSocket();
    else if (name == "c_radio") activityDuringPause(MODE_C, "radio");
    else if (name == "c_plain") activityDuringPause(MODE_C, "plain");
    else if (name == "c_mode") activityDuringPause(MODE_C, "config");
    else if (name == "c_off") activityDuringPause(MODE_C, "off");
    else if (name == "c_read") activityDuringPause(MODE_C, "read");
    else if (name == "c_tx") activityDuringPause(MODE_C, "tx");
    else if (name == "c_activate") activityDuringPause(MODE_C, "activate");
    else if (name == "c_tick") activityDuringPause(MODE_C, "tick");
    else if (name == "cross_task") crossTaskDeadline();
    else if (name == "cached") cachedStandby();
    else if (name == "raise_a") publishedStandbyTransition(MODE_A, true);
    else if (name == "raise_b") publishedStandbyTransition(MODE_B, true);
    else if (name == "raise_c") publishedStandbyTransition(MODE_C, true);
    else if (name == "lower_a") publishedStandbyTransition(MODE_A, false);
    else if (name == "lower_b") publishedStandbyTransition(MODE_B, false);
    else if (name == "lower_c") publishedStandbyTransition(MODE_C, false);
    else if (name == "gnss") gnssActivity();
    else if (name == "live_restore_a") liveStandbyRestore(false);
    else if (name == "live_restore_b") liveStandbyRestore(true);
    else if (name == "live_charge_a") liveStandbyCharging(MODE_A);
    else if (name == "live_charge_b") liveStandbyCharging(MODE_B);
    else if (name == "restore_a") restoreActivity(false);
    else if (name == "restore_b") restoreActivity(true);
    else return false;
    return true;
}
