#include "radio_commands.h"

#include "core/features.h"
#include "radio/setup.h"
#include "setting_commands.h"
#include <radio_status.h>

namespace fw::at {

std::optional<String> radioCommand(const Request &request)
{
    if (request.form != Form::Query)
        return std::nullopt;
    uint8_t channel;
    if (request.name == "RF_STATUS")
        channel = 1;
    else if (fw::feature::rf2 && request.name == "RF1_STATUS")
        channel = 2;
    else
        return std::nullopt;

    // The state last: a setup that ends in between shows as changing once more.
    const char *const unfit = radio::unfitSetting(channel);
    const bool held = radio::setupHeld(channel), pending = radio::setupPending(channel);
    const radio::RadioStatus now = APRS_radioStatus(channel);
    const char *const prefix = channel == 1 ? "RF_" : "RF1_";
    if (held && unfit)
        return String("waiting for ") + prefix + radioSettingName(unfit);
    if (pending || (now.state == radio::LinkState::Off && now.code)) // Off with a code: it starts anew after a failure.
        return "changing";
    if (now.state == radio::LinkState::Failed)
        return "failed, code " + String(int(now.code));
    if (now.state == radio::LinkState::Off)
        return "off";
    String answer = now.receiveOnly ? "in use, only receiving, code " + String(int(now.code)) : String("in use");
    if (unfit)
        answer += String(", but ") + prefix + radioSettingName(unfit) + " does not fit";
    return answer;
}

} // namespace fw::at
