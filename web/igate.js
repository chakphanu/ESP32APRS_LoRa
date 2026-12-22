// The settings of the IGate.
import { facts, h, pill, poll } from "./core.js";
import { labels, text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { filterItems, phgPart, positionItems, telemetryItems } from "./station.js";

export default function igate(page) {
  const state = pill(h("span"), false, "-"), reason = h("span");
  poll(page, "state", 5, (now) => {
    pill(state, now.aprs_is || now.aprs_is_rx, now.aprs_is ? text.connected : now.aprs_is_rx ? text.rxOnly : now.igate ? text.notConnected : text.off);
    reason.textContent = help.linkStates[now.aprs_is_state] || "";
  });

  const downlink = facts(labels.inet_to_rf, [text.sentOnRf, text.notHeard, text.ownCall, text.repeated]);
  downlink.set("--", "--", "--", "--");
  downlink.append(h("p", { className: "dim" }, help.inetToRfHelp));
  poll(page, "statistics", 5, (now) => downlink.set(now.inet2rf, now.inet2rf_not_heard, now.inet2rf_own, now.inet2rf_repeated));

  const phg = phgPart("igate_beacon", (wanted) => beacon.fill(wanted));
  const main = sheet(text.igateTitle, [
    h("p", { className: "state" }, "APRS-IS", state, reason),
    "igate.enable", "igate.callsign", "igate.ssid", "igate_beacon.symbol", "igate_beacon.object", "igate_beacon.path",
    "server.server", "server.port", "igate.server_filter", "igate_beacon.comment", "igate_beacon.status", "igate_beacon.status_interval",
    "igate.rf_to_inet", "igate.inet_to_rf", "igate_beacon.timestamp", positionItems("igate_beacon"), phg.items,
    telemetryItems("igate_beacon", "igate_channel", () => main),
  ]);
  main.add("igate");
  main.add("server");
  const beacon = main.add("igate_beacon", { onDraw: phg.show });

  const filter = sheet(text.igateFilter, [h("p", { className: "dim" }, help.filterHelp),
    filterItems("rf_to_inet", text.toInet), filterItems("inet_to_rf", text.toRf)]);
  filter.add("rf_to_inet");
  filter.add("inet_to_rf");
  page.append(main.node, filter.node, downlink);
}
