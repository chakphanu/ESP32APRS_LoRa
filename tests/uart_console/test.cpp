#include "bus/uart.h"
#include <cassert>
#include <ctime>
#include <string>
#include <iostream>

// Model the subset of Print and Stream used by the diagnostic call sites.
class Print;
class Printable {
public:
    virtual size_t printTo(Print &) const = 0;
};
class Print {
public:
    std::string output;
    size_t print(const std::string &value)
    {
        output += value;
        return value.size();
    }
    size_t print(int value, int base = 10)
    {
        assert(base == 10);
        return print(std::to_string(value));
    }
    size_t println(const std::string &value)
    {
        size_t bytes = print(value);
        return bytes + print("\r\n");
    }
    size_t println(const Printable &value)
    {
        size_t bytes = value.printTo(*this);
        return bytes + print("\r\n");
    }
};
class Stream : public Print {};
Stream Serial;
Stream terminal;

static bool ready;
static int acquisitions;
Stream *fw::bus::consoleStream()
{
    ++acquisitions;
    return ready ? &terminal : nullptr;
}

static bool clockReady = true;
static int timeReads;
bool getLocalTime(tm *result, unsigned timeout)
{
    assert(timeout == 100);
    ++timeReads;
    // Even on timeout set a deterministically invalid hour in this mock.
    result->tm_hour = clockReady ? 9 : 0;
    result->tm_min = 5;
    result->tm_sec = 7;
    return clockReady;
}

class AccessPoint : public Printable {
public:
    size_t printTo(Print &out) const override { return out.print("AP details"); }
};
struct {
    AccessPoint AP;
} WiFi;
struct {
    void printError(Print &out) { out.println("Update error"); }
} Update;
const std::string path = "example.txt";

#include "callers.inc"

int main()
{
    printTime();
    writeDiagnostics();
    assert(Serial.output.empty());
    assert(terminal.output.empty());
    assert(timeReads == 1);
    assert(acquisitions == 15);

    ready = true;
    acquisitions = 0;
    printTime();
    assert(terminal.output == "[9:5:7]");
    writeDiagnostics();
    assert(Serial.output.empty());
    assert(terminal.output == "[9:5:7]AP details\r\nFailed to start AP!\r\n"
           "SD File deleted: example.txt\r\nSD Delete failed: example.txt\r\n"
           "Deleting file: example.txt\r\nFile deleted\r\nDelete failed\r\n"
           "Deleting file: example.txt\r\nFile deleted\r\nDelete failed\r\n"
           "Update error\r\nUpdate error\r\nUpdate error\r\nUpdate error\r\n");
    assert(acquisitions == 15);
    assert(timeReads == 2);

    clockReady = false;
    terminal.output.clear();
    printTime();
    assert(terminal.output.empty());
    assert(timeReads == 3);
    assert(acquisitions == 15);

    clockReady = true;
    ready = false;
    printTime();
    writeDiagnostics();
    assert(terminal.output.empty());
    assert(Serial.output.empty());
    assert(timeReads == 4);
    assert(acquisitions == 30);
    std::cout << "UART diagnostic output checks passed\n";
}
