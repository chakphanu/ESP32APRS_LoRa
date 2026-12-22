#pragma once

#include "problem.h"
#include <cstddef>
#include <cstdint>

class AsyncWebServer;
class AsyncWebServerRequest;

// Work that takes longer than an answer may take, such as a question to a server on the
// Internet. All handlers run in the one task of the web server, and its watchdog restarts
// the device after 5 s. So the work gets a task of its own, one at a time, and the page
// asks GET /api/v1/device/job until it has ended:
//
//   {"job":3,"running":true}
//   {"job":3,"running":false,"result":{...}} or {"job":3,"running":false,"failed":"...","code":"..."}
namespace fw::web {

struct Job
{
    // Runs in the task. Gives the problem when it failed. It may write a JSON object into
    // result, or leave it empty.
    Problem (*run)(void *argument, char *result, size_t capacity);
    void *argument = nullptr;
    // After this time in milliseconds the page hears that the work has failed, even if it
    // still hangs. 0 for no limit.
    uint32_t limit = 0;
};

// Answers the request with the number of the job, or with the reason why it cannot start.
// False if it does not start: run() is not called then.
bool startJob(AsyncWebServerRequest *request, const Job &job);

void registerJobs(AsyncWebServer &server);

} // namespace fw::web
