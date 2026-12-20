// taskNetwork owns the handshake and input. Web changes only request a
// reset. Serialize complete output lines with disconnect and reconnect.
class AprsIsLink
{
    using Event = AprsIsSession::Event;
    WiFiClient socket;
    AprsIsSession session;
    std::atomic<Event> active{Event::None};
    std::atomic<bool> stopRequested{false};
    uint16_t port = 0;
    char host[sizeof(config.igate_host)] = {};
    char filter[sizeof(config.igate_filter)] = {};
    StaticSemaphore_t storage;
    const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);

    void close()
    {
        active = Event::None;
        socket.stop();
        session.failed(millis());
    }

    Event service()
    {
        if (stopRequested || !config.igate_en)
        {
            active = Event::None;
            stopRequested = false;
            if (!session.offline())
                close();
            return Event::None;
        }

        char call[10] = {};
        const bool valid = formatIgateCall(call, config.igate_mycall, config.igate_ssid);
        if (session.offline())
        {
            if (session.canConnect(millis()))
            {
                port = config.aprs_port;
                memcpy(host, config.igate_host, sizeof(host));
                memcpy(filter, config.igate_filter, sizeof(filter));
                if (!valid || !memchr(host, 0, sizeof(host)) || !memchr(filter, 0, sizeof(filter)) ||
                    !socket.connect(host, port, 3000))
                {
                    close();
                    return Event::None;
                }
                socket.setNoDelay(true);
                session.connected(millis(), call);
            }
            return Event::None;
        }
        // AT commands can also change login settings without a web reset.
        if (!valid || !session.matches(call) || port != config.aprs_port ||
            strncmp(host, config.igate_host, sizeof(host)) ||
            strncmp(filter, config.igate_filter, sizeof(filter)) ||
            !socket.connected() || session.timedOut(millis()))
        {
            close();
            return Event::None;
        }

        const uint32_t now = millis();
        // At most one wire line per tick. Never block waiting for a newline.
        int available = socket.available();
        for (int i = 0; i < available && i < 512; ++i)
        {
            const int c = socket.read();
            if (c < 0)
                break;
            const Event event = session.feed((char)c, now);
            if (event == Event::None)
                continue;
            if (event == Event::Login)
            {
                char login[128];
                const size_t length = session.login(login, aprsParse.passCode(config.igate_mycall),
                                                    VERSION VERSION_BUILD, filter);
                if (stopRequested || !length || socket.write((const uint8_t *)login, length) != length)
                    close();
            }
            else if (event == Event::Verified || event == Event::ReadOnly)
            {
                active = event;
            }
            return event;
        }
        return Event::None;
    }

public:
    void stop() { stopRequested = true; }

    // Mode B must never delete a task while it owns the client mutex.
    // Defer sleep to the next check if a socket operation is still running.
    bool stopNetworkTask(TaskHandle_t &task)
    {
        stop();
        if (xSemaphoreTake(mutex, 0) != pdTRUE)
            return false;
        if (task)
        {
            vTaskDelete(task);
            task = nullptr;
        }
        close();
        xSemaphoreGive(mutex);
        return true;
    }

    // Existing queue producers use connected() to decide if they can uplink.
    bool connected() const
    {
        return config.igate_en && !stopRequested && active == Event::Verified;
    }

    bool receiving() const
    {
        return config.igate_en && !stopRequested && active != Event::None;
    }

    Event poll(char (&raw)[300])
    {
        if (xSemaphoreTake(mutex, 0) != pdTRUE)
            return Event::None;
        Event event = service();
        if (event == Event::Packet)
        {
            const size_t len = strlen(session.data());
            // Do not feed a clipped line or a suffix into the TNC2 parser.
            if (len < sizeof(raw))
                memcpy(raw, session.data(), len + 1);
            else
                event = Event::None;
        }
        xSemaphoreGive(mutex);
        return event;
    }

    bool writeLine(const char *data, size_t len)
    {
        if (!len || len > 510 || memchr(data, '\r', len) || memchr(data, '\n', len) ||
            !connected() || xSemaphoreTake(mutex, pdMS_TO_TICKS(50)) != pdTRUE)
            return false;
        bool sent = false;
        if (connected() && socket.connected())
        {
            sent = socket.write((const uint8_t *)data, len) == len &&
                   socket.write((const uint8_t *)"\r\n", 2) == 2;
            if (!sent)
                stop();
        }
        xSemaphoreGive(mutex);
        return sent;
    }

    bool writeLine(const char *text) { return writeLine(text, strlen(text)); }
};

static AprsIsLink aprsClient;

bool aprsFeedActive() { return aprsClient.receiving(); }
bool aprsUplinkActive() { return aprsClient.connected(); }
void aprsDisconnect() { aprsClient.stop(); }
bool aprsWriteLine(const char *text) { return aprsClient.writeLine(text); }
