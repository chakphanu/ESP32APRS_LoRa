#pragma once
namespace fw::bus { inline int *consoleStream() { static int out; return &out; } }
