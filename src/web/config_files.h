#pragma once

#include <Arduino.h>

class AsyncWebServerRequest;

namespace fw::web {

enum class FileResult { Ok, Busy, OnTrial, Failed };

FileResult removeStorageFile(const String &name);
// Before a format: takes the place of the uploads and the saves of the settings.
// endFormat() gives it back, from any task. All others are for the task of the web server.
FileResult beginFormat();
void endFormat();
bool storageFormats();
// The words and the HTTP status of a result other than Ok.
const char *reasonOf(FileResult result);
int statusOf(FileResult result);
void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final);
void finishUpload(AsyncWebServerRequest *request);

} // namespace fw::web
