// The weather that the station reports, and its settings.
import { h, card, poll } from "./core.js";
import { text, labels, weatherUnits } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { positionItems, sensorNames } from "./station.js";

export default function weather(page) {
  const values = h("dl"), hint = h("p", { className: "dim" });
  const used = h("div", { className: "pairs" }), unused = h("div", { className: "pairs" });
  const more = h("details", { className: "card" }, h("summary", null, text.showUnused), unused);
  const sources = h("fieldset", null, h("legend", null, text.sources), h("p", { className: "dim" }, help.sourcesHelp), used, more);
  const main = sheet(text.wxTitle, ["enable", "callsign", "ssid", "object", "path", "comment", "timestamp"].map((key) => "weather." + key)
    .concat(positionItems("weather"), sources));
  main.add("weather");
  // Fields with a sensor stand first, both parts in the usual order. Nothing moves
  // while the user makes changes, and a refused field is always to be seen.
  const sort = () => {
    const stored = fields.map((key) => form.stored(key));
    if (stored.every(Boolean)) fields.forEach((key, i) => (stored[i].value || stored[i].issue ? used : unused).append(form.line(key)));
    else if (fields.some((key) => form.refused(key))) more.open = true;
    more.hidden = !unused.children.length;
  };
  const fields = Object.keys(weatherUnits);
  let form;
  sensorNames().then((nameOf) => {
    form = main.add("weather_sources", { nameOf, onDraw: sort });
    sources.append(form.node);
  });
  page.append(main.node, card(text.weatherNow, values, hint, h("p", { className: "dim" }, help.weatherHelp)));

  poll(page, "weather", 5, ({ enabled, old, ...fields }) => {
    const keys = Object.keys(fields);
    values.replaceChildren(...keys.flatMap((key) => [h("dt", null, labels[key]),
      h("dd", { className: old.includes(key) ? "old" : "" }, fields[key] === null ? text.unknown
        : Number(fields[key].toFixed(key === "battery_current" ? 3 : 2)) + " " + weatherUnits[key] + (old.includes(key) ? ", " + text.old : ""))]));
    hint.textContent = keys.length ? (enabled ? "" : help.weatherOff) : help.noFields;
  });
}
