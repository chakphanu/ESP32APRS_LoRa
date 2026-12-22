// The weather that the station reports, and its settings.
import { h, card, get, later, poll } from "./core.js";
import { text, labels, weatherUnits } from "./text.js";
import { settingsForm } from "./form.js";

const average = 1000; // 3 is the newest value of sensor 3 and 1003 its average

export default function weather(page) {
  const values = h("dl"), hint = h("p", { className: "dim" });
  const sources = later(text.sources, () => {
    const place = h("div", null, h("p", { className: "dim" }, text.sourcesHelp));
    // The names of the sensors make the choice readable. The form works without them.
    get("sensors").catch(() => ({ sensors: [] })).then(({ sensors }) => {
      const nameOf = (value) => {
        const sensor = value % average;
        return value ? [sensor, sensors[sensor - 1]?.name, value > average && "(" + text.average + ")"].filter(Boolean).join(" ") : text.off;
      };
      place.append(settingsForm("weather_sources", null, { nameOf }).node);
    });
    return place;
  });
  page.append(card(text.weatherNow, values, hint, h("p", { className: "dim" }, text.weatherHelp)),
    later(text.station, () => settingsForm("weather", null).node), sources);

  poll(page, "weather", 5, ({ enabled, old, ...fields }) => {
    const keys = Object.keys(fields);
    values.replaceChildren(...keys.flatMap((key) => [h("dt", null, labels[key]),
      h("dd", { className: old.includes(key) ? "old" : "" }, fields[key] === null ? text.unknown
        : Number(fields[key].toFixed(2)) + " " + weatherUnits[key] + (old.includes(key) ? ", " + text.old : ""))]));
    hint.textContent = keys.length ? (enabled ? "" : text.weatherOff) : text.noFields;
  });
}
