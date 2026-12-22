// The weather that the station reports, and its settings.
import { h, card, poll } from "./core.js";
import { text, labels, weatherUnits } from "./text.js";
import { sheet } from "./form.js";
import { positionItems, sensorNames } from "./station.js";

export default function weather(page) {
  const values = h("dl"), hint = h("p", { className: "dim" });
  const sources = h("fieldset", null, h("legend", null, text.sources), h("p", { className: "dim" }, text.sourcesHelp));
  const main = sheet(text.wxTitle, ["enable", "callsign", "ssid", "object", "path", "comment", "timestamp"].map((key) => "weather." + key)
    .concat(positionItems("weather"), sources));
  main.add("weather");
  sensorNames().then((nameOf) => sources.append(main.add("weather_sources", { nameOf }).node));
  page.append(main.node, card(text.weatherNow, values, hint, h("p", { className: "dim" }, text.weatherHelp)));

  poll(page, "weather", 5, ({ enabled, old, ...fields }) => {
    const keys = Object.keys(fields);
    values.replaceChildren(...keys.flatMap((key) => [h("dt", null, labels[key]),
      h("dd", { className: old.includes(key) ? "old" : "" }, fields[key] === null ? text.unknown
        : Number(fields[key].toFixed(2)) + " " + weatherUnits[key] + (old.includes(key) ? ", " + text.old : ""))]));
    hint.textContent = keys.length ? (enabled ? "" : text.weatherOff) : text.noFields;
  });
}
