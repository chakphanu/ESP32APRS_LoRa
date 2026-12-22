#pragma once
#include <string>
#include <vector>
struct Stream
{
    std::vector<std::string> lines;
    void println(const char *line) { lines.push_back(line); }
};
namespace fw::bus {
Stream *consoleStream();
}
