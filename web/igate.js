// The settings of the IGate.
import { h, card, pill, poll } from "./core.js";
import { text, linkStates } from "./text.js";
import { settingsForm } from "./form.js";
import { beaconCard, channelsCard, filterCard } from "./station.js";

export default function igate(page) {
  const state = h("span"), reason = h("span");
  poll(page, "state", 5, (now) => {
    pill(state, now.aprs_is || now.aprs_is_rx, now.aprs_is ? text.connected : now.aprs_is_rx ? text.rxOnly : now.igate ? text.notConnected : text.off);
    reason.textContent = linkStates[now.aprs_is_state] || "";
  });
  page.append(card("APRS-IS", h("p", null, state, " ", reason)), settingsForm("igate", text.igate).node, settingsForm("server", text.aprsServer).node, beaconCard("igate_beacon"),
    filterCard("rf_to_inet", text.toInet, text.filterHelp), filterCard("inet_to_rf", text.toRf, text.filterHelp), channelsCard("igate_channel"));
}
