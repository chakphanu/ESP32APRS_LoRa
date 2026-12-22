// The settings of the digipeater.
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { beaconCard, channelsCard, filterCard } from "./station.js";

export default function digi(page) {
  page.append(settingsForm("digi", text.digi).node, beaconCard("digi_beacon"),
    filterCard("digi_filter", text.repeated, text.filterHelp), channelsCard("digi_channel"));
}
