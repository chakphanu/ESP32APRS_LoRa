// The settings of the IGate.
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { beaconCard, channelsCard, filterCard } from "./station.js";

export default function igate(page) {
  page.append(settingsForm("igate", text.igate).node, settingsForm("server", text.aprsServer).node, beaconCard("igate_beacon"),
    filterCard("rf_to_inet", text.toInet, text.filterHelp), filterCard("inet_to_rf", text.toRf, text.filterHelp), channelsCard("igate_channel"));
}
