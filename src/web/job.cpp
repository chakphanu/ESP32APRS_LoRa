#include "app/task_stacks.h"
#include "job.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include <Arduino.h>
#include <atomic>

namespace fw::web {
namespace {

// The task of the web server writes all this before the start of a job and reads the
// result after its end. In between it belongs to the job.
Job present;
char result[320];
Problem failure;
unsigned number = 0;
uint32_t startedAt = 0;
std::atomic<bool> running{false};

void runJob(void *)
{
    failure = present.run(present.argument, result, sizeof(result));
    running.store(false, std::memory_order_release);
    vTaskDelete(nullptr);
}

void sendJob(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    const bool runs = running.load(std::memory_order_acquire);
    const bool late = runs && present.limit && millis() - startedAt >= present.limit;
    char text[sizeof(result) + 64];
    JsonObject json(text);
    json.number("job", number);
    json.flag("running", runs && !late);
    if (const Problem problem = late ? Problem{"job_limit", "It took too long"} : runs ? Problem{} : failure)
    {
        json.text("failed", problem.text);
        json.text("code", problem.code);
    }
    size_t length = json.finish();
    if (length && !runs && !failure && *result)
        snprintf(text + length - 1, sizeof(text) - length + 1, ",\"result\":%s}", result);
    if (!length)
        return sendProblem(request, 500, problems::answerTooLong);
    sendJson(request, 200, text);
}

} // namespace

bool startJob(AsyncWebServerRequest *request, const Job &job)
{
    if (running.load(std::memory_order_acquire))
    {
        sendProblem(request, 409, {"job_busy", "The device is still busy with something else. Try again in a minute"});
        return false;
    }
    present = job;
    *result = 0;
    failure = {};
    startedAt = millis();
    running.store(true, std::memory_order_relaxed);
    if (xTaskCreate(runJob, "web_job", webJobStackBytes, nullptr, 5, nullptr) != pdPASS)
    {
        running.store(false, std::memory_order_relaxed);
        sendBusy(request);
        return false;
    }
    char text[32];
    snprintf(text, sizeof(text), "{\"job\":%u}", ++number);
    sendJson(request, 200, text);
    return true;
}

void registerJobs(AsyncWebServer &server)
{
    server.on("/api/v1/device/job", HTTP_GET, sendJob);
}

} // namespace fw::web
