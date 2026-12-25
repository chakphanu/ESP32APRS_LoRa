#!/bin/sh
# The memory ledger with two writers and a reader, and the stacks of the other tasks.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for sanitizer in address,undefined thread; do
    "${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize="$sanitizer" -fno-sanitize-recover=all -pthread \
        -DCONFIG_ESP_IPC_TASK_STACK_SIZE=1024 -DCONFIG_ASYNC_TCP_STACK_SIZE=8192 -Imock -I../../include -I../../src/app \
        test.cpp ../../src/app/memory_ledger.cpp ../../src/app/system_stacks.cpp -o "$tmp/test"
    "$tmp/test"
done
# The stub of the other tests has every function.
"${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -I../../include -c stub.cpp -o "$tmp/stub.o"
