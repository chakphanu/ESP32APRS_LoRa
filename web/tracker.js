// The settings of the tracker.
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { channelsCard } from "./station.js";

export default function tracker(page) {
  page.append(settingsForm("tracker", text.tracker).node, settingsForm("tracker_position", text.whereWhen).node, channelsCard("tracker_channel"));
}
