// The weather that the station reports, and its settings.
import { h, card, get, poll } from "./core.js";
import { text, labels, weatherUnits } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { positionItems, sensorNames } from "./station.js";

// The unit of a field in the table of the device. The page leaves out what a percentage is of.
const unitOf = (key) => ({ humidity: "%RH", soil_moisture: "%VWC" })[key] ?? weatherUnits[key];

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
  Promise.all([sensorNames(), get("sensor_types").catch(() => ({ types: [] }))]).then(([nameOf, { types }]) => {
    // A new choice is a sensor with the unit of the field. The last type has one of the user.
    const fits = (option, key) => {
      const sensor = nameOf.sensorOf(option);
      return !sensor || !types.length || (sensor.type > 0 && sensor.type < types.length - 1 && types[sensor.type].unit === unitOf(key));
    };
    form = main.add("weather_sources", { onDraw: sort, offers: fits,
      nameOf: (option, key) => nameOf(option) + (fits(option, key) ? "" : ", " + text.otherQuantity) });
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
