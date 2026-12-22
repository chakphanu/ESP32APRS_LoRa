// Sensor rows as older firmware has saved them, and what this version makes of them, up to
// the numbers that it shows and sends. The wanted values in old_rows.tsv are worked out by
// hand from what the chip measures and what the old number meant.
#include "config.h"
#include "LITTLEFS.h"
#include "sensor.h"
#include "../../src/sensors/rows.h"
#include "../../src/weather/core.h"
#include "../../src/weather/format.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

fs::LITTLEFSFS LITTLEFS;

namespace {

constexpr const char *file = "/default.cfg";
constexpr unsigned row = 3;
using Case = std::map<std::string, std::string>;

double numberOf(const std::string &text) { return std::stod(text); }

std::vector<Case> readCases()
{
    std::ifstream in("old_rows.tsv");
    std::vector<Case> cases;
    std::vector<std::string> names;
    for (std::string line; std::getline(in, line);)
    {
        std::vector<std::string> cells;
        std::stringstream parts(line);
        for (std::string cell; std::getline(parts, cell, '\t');)
            cells.push_back(cell);
        if (names.empty())
        {
            names = cells;
            continue;
        }
        assert(cells.size() == names.size());
        Case item;
        for (size_t i = 0; i < names.size(); ++i)
            item[names[i]] = cells[i];
        cases.push_back(item);
    }
    assert(cases.size() == 51);
    return cases;
}

// The table is in ASCII.
std::string unitOf(std::string text)
{
    if (text == "ug/m3") return "\302\265g/m\302\263";
    if (text == "degC") return "\302\260C";
    if (text == "(garbled)") return "\340\270\242\340\270\220C";
    const size_t mark = text.find('+');
    return mark == std::string::npos ? text : text.replace(mark, 1, "\302\240");
}

std::vector<unsigned> fieldsOf(const std::string &letters)
{
    static const std::map<std::string, std::vector<unsigned>> fields = {
        {"-", {}}, {"I", {24}}, {"o", {20}}, {"B", {23}}, {"t", {3}}, {"M", {12}}, {"h", {7}}, {"h+M", {7, 12}}, {"I+V", {24, 25}}, {"c, s", {1}}};
    return fields.at(letters);
}

// These boards had another factor for their battery.
bool ofThisBoard(const std::string &id)
{
#if defined(HELTEC_HTIT_TRACKER)
    return id != "B3" && id != "E3" && id != "E4";
#elif defined(BUOY)
    return id != "B1" && id != "B2" && id != "E1" && id != "E2" && id != "E8";
#else
    return id != "B1" && id != "B2" && id != "B3" && (id < "E1" || id > "E4") && id != "E8";
#endif
}

// Written by this version, with the version and the units that the file shall have.
std::string oldFile(const Configuration &settings, const std::string &version, const std::string &unit)
{
    LITTLEFS = {};
    assert(saveConfiguration(file, settings));
    std::string text = LITTLEFS.files.at(file);
    const auto replace = [&](const std::string &old, const std::string &now) {
        const size_t at = text.find(old);
        assert(at != std::string::npos && text.find(old, at + 1) == std::string::npos);
        text.replace(at, old.size(), now);
    };
    const size_t at = text.find("\"sensorUnits\":"), end = text.find(',', at);
    text.replace(at, end - at + 1, version.empty() ? "" : "\"sensorUnits\":" + version + ",");
    replace("\"TheRow\",\"\302\240\"", "\"TheRow\",\"" + unit + "\"");
    for (size_t mark; version.empty() && (mark = text.find("\",\"\302\240\"")) != std::string::npos;)
        text.erase(mark + 3, 2); // No other row is marked either.
    return text;
}

unsigned sent(double value, float factor, float offset, int precision)
{
    return std::lround(std::fmin(8280, std::fmax(0, (value * factor + offset) * std::pow(10, precision))));
}

std::string text(double value, int digits)
{
    char out[40];
    snprintf(out, sizeof(out), "%.*f", digits, value);
    return out;
}

unsigned check(const Case &item)
{
    unsigned bad = 0;
    const std::string id = item.at("#id");
    const auto expect = [&](const char *what, const std::string &now, const std::string &wanted) {
        if (now == wanted)
            return;
        std::cerr << id << ' ' << item.at("what") << ": " << what << " is " << now << " and not " << wanted << '\n';
        ++bad;
    };
    const auto near = [&](const char *what, double now, double wanted) {
        if (std::fabs(now - wanted) > 5e-6 * std::fabs(wanted))
            expect(what, text(now, 12), text(wanted, 12));
    };

    static Configuration before, after;
    before = {};
    SensorInfo &old = before.sensor[row];
    old.enable = id != "E6";
    old.port = numberOf(item.at("port"));
    old.type = numberOf(item.at("type"));
    old.samplerate = id == "S8b" ? 0 : 10;
    old.eqns[0] = numberOf(item.at("a"));
    old.eqns[1] = numberOf(item.at("b"));
    old.eqns[2] = numberOf(item.at("c"));
    strcpy(old.parm, "TheRow");
    const int precision = numberOf(item.at("prec"));
    const std::vector<unsigned> fields = fieldsOf(item.at("field"));
    for (const unsigned field : fields)
    {
        before.wx_sensor_enable[field] = true;
        before.wx_sensor_ch[field] = row + 1;
    }
    for (unsigned i = 0; i < 5; ++i)
        before.trk_tlm_factor[i] = before.digi_tlm_factor[i] = before.igate_tlm_factor[i] = 1;
    before.trk_tlm_sensor[1] = before.digi_tlm_sensor[2] = before.igate_tlm_sensor[4] = row + 1;
    before.trk_tlm_precision[1] = before.digi_tlm_precision[2] = before.igate_tlm_precision[4] = precision;
    before.trk_tlm_sensor[2] = row + 2; // Of another row.
    before.trk_tlm_offset[2] = 7;

    const std::string version = item.at("what").compare(0, 6, "Key 2:") ? "" : "2";
    const std::string stored = oldFile(before, version, unitOf(item.at("unit")));
    LITTLEFS = {};
    LITTLEFS.files[file] = stored;
    const LoadResult loaded = loadConfiguration(file, after);
    assert(loaded && loaded.converted);

    const SensorInfo &now = after.sensor[row];
    expect("the type", std::to_string(now.type), item.at("newtype"));
    near("a", now.eqns[0], numberOf(item.at("na")));
    near("b", now.eqns[1], numberOf(item.at("nb")));
    near("c", now.eqns[2], numberOf(item.at("nc")));
    expect("the unit", now.unit, unitOf(item.at("nunit")));
    expect("the reason", std::to_string(after.sensor_notes[row]), item.at("reason"));
    expect("a reason of another row", std::to_string(after.sensor_notes[row + 1]), "0");

    // What people see and what goes out for the reading of the new driver.
    const double value = fw::sensor::applyEquation(now.eqns, numberOf(item.at("newraw")));
    const int digits = fw::sensor::quantityOf(now.type).digits;
    const std::string shown = item.at("web"), space = shown.substr(0, shown.find(' ') + 1);
    expect("the page", text(value, digits) + " " + now.unit, space + unitOf(shown.substr(space.size())));
    expect("a log", text(value, digits == 3 ? 3 : 2), item.at("log"));
    if (item.at("tlm") != "-")
    {
        const std::string count = item.at("tlm");
        expect("the tracker", std::to_string(sent(value, after.trk_tlm_factor[1], after.trk_tlm_offset[1], after.trk_tlm_precision[1])), count);
        expect("the digipeater", std::to_string(sent(value, after.digi_tlm_factor[2], after.digi_tlm_offset[2], after.digi_tlm_precision[2])), count);
        expect("the IGate", std::to_string(sent(value, after.igate_tlm_factor[4], after.igate_tlm_offset[4], after.igate_tlm_precision[4])), count);
    }
    assert(after.trk_tlm_factor[2] == 1 && after.trk_tlm_offset[2] == 7 && after.trk_tlm_precision[2] == 0);

    fw::sensor::SensorSnapshot input{};
    input.value.rows[row].sample = value;
    input.value.visible = 1u << row;
    fw::wx::Plan plan;
    for (const unsigned field : fields)
        plan.fields[field] = {row + 1, false};
    WeatherData data;
    char report[512];
    fw::wx::project(data, {}, plan, input, fw::wx::Report::Live);
    assert(fw::wx::formatAprs(data, 0, report, sizeof(report)));
    std::stringstream parts(item.at("aprs"));
    if (item.at("aprs") == "left out")
        expect("field I", std::string(report).find('I') == std::string::npos ? "left out" : report, "left out");
    else
        for (std::string part; std::getline(parts, part, ',') && part != "-";)
            if (part.erase(0, part.find_first_not_of(' ')), part.replace(0, part[0] == 's', part[0] == 's' ? "/" : ""); // As in .../007
                std::string(report).find(part) == std::string::npos)
                expect("the weather report", report, part);
    if (item.at("mqtt") != "-")
    {
        fw::wx::project(data, {}, plan, input, fw::wx::Report::JsonSample);
        assert(fw::wx::formatJson(data, 0, 0, report, sizeof(report)));
        if (std::string(report).find(":\"" + item.at("mqtt") + "\"") == std::string::npos)
            expect("MQTT", report, item.at("mqtt"));
    }

    // The same again after the save, from this version, and nothing to convert.
    assert(saveConfiguration(file, after));
    static Configuration again;
    assert(!loadConfiguration(file, again).converted);
    const std::string converted = LITTLEFS.files.at(file);
    assert(saveConfiguration(file, again) && LITTLEFS.files.at(file) == converted);
    return bad;
}

} // namespace

int main()
{
    unsigned count = 0, bad = 0;
    for (const Case &item : readCases())
    {
        const std::string id = item.at("#id");
        if (!ofThisBoard(id))
            continue;
        bad += check(item);
        ++count;
    }
    assert(!bad);
    std::cout << count << " sensor rows of older firmware passed\n";
}
