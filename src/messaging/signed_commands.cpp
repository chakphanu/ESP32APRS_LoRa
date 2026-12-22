#include "signed_commands.h"

#include <cstdio>
#include <cstring>

namespace fw::signed_at {
namespace {
// Copy the next command and move past it. False at the end.
bool nextCommand(const char *&text, char (&out)[commandChars + 1])
{
    if (!text)
        return false;
    const size_t size = strcspn(text, "^");
    static_assert(separator == '^');
    if (size >= sizeof(out))
    {
        text = nullptr;
        return false;
    }
    memcpy(out, text, size);
    out[size] = 0;
    text = text[size] ? text + size + 1 : nullptr;
    return true;
}

// Settings that a signed command may change. Everything else is refused, so a
// new command stays out until somebody adds it here. The reasons are in
// doc/firmware-signed-at.md. tools/signed_at.py has the same list.
// signedOnly: not without a signature, because a stranger must neither lock the owner
// out of the web pages nor hide the warning on the display.
constexpr struct Group
{
    const char *prefix, *names;
    Rule rule;
    bool signedOnly = false;
} groups[] = {
    {"IGATE_", "ALT BCN COMMENT FILTER GPS INTERVAL LAT LOC2INET LOC2RF LON OBJECT PATH PHG STATUS STS_INTERVAL SYMBOL "
               "TIMESTAMP TLM_AVG TLM_INTERVAL TLM_OFFSET TLM_PRECISION TLM_SENSOR", Rule::Run},
    {"DIGI_", "ALT AUTO BCN COMMENT DELAY EN GPS INTERVAL LAT LOC2INET LOC2RF LON PATH PHG STATUS STS_INTERVAL SYMBOL "
              "TIMESTAMP TLM_AVG TLM_INTERVAL TLM_OFFSET TLM_PRECISION TLM_SENSOR", Rule::Run},
    {"TRK_", "ALT ALTITUDE COMMENT COMPRESS DX EN GPS HSPEED INTERVAL ITEM LAT LOC2INET LOC2RF LOG LON LSPEED MAXINTERVAL "
             "MICE_TYPE MINANGLE MININTERVAL PATH RSSI SAT SLOWINTERVAL SMARTBEACON STATUS STS_INTERVAL SYMBOL SYMMOVE "
             "SYMSTOP TIMESTAMP TLM_AVG TLM_INTERVAL TLM_OFFSET TLM_PRECISION TLM_SENSOR", Rule::Run},
    {"WX_", "2INET 2RF ALT COMMENT EN FLAGE GPS INTERVAL LAT LON OBJECT PATH SENSOR_AVG SENSOR_CH SENSOR_ENABLE TIMESTAMP "
            "TLM_INTERVAL", Rule::Run},
    {"TLM0_", "2INET 2RF COMMENT DATA_INTERVAL EN INFO_INTERVAL PATH", Rule::Run},
    {"", "RF2INET INET2RF RF2INETFILTER INET2RFFILTER DIGIFILTER DISPFILTER DISP_FLIP DISPINET DISPRF H_UP RX_DISPLAY TX_DISPLAY "
         "TITLE TIMEZONE", Rule::Run},
    {"", "CONTRAST DIM DISP_BRIGHTNESS OLED_TIMEOUT", Rule::Run, true},
    // These can cut the connection to the device.
    {"RF_", "EN MODE FREQ FREQ_OFFSET BW BR SF CR SYNC POWER PREAMABLE LNA AX25 SHAPING ENCODING RX_BOOST CAD", Rule::Trial},
    {"RF1_", "EN MODE FREQ FREQ_OFFSET BW BR SF CR SYNC POWER PREAMABLE LNA AX25 SHAPING ENCODING RX_BOOST CAD", Rule::Trial},
    {"", "IGATE_EN TX_TIMESLOT", Rule::Trial},
    {"WIFI", "_MODE _POWER 0EN 1EN 2EN 3EN 4EN", Rule::Trial, true},
};

constexpr char plainState[] = "TIME"; // What plain commands may read besides these settings.

bool listed(const char *names, const char *name, size_t size)
{
    for (;;)
    {
        const size_t length = strcspn(names, " ");
        if (length == size && !memcmp(names, name, size))
            return true;
        if (!names[length])
            return false;
        names += length + 1;
    }
}

// The group of a setting, or nullptr if such a command may not change it.
const Group *groupOf(const char *name, size_t size, Source source)
{
    for (const Group &group : groups)
    {
        const size_t prefix = strlen(group.prefix);
        if (size > prefix && !memcmp(name, group.prefix, prefix) && listed(group.names, name + prefix, size - prefix))
            return source == Source::Signed || !group.signedOnly ? &group : nullptr;
    }
    return nullptr;
}

constexpr char trialStart[] = "AT+TRIAL=";
constexpr size_t trialStartChars = sizeof(trialStart) - 1;

// The commands without the start of a trial. Plain ones have none.
const char *withoutStart(const char *commands, Source source)
{
    return source == Source::Signed && trialHash(commands) ? commands + trialStartChars + trialHashChars + 1 : commands;
}

bool isRestart(const char *command)
{
    return !strcmp(command, "AT+RESET") || !strcmp(command, "AT+RESTART");
}

bool isSave(const char *command) { return !strcmp(command, "AT+SAVECONFIG"); }
bool isSetting(const char *command) { return strchr(command, '='); }

// A setting with a line end or an escape sequence would get into logs, files and frames.
bool hasControls(const char *text)
{
    for (; *text; ++text)
        if (static_cast<unsigned char>(*text) < ' ' || *text == 0x7f)
            return true;
    return false;
}

bool any(const char *commands, bool (*matches)(const char *))
{
    char command[commandChars + 1];
    while (nextCommand(commands, command))
        if (matches(command))
            return true;
    return false;
}

// Add as much of the text as fits, without characters APRS messages reserve.
void append(char (&reply)[replyChars + 1], const char *text)
{
    size_t size = strlen(reply);
    for (; *text && size < replyChars; ++text)
    {
        const char c = *text;
        reply[size++] = c < ' ' || c > '~' || c == '{' || c == '|' || c == '~' ? '.' : c;
    }
    reply[size] = 0;
}
} // namespace

Rule ruleOf(const char *command, Source source)
{
    if (!strcmp(command, "AT") || isSave(command) || isRestart(command))
        return Rule::Run;
    if (strncmp(command, "AT+", 3))
        return Rule::Refused;
    const char *const name = command + 3;
    const size_t size = strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
    const Group *const group = groupOf(name, size, source);
    if (size && name[size] == '?' && !name[size + 1]) // Passwords and keys answer "***".
        return source == Source::Signed || group || listed(plainState, name, size) ? Rule::Run : Rule::Refused;
    return group && name[size] == '=' ? group->rule : Rule::Refused;
}

const char *trialHash(const char *commands)
{
    if (strncmp(commands, trialStart, trialStartChars))
        return nullptr;
    commands += trialStartChars;
    return strspn(commands, base32Digits) == trialHashChars && commands[trialHashChars] == separator ? commands : nullptr;
}

Plan planOf(const char *commands, Source source)
{
    if (hasControls(commands))
        return Plan::Refused;
    char command[commandChars + 1];
    bool trial = false, restart = false, save = false, any = false;
    for (const char *rest = withoutStart(commands, source); nextCommand(rest, command); any = true)
    {
        const Rule rule = ruleOf(command, source);
        // What fails after a save could not be undone.
        if (rule == Rule::Refused || restart || (save && !isRestart(command)))
            return Plan::Refused;
        restart = isRestart(command);
        save = save || isSave(command);
        trial = trial || rule == Rule::Trial;
    }
    if (!any || (trial && (save || restart)) || (source == Source::Signed && trial != (trialHash(commands) != nullptr)))
        return Plan::Refused;
    return trial ? Plan::Trial : Plan::Run;
}

bool savesSettings(const char *commands) { return any(commands, isSave); }
bool restartsDevice(const char *commands) { return any(commands, isRestart); }
bool changesSettings(const char *commands) { return any(commands, isSetting); }

Outcome runCommands(uint32_t index, const char *commands, Executor &executor, Source source)
{
    const Plan plan = planOf(commands, source);
    commands = withoutStart(commands, source);
    char command[commandChars + 1], answer[replyChars + 1];
    unsigned count = 0, done = 0;
    bool asked = false;
    for (const char *rest = commands; nextCommand(rest, command);)
        ++count;

    Outcome outcome{};
    char number[4], replies[replyChars + 1] = "";
    writeIndex(index, number);
    if (plan == Plan::Run || plan == Plan::Trial)
    {
        for (const char *rest = commands; nextCommand(rest, command); ++done)
        {
            answer[0] = 0;
            if (!asked && (isSave(command) || isRestart(command)))
            {
                asked = true;
                outcome.refused = !executor.accept(answer, sizeof(answer));
                if (outcome.refused)
                    break;
            }
            outcome.restart = isRestart(command);
            if (outcome.restart)
                strcpy(answer, "RESTART");
            else
                executor.run(command, answer, sizeof(answer));
            outcome.wrote = outcome.wrote || isSave(command);
            const bool wrong = !strcmp(answer, "ERR"), failed = wrong || !strncmp(answer, "Failed", 6);
            // Half of a change is worse than none.
            if (failed && changesSettings(commands))
            {
                outcome.refused = true;
                if (wrong)
                    snprintf(answer, sizeof(answer), "ERR: %.60s", command);
                break;
            }
            append(replies, done ? "^" : " ");
            append(replies, answer);
            if (failed)
                break;
        }
        // Also after a command that failed: those before it have changed something.
        if (!asked && !outcome.refused)
            outcome.refused = !executor.accept(answer, sizeof(answer));
        outcome.complete = done == count && !outcome.refused;
    }
    else
        append(replies, " NOT ALLOWED");
    if (source == Source::Signed)
        snprintf(outcome.reply, sizeof(outcome.reply), "#%s ", number);
    if (outcome.refused)
    {
        append(outcome.reply, "NOT DONE, ");
        append(outcome.reply, answer);
        return outcome;
    }
    snprintf(answer, sizeof(answer), "%u/%u", done, count);
    append(outcome.reply, answer);
    append(outcome.reply, replies);
    return outcome;
}
} // namespace fw::signed_at
