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
// docs/firmware/signed-at.md. tools/signed_at.py has the same list.
// signedOnly: not without a signature. A stranger must not lock the owner out of the
// web pages or hide the warning on the display, nor switch a transmitter on or fill
// the channel: what sets how often or how strongly this station sends, or puts one
// more of its reports on the air, is here too.
constexpr struct Group
{
    const char *prefix, *names, *signedOnly;
    Rule rule;
} groups[] = {
    {"IGATE_", "ALT BCN COMMENT GPS LAT LOC2INET LON OBJECT PATH PHG STATUS SYMBOL TIMESTAMP",
     "FILTER INTERVAL LOC2RF STS_INTERVAL TLM_INTERVAL", Rule::Run},
    {"DIGI_", "ALT BCN COMMENT DELAY GPS LAT LOC2INET LON PATH PHG STATUS SYMBOL TIMESTAMP",
     "AUTO EN INTERVAL LOC2RF STS_INTERVAL TLM_INTERVAL", Rule::Run},
    {"TRK_", "ALT ALTITUDE COMMENT COMPRESS DX ITEM LAT LOC2INET LOG LON MICE_TYPE PATH RSSI SAT STATUS SYMBOL SYMMOVE SYMSTOP "
             "TIMESTAMP",
     "EN GPS HSPEED INTERVAL LOC2RF LSPEED MAXINTERVAL MINANGLE MININTERVAL SLOWINTERVAL SMARTBEACON STS_INTERVAL TLM_INTERVAL",
     Rule::Run},
    {"WX_", "2INET ALT COMMENT FLAGE GPS LAT LON OBJECT PATH TIMESTAMP", "2RF EN INTERVAL TLM_INTERVAL", Rule::Run},
    {"TLM0_", "2INET COMMENT PATH", "2RF DATA_INTERVAL EN INFO_INTERVAL", Rule::Run},
    {"", "RF2INET RF2INETFILTER DIGIFILTER DISPFILTER DISP_FLIP DISPINET DISPRF H_UP RX_DISPLAY TX_DISPLAY TITLE TIMEZONE",
     "INET2RF INET2RFFILTER CONTRAST DIM DISP_BRIGHTNESS OLED_ENABLE OLED_TIMEOUT", Rule::Run},
    // These can cut the connection to the device.
    {"RF_", "FREQ FREQ_OFFSET BW BR SF CR SYNC PREAMABLE AX25 SHAPING ENCODING RX_BOOST CAD", "EN MODE POWER LNA", Rule::Trial},
    {"RF1_", "FREQ FREQ_OFFSET BW BR SF CR SYNC PREAMABLE AX25 SHAPING ENCODING RX_BOOST CAD", "EN MODE POWER LNA", Rule::Trial},
    {"", "IGATE_EN TX_TIMESLOT", "WIFI_MODE WIFI_POWER WIFI0EN WIFI1EN WIFI2EN WIFI3EN WIFI4EN", Rule::Trial},
};

// What plain commands may read besides the settings that they may change.
constexpr char plainState[] = "TIME DIGI_AUTO DIGI_EN RF_MODE RF1_MODE RF_STATUS RF1_STATUS";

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
        if (size <= prefix || memcmp(name, group.prefix, prefix))
            continue;
        if (listed(group.names, name + prefix, size - prefix) ||
            (source == Source::Signed && listed(group.signedOnly, name + prefix, size - prefix)))
            return &group;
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
