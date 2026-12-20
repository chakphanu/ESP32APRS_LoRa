#include "at_parser.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>

using fw::at::Form;
using fw::at::parse;

static void check(const char *line, Form form, const char *name, const char *value = nullptr)
{
    const auto result = parse(line);
    assert(result.form == form);
    assert(result.name == name);
    if (value)
    {
        assert(result.value == std::strchr(line, '=') + 1);
        assert(std::strcmp(result.value, value) == 0);
    }
    else
        assert(result.value == nullptr);
}

int main()
{
    check("AT+RF_BW?", Form::Query, "RF_BW");
    check("AT+RF_EN?", Form::Query, "RF_EN");
    check("AT+RF_FREQ?", Form::Query, "RF_FREQ");
    check("AT+RF_FREQ_OFFSET?", Form::Query, "RF_FREQ_OFFSET");
    check("AT+RF_EN=0", Form::Set, "RF_EN", "0");
    check("AT+RF_FREQ=", Form::Set, "RF_FREQ", "");
    check("AT+RF_FREQ_OFFSET=-125", Form::Set, "RF_FREQ_OFFSET", "-125");
    check("AT+RF1_FREQ?", Form::Query, "RF1_FREQ");
    check("AT+SAVECONFIG", Form::Execute, "SAVECONFIG");
    check("AT+WIFI0SSID=\"a b=?\"", Form::Set, "WIFI0SSID", "\"a b=?\"");
    check("AT", Form::Invalid, "");
    check("AT+", Form::Invalid, "");
    check("AT+?", Form::Invalid, "");
    check("AT+RF_FREQ?extra", Form::Invalid, "");
    check("AT+RF_FREQ?=433", Form::Invalid, "");
    check("AT+rf_freq?", Form::Query, "rf_freq");
    const auto run = [](const char *line, const char *name, const char *value) {
        for (int i = 0; i < 10000; ++i)
            check(line, Form::Set, name, value);
    };
    std::thread a(run, "AT+RF_FREQ=433.775", "RF_FREQ", "433.775");
    std::thread b(run, "AT+RF_BW=125", "RF_BW", "125");
    a.join();
    b.join();
    std::puts("AT syntax and independent callers passed");
}
