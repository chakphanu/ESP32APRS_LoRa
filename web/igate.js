// The settings of the IGate.
import { h, pill, poll } from "./core.js";
import { text, linkStates } from "./text.js";
import { sheet } from "./form.js";
import { channelItems, filterItems, phgPart, positionItems } from "./station.js";

export default function igate(page) {
  const state = pill(h("span"), false, "-"), reason = h("span");
  poll(page, "state", 5, (now) => {
    pill(state, now.aprs_is || now.aprs_is_rx, now.aprs_is ? text.connected : now.aprs_is_rx ? text.rxOnly : now.igate ? text.notConnected : text.off);
    reason.textContent = linkStates[now.aprs_is_state] || "";
  });

  const phg = phgPart("igate_beacon", (wanted) => beacon.fill(wanted));
  const main = sheet(text.igateTitle, [
    h("p", { className: "state" }, "APRS-IS", state, reason),
    "igate.enable", "igate.callsign", "igate.ssid", "igate_beacon.symbol", "igate_beacon.object", "igate_beacon.path",
    "server.server", "server.port", "igate.server_filter", "igate_beacon.comment", "igate_beacon.status", "igate_beacon.status_interval",
    "igate.rf_to_inet", "igate.inet_to_rf", "igate_beacon.timestamp", positionItems("igate_beacon"), phg.items,
    { title: text.telemetryPart, items: ["igate_beacon.telemetry_every", h("p", { className: "dim" }, text.channelsHelp), ...channelItems("igate_channel", () => main)] },
  ]);
  main.add("igate");
  main.add("server");
  const beacon = main.add("igate_beacon", { onDraw: phg.show });

  const filter = sheet(text.igateFilter, [h("p", { className: "dim" }, text.filterHelp),
    filterItems("rf_to_inet", text.toInet), filterItems("inet_to_rf", text.toRf)]);
  filter.add("rf_to_inet");
  filter.add("inet_to_rf");
  page.append(main.node, filter.node);
}
