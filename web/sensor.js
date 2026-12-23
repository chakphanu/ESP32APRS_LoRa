// The readings of the sensors, and the settings of each.
import { h, api, card, get, later, poll } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { factors } from "./station.js";

const reading = (value, { digits, unit }, none = text.unknown) => (value === null ? none : value.toFixed(digits) + " " + unit);
// A firmware without the driver of an input says so for its rows, and leaves them as they are.
const missing = ({ supported }) => supported === false;
const now = (sensor) => reading(sensor.value, sensor, missing(sensor) ? help.notInFirmware : sensor.served ? text.unknown : help.notServed) + (sensor.unlikely ? ", " + text.unlikely : "");
const ago = ({ age: s, old }) => (s === null ? text.unknown : (s < 120 ? s + " s" : Math.round(s / 60) + " min") + (old ? ", " + text.old : ""));

// Why the user should look at a sensor after an update. A save of the sensor ends it too.
function noteOf(path) {
  const words = h("p"), error = h("small", { className: "error" });
  const seen = h("button", { type: "button", onclick: async () => {
    try {
      await api("PATCH", path, { values: {} }, (await get(path)).tag);
      node.hidden = true;
    } catch (e) {
      error.textContent = e.message;
    }
  } }, text.noteSeen);
  const node = h("div", { className: "warning", hidden: true }, words, seen, error);
  return { node, show: (note) => {
    node.hidden = !note;
    if (note) words.textContent = help.sensorNotes[note] || help.sensorNotes[4];
  } };
}

export default async function sensors(page) {
  const rows = h("tbody"), none = h("p", { className: "dim", hidden: true }, help.noSensors);
  const table = h("table", { className: "readings" }, h("thead", null, h("tr", null,
    [text.oneSensor, text.now, text.averageColumn, text.age].map((name) => h("th", null, name)))), rows);
  const readings = card(text.sensorsNow, table, none, h("p", { className: "dim" }, help.oldHelp + " " + help.unlikelyHelp));
  page.append(readings);
  const first = await get("sensors"), { types, inputs } = await get("sensor_types");
  const family = (port) => inputs.find(({ ports }) => ports.includes(port));
  const onEdit = (key, now) => {
    if (key === "type" && types[now]?.name) return { name: types[now].name };
    if (key === "input") return { address: family(now)?.address || 0 };
  };
  const mark = (option, key) => (key === "input" && family(option)?.supported === false ? " (" + help.notInFirmware + ")" : "");
  const parts = first.sensors.map((sensor, i) => later("", () => {
    const path = "sensor/" + (i + 1), at = (...keys) => keys.map((key) => path + "." + key);
    // What the equation has to give. The last type has a unit of the user.
    const unit = h("span", { className: "unit" }), equation = factors(path);
    equation.cells.push(unit);
    const onDraw = (value) => {
      const type = value("type"), words = type === types.length - 1 ? value("unit") : types[type]?.unit;
      unit.textContent = words ? "= " + words : "";
    };
    const place = h("div", null, [...at("enable", "type", "name", "unit", "input", "address"),
      { label: text.sampling, cells: at("sample_time", "average_time"), help: help.samplingHelp }, equation].map(main.build));
    place.prepend(main.add(path, { onEdit, onDraw, mark }).node);
    return place;
  }));
  const main = sheet(text.sensorTitle, parts);
  // The sensors in use are open, like all of them on the old page.
  const notes = first.sensors.map((sensor, i) => {
    const note = noteOf("settings/sensor/" + (i + 1));
    parts[i].before(note.node);
    parts[i].open = sensor.enabled || sensor.note > 0;
    return note;
  });
  readings.before(main.node);

  poll(page, "sensors", 5, ({ sensors }) => {
    const title = (sensor, i) => "SENSOR#" + (i + 1) + " " + sensor.name;
    const shown = sensors.map((sensor, i) => sensor.enabled && h("tr", { className: sensor.old ? "old" : "" },
      [title(sensor, i), now(sensor), reading(sensor.average, sensor), ago(sensor)]
        .map((words) => h("td", null, words)))).filter(Boolean);
    rows.replaceChildren(...shown);
    table.hidden = !(none.hidden = shown.length > 0);
    sensors.forEach((sensor, i) => {
      parts[i].firstChild.textContent = title(sensor, i) + (sensor.enabled ? "" : " (" + text.off + ")") +
        (missing(sensor) ? " (" + help.notInFirmware + ")" : "");
      notes[i].show(sensor.note);
    });
  });
}
