#include "bus/uart.h"
#include <cassert>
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

class AccessPoint : public Printable {
public:
    size_t printTo(Print &out) const override { return out.print("AP details"); }
};
struct {
    AccessPoint AP;
} WiFi;

#include "callers.inc"

int main()
{
    writeDiagnostics();
    assert(Serial.output.empty());
    assert(terminal.output.empty());
    assert(acquisitions == 2);

    ready = true;
    acquisitions = 0;
    writeDiagnostics();
    assert(Serial.output.empty());
    assert(terminal.output == "AP details\r\nFailed to start AP!\r\n");
    assert(acquisitions == 2);

    ready = false;
    terminal.output.clear();
    writeDiagnostics();
    assert(terminal.output.empty());
    assert(Serial.output.empty());
    assert(acquisitions == 4);
    std::cout << "UART diagnostic output checks passed\n";
}
