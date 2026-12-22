// The telemetry of the device itself.
import { h, later } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { factors, txChannel } from "./station.js";

// The usual words by the number of the counter. The voltage is sent ten times as
// high and the signal without its sign.
const packets = (name) => ({ name, unit: "Pkts", factor_b: 1 }), signal = (name) => ({ name, unit: "dBm", factor_b: -1 });
const usual = [null, packets("AllCount"), packets("RF->INET"), packets("INET->RF"), packets("Repeater"), packets("AllDrop"),
  { name: "Free RAM", unit: "KB", factor_b: 1 }, { name: "Battery", unit: "V", factor_b: 0.1 },
  { name: "CPU temp", unit: "C", factor_b: 1 }, signal("WiFi RSSI"), signal("GSM RSSI")];

export default function telemetry(page) {
  const onEdit = (key, now) => (key === "counter" ? usual[now] : null);
  // A channel loads when it is opened.
  const channels = (count, name, group, items, options) => Array.from({ length: count }, (_, i) => later(text.channel + " " + name + (i + 1), () => {
    const path = group + "/" + (i + 1);
    const place = h("div", null, items(path).map(main.build));
    place.prepend(main.add(path, options).node);
    return place;
  }));
  const main = sheet(text.tlmTitle, [
    ...["enable", "callsign", "ssid", "path", "comment", "names_interval", "interval"].map((key) => "telemetry." + key), txChannel("telemetry"),
    { title: text.numbers, items: [h("p", { className: "dim" }, help.numbersHelp),
      ...channels(5, "A", "telemetry_number", (path) => [path + ".counter", path + ".name", path + ".unit", factors(path)], { onEdit })] },
    { title: text.bits, items: [h("p", { className: "dim" }, help.bitsHelp),
      ...channels(8, "B", "telemetry_bit", (path) => ["state", "name", "unit", "active_high"].map((key) => path + "." + key))] },
  ]);
  main.add("telemetry");
  page.append(main.node);
}
