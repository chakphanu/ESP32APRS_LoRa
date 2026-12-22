// The settings of the tracker.
import { text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { telemetryItems, txChannel } from "./station.js";

export default function tracker(page) {
  const at = (...keys) => keys.map((key) => "tracker_position." + key);
  const main = sheet(text.trackerTitle, [
    "tracker.enable", "tracker.callsign", "tracker.ssid", "tracker.object", "tracker.path", "tracker.comment", "tracker.status",
    "tracker.status_interval", ...at("smart"), "tracker.compress", "tracker.mice_type", "tracker.timestamp", txChannel("tracker"),
    { label: text.option, cells: ["tracker.send_altitude", "tracker.ask_rssi", "tracker.ask_snr", "tracker.ask_freq_error"], help: help.optionHelp },
    { title: text.positionPart, items: at("interval", "use_gnss", "symbol", "latitude", "longitude", "altitude") },
    { title: text.smartPart, items: at("symbol_moving", "symbol_standing", "fast_speed", "slow_speed", "standing_interval", "moving_interval", "turn_interval", "turn_angle") },
    telemetryItems("tracker", "tracker_channel", () => main),
  ]);
  main.add("tracker");
  main.add("tracker_position");
  page.append(main.node);
}
