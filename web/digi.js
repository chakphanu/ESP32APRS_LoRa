// The settings of the digipeater.
import { text } from "./text.js";
import { sheet } from "./form.js";
import { filterItems, phgPart, positionItems, telemetryItems } from "./station.js";

export default function digi(page) {
  const phg = phgPart("digi_beacon", (wanted) => beacon.fill(wanted));
  const main = sheet(text.digiTitle, [
    "digi.enable", "digi.backup", "digi.callsign", "digi.ssid", "digi_beacon.symbol", "digi_beacon.path", "digi_beacon.comment",
    "digi_beacon.status", "digi_beacon.status_interval", "digi.repeat_delay", "digi_beacon.timestamp",
    positionItems("digi_beacon"), phg.items, filterItems("digi_filter", text.digiFilter), telemetryItems("digi_beacon", "digi_channel", () => main),
  ]);
  main.add("digi");
  const beacon = main.add("digi_beacon", { onDraw: phg.show });
  main.add("digi_filter");
  page.append(main.node);
}
