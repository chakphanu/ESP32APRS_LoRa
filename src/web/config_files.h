#pragma once

#include "problem.h"
#include <Arduino.h>

class AsyncWebServerRequest;

namespace fw::web {

enum class FileResult { Ok, Busy, OnTrial, Failed };

FileResult removeStorageFile(const String &name);
// Before a format: takes the place of the uploads and the saves of the settings, and the
// claim on the flash, which storage/flash_gate.h tells. Busy while anyone uses the flash.
// endFormat() gives it back, from any task. All others are for the task of the web server.
FileResult beginFormat();
void endFormat();
// The problem and the HTTP status of a result other than Ok.
Problem problemOf(FileResult result);
int statusOf(FileResult result);
void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final);
void finishUpload(AsyncWebServerRequest *request);

} // namespace fw::web
