#pragma once

#include <Arduino.h>

class AsyncWebServerRequest;

namespace fw::web {

enum class FileResult { Ok, Busy, Failed };

FileResult removeStorageFile(const String &name);
FileResult formatStorage();
void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final);
void finishUpload(AsyncWebServerRequest *request);

} // namespace fw::web
