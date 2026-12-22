#pragma once

#include <Arduino.h>

class AsyncWebServerRequest;

namespace fw::web {

enum class FileResult { Ok, Busy, OnTrial, Failed };

FileResult removeStorageFile(const String &name);
FileResult formatStorage();
// The words and the HTTP status of a result other than Ok.
const char *reasonOf(FileResult result);
int statusOf(FileResult result);
void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final);
void finishUpload(AsyncWebServerRequest *request);

} // namespace fw::web
