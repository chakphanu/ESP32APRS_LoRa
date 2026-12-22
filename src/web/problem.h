#pragma once

namespace fw::web {

// Why something was refused or has failed. An answer carries both parts, such as
// {"error":"Device busy, please retry","code":"busy"}: the text for a person or a script,
// and the code for a page that has the words in another language. Both are fixed texts,
// never one from the client. A new code needs its line in web/help.th.js.
struct Problem
{
    const char *code = nullptr, *text = nullptr;
    constexpr Problem() = default;
    constexpr Problem(const char *code, const char *text) : code(code), text(text) {}
    explicit constexpr operator bool() const { return code; }
};

namespace problems {
inline constexpr auto busy = Problem{"busy", "Device busy, please retry"};
inline constexpr auto notJson = Problem{"not_json", "Send the values as JSON"};
inline constexpr auto answerTooLong = Problem{"answer_too_long", "The answer is too long"};
inline constexpr auto onTrial = Problem{"on_trial", "New settings are on trial. Confirm them, or restart the device to get the old ones back"};
} // namespace problems

} // namespace fw::web
