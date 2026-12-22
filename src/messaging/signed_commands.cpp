#include "signed_commands.h"

#include "signed_batch.h"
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

bool isRestart(const char *command)
{
    return !strcmp(command, "AT+RESET") || !strcmp(command, "AT+RESTART");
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

bool allowed(const char *command)
{
    // Every setting that handleATCommand() answers with "***" when asked.
    static constexpr const char *secrets[] = {
        "WIFI0PASS=", "WIFI1PASS=", "WIFI2PASS=", "WIFI3PASS=", "WIFI4PASS=", "WIFI_AP_PASS=",
        "BT_PIN=", "HTTP_PASSWORD=", "WG_PRIVATE_KEY=", "PPP_PIN=", "MQTT_PASS="};
    if (strncmp(command, "AT", 2))
        return false;
    if (strncmp(command, "AT+", 3))
        return !command[2];
    for (const char *name : secrets)
        if (!strncmp(command + 3, name, strlen(name)))
            return false;
    return true;
}

Outcome runCommands(uint32_t index, const char *commands, Executor &executor)
{
    char command[commandChars + 1], answer[replyChars + 1];
    unsigned count = 0, done = 0;
    bool valid = true, restart = false;
    for (const char *rest = commands; nextCommand(rest, command); ++count)
    {
        valid = valid && allowed(command) && !restart; // Nothing can follow a restart.
        restart = isRestart(command);
    }

    Outcome outcome{};
    char number[4], replies[replyChars + 1] = "";
    writeIndex(index, number);
    if (valid)
    {
        for (const char *rest = commands; nextCommand(rest, command); ++done)
        {
            answer[0] = 0;
            outcome.restart = isRestart(command);
            if (outcome.restart)
                strcpy(answer, "RESTART");
            else
                executor.run(command, answer, sizeof(answer));
            append(replies, done ? "^" : " ");
            append(replies, answer);
            if (!strcmp(answer, "ERR"))
                break;
        }
    }
    else
        append(replies, " NOT ALLOWED");
    snprintf(outcome.reply, sizeof(outcome.reply), "#%s %u/%u", number, done, count);
    append(outcome.reply, replies);
    return outcome;
}
} // namespace fw::signed_at
