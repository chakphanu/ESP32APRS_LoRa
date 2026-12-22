// The telemetry of the device itself.
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { rowsCard } from "./station.js";

// The usual words by the number of the counter. The voltage is sent ten times as
// high and the signal without its sign.
const packets = (name) => ({ name, unit: "Pkts", factor_b: 1 }), signal = (name) => ({ name, unit: "dBm", factor_b: -1 });
const usual = [null, packets("AllCount"), packets("RF->INET"), packets("INET->RF"), packets("Repeater"), packets("AllDrop"),
  { name: "Free RAM", unit: "KB", factor_b: 1 }, { name: "Battery", unit: "V", factor_b: 0.1 },
  { name: "CPU temp", unit: "C", factor_b: 1 }, signal("WiFi RSSI"), signal("GSM RSSI")];

export default function telemetry(page) {
  const onEdit = (key, now) => (key === "counter" ? usual[now] : null);
  page.append(settingsForm("telemetry", text.tlm).node,
    rowsCard(text.numbers, text.numbersHelp, 5, (row) => settingsForm("telemetry_number/" + row, null, { onEdit }).node),
    rowsCard(text.bits, text.bitsHelp, 8, (row) => settingsForm("telemetry_bit/" + row, null).node));
}
