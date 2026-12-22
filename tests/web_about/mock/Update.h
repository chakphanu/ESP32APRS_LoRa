#pragma once
#include <WiFi.h>
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
struct UpdateMock
{
    std::string image;
    size_t size = 0;
    bool room = true, good = true;
    bool begin(size_t wanted)
    {
        image.clear();
        size = wanted;
        return room;
    }
    size_t write(const uint8_t *data, size_t count)
    {
        image.append(reinterpret_cast<const char *>(data), count);
        return count;
    }
    size_t writeStream(WiFiClient &client)
    {
        image = client.answer.substr(client.at);
        return image.size();
    }
    bool end(bool) { return good; }
    const char *errorString() { return room ? "Bad file" : "No room"; }
};
inline UpdateMock Update;

// A task runs when the test says so.
constexpr int pdPASS = 1;
inline void (*task)(void *) = nullptr;
inline void *taskParameter = nullptr;
inline bool taskFits = true;
inline int xTaskCreate(void (*run)(void *), const char *, unsigned, void *parameter, int, void *)
{
    if (!taskFits)
        return 0;
    task = run;
    taskParameter = parameter;
    return pdPASS;
}
inline void vTaskDelete(void *) {}
