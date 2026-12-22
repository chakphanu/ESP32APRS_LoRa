#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/files               the space, the RAM log and the files in flash
// GET /api/v1/files?card=1        the files of the SD card, on boards that have one
// POST /api/v1/files              {"delete":"name"} with "card":true for the SD card,
//                                 {"clear_log":true} or {"format":true}
// GET /download?FILE=name         one file, with &card=1 from the SD card
//
// All need a login: the settings file has every password. A refusal has the reason.
void registerFilesApi(AsyncWebServer &server);

} // namespace fw::web
