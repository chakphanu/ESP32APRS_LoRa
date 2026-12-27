# Changes of this project to ESPAsyncWebServer-esphome 3.3.0

The base is commit 43a95a5. Take these over when the library is updated, or check
that the new version has its own fix. The newer places carry the mark `ESP32APRS`.
`sh tests/web_server/run.sh` runs the real sources and fails without them.

- `WebRequest.cpp`: release the multipart buffer when an upload disconnects early.
- `WebRequest.cpp`, `ESPAsyncWebServer.h`: limit the head of a request, answer 431.
- WebSocket keeps a per-frame cursor through short writes and partial ACKs.
  Control frames wait for a data frame already in flight. See tests/web_live.
- HTTP keeps one rendered block until TCP accepts it, releases callback
  storage on the final ACK and closes a stalled response from poll.
  See tests/web_server for retry, partial write and teardown cases.
- `WebResponses.cpp`: no Content-Length with a 304.
- `WebRequest.cpp`: answer an empty first line instead of closing the client in use.
- `AsyncWebSocket.cpp`, `_onData()`: read and unmask only the bytes of the packet.
- `AsyncWebSocket.cpp`, `_runQueue()` and the client destructor release shared buffers
  after removing messages, even on the last ACK or disconnect. See `tests/web_live`.
- `WebRequest.cpp` `send(NULL)`, `AsyncWebSocket.cpp` second close frame, `AsyncWebSocket.h` handshake
  without memory: no close of the client inside the data callback, because `AsyncClient::_recv`
  uses the client afterwards. A close in the ack, poll and timeout callbacks is safe.
- `WebRequest.cpp`, `_parseMultipartPostByte()`: a part that ended at its boundary is not
  continued when something else follows, because its buffer is already free.
- `WebRequest.cpp`, text/plain body: look for the first name only inside the packet.
