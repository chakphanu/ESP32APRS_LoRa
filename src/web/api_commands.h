#pragma once

class AsyncWebServer;

namespace fw::web {

// The signed AT commands, below /api/v1/commands. All of it needs a login, reading
// too. See docs/firmware/signed-at.md.
//
//   GET  commands          this device: its ID, the key, the switch and the trial
//   GET  commands/sending  what happens to the batch that was sent last
//   POST commands/switch   {"on":true}
//   POST commands/key      {"key":"SAT1:..."} as "signed_at.py export" prints it
//   POST commands/send     {"batch":"...","to":"N0CALL-10","pace":10000}: checks
//                          the whole output of "signed_at.py sign" and starts to
//                          send. "to" and "pace" may be missing
//   POST commands/confirm  {"line":"#00A!..."} for the batch that was sent last
//   POST commands/cancel   {}
//
// A POST answers {} when it is done. 422 has a word in "error" that
// commandProblems in web/text.js explains, and after a space the number of the
// wrong line of a batch. 400 not this JSON, 401 no login, 404 no such command,
// 413 body too long, 503 busy.
void registerCommandsApi(AsyncWebServer &server);

} // namespace fw::web
