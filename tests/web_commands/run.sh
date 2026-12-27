#!/bin/sh
# The API of the signed AT commands, through the real web server library, with
# batches of the real script.
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export PYTHONDONTWRITEBYTECODE=1
python3 ../signed_at/cases.py "$tmp"
library=../../lib/ESPAsyncWebServer-esphome/src
core=../../src/messaging
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DESP32
    -Imock -I../web_server/mock -I$library -isystem $json -I../../include -I../../src -I../../src/web -I$core -I$tmp"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-unused-variable -Wno-maybe-uninitialized \
    test.cpp ../../src/web/api_commands.cpp ../../src/web/json_body.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp ../signed_at/sha256.cpp \
    "$core"/signed_batch.cpp "$core"/signed_commands.cpp "$core"/signed_confirmation.cpp "$core"/lms.cpp "$core"/batch_sender.cpp ../memory_ledger/stub.cpp \
    "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
# Match the signed command API codes. The shared table also has a station detail message.
python3 - <<'PY'
import re
source = open("../../src/web/api_commands.cpp").read()
texts = open("../../web/text.js").read() + open("../../web/help.en.js").read()
def words(*tables):
    return {w for t in tables for w in re.findall(r'"(\w+)"', re.search(r"const " + t + r"\[\] = \{(.*?)\};", source, re.S)[1])}
def table(name):
    return set(re.findall(r'\b(\w+): "', re.search(r"\b" + name + r"(?: =|:) \{(.*?)\n *\}", texts, re.S)[1]))
command_problems = table("problems") - {"packet_gone"}
assert command_problems == words("uploads", "switches", "pastes"), command_problems ^ words("uploads", "switches", "pastes")
assert table("sendStates") == words("states") - {"empty", "loaded"}, table("sendStates") ^ words("states")
assert table("trialStates") == words("phases") - {"idle"}, table("trialStates") ^ words("phases")
PY
