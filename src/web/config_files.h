#pragma once

#include <Arduino.h>

class AsyncWebServerRequest;

namespace fw::web {

enum class FileResult { Ok, Busy, OnTrial, Failed };

FileResult removeStorageFile(const String &name);
FileResult formatStorage();
// Answers 503 for Busy and 409 for OnTrial. False for the other results.
bool answerRefused(AsyncWebServerRequest *request, FileResult result);
void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final);
void finishUpload(AsyncWebServerRequest *request);

} // namespace fw::web
