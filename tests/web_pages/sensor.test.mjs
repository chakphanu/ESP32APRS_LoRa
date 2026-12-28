// web/sensor.js and web/wx.js: readings that are too old, and the address of an
// I2C device.
import assert from "node:assert/strict";
import { document, byId, type, leave, pick, settle, submit } from "./dom.mjs";

globalThis.location = { hostname: "device" };
const sensor = { enabled: true, name: "<b>", unit: "C", digits: 2, value: 21.5, average: null, age: 9, old: false, unlikely: false, served: true, type: 6, note: 0 };
const answers = {
  sensor_types: { types: [{ name: "", unit: "" }, { name: "Co2", unit: "ppm" }, ...Array(4).fill({ name: "", unit: "" }), { name: "Temperature", unit: "\u00b0C" },
    { name: "Humidity", unit: "%RH" }, { name: "Rain", unit: "mm" }, { name: "Other", unit: "" }],
    // As the device sends them: CCS811 is not in this firmware.
    inputs: [{ ports: [7], kind: "pin", supported: true }, { ports: [10, 11], kind: "i2c", address: 118, supported: true },
      { ports: [16, 17], kind: "i2c", address: 90, supported: false }, { ports: [23], kind: "unit", address: 1, supported: true }] },
  sensors: { bme_address: 118, sensors: [sensor, { ...sensor, age: 900, old: true }, { ...sensor, enabled: false, type: 8 },
    { ...sensor, unit: "A", digits: 3, value: 0.15, type: 9, unlikely: true, note: 6 }, { ...sensor, value: null, age: null, served: false }, { ...sensor, value: null, age: null, type: 0 }, { ...sensor, value: null, age: null, served: true, supported: false }] },
  weather: { enabled: true, temperature: 21.5, humidity: 40, pressure: null, battery_current: 0.0124, old: ["humidity"], energy_rows: [6] },
};
const stored = { type: 6, name: "", unit: "", input: 7, address: 4 };
let seen;
let sources = { wind_dir: 0, temperature: 1002, rain: 0, pressure: 77 };
globalThis.fetch = async (url, { method, body }) => {
  if (url.includes("weather_sources")) {
    const now = { ...sources, ...(body ? JSON.parse(body).values : {}) };
    if (method === "PATCH") sources = now;
    // The device sends all fields; the test names those that it does not use.
    const keys = Object.keys((await import(process.env.WEB + "/text.js")).weatherUnits);
    return new Response(JSON.stringify({ tag: "1", saved: true, fields: keys.map((key) => (
      { key, value: now[key] || 0, options: [[0], [2], [3], [4], [1002]], ...([0, 2, 3, 4, 1002].includes(now[key] || 0) ? {} : { issue: "not_an_option" }) })) }));
  }
  if (method === "PATCH") seen = [url.split("settings/")[1], body];
  const now = { ...stored, ...(body ? JSON.parse(body).values : {}) };
  const number = (key, max, more) => ({ key, value: now[key], ...more, min: 0, max, step: 1 });
  return new Response(JSON.stringify(answers[url.split("/api/v1/")[1]] || { tag: "1", fields: [
    { key: "name", value: now.name, max: 14 }, { key: "unit", value: now.unit, max: 7, active: now.type === 9 },
    number("type", 9, { drives: true }), number("factor_a", 9), number("factor_b", 9), number("factor_c", 9), number("input", 34, { drives: true }),
    number("address", 65535, [10, 11, 12, 13, 16, 17].includes(now.input) ? { hex: true } : {})] }));
};
async function open(name) {
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  await (await import(process.env.WEB + "/" + name + ".js")).default(page);
  await settle();
  return [...page.all()];
}

{
  const all = await open("sensor"), rows = all.filter((n) => n.tagName === "TR").slice(1);
  assert.equal(all.find((n) => n.tagName === "H2").textContent, "Readings", "above the settings");
  assert.deepEqual(rows.map((n) => [n.className, n.children.at(-1).textContent]), [["", "9 s"], ["old", "15 min, old"], ["", "9 s"], ["", "--"], ["", "--"], ["", "--"]]);
  assert.deepEqual(rows.map((n) => n.children[1].textContent), ["21.50 C", "21.50 C", "0.150 A, out of range", "This input has no reading for this sensor.", "--", "not in this firmware"]);
  const titles = all.filter((n) => n.tagName === "SUMMARY").map((n) => n.textContent);
  assert.deepEqual([titles[0], titles[6]], ["SENSOR#1 <b>", "SENSOR#7 <b> (not in this firmware)"]);
  const first = all.find((n) => n.tagName === "DETAILS");
  first.open = true;
  first.dispatchEvent(new Event("toggle"));
  await settle();
  const at = (key) => byId("sensor-1-" + key), unit = () => at("address").parent.children[1].textContent;
  assert.deepEqual([at("address").type, at("address").value, unit()], ["number", "4", ""]);
  pick(at("input"), 10);
  await settle();
  assert.deepEqual([at("address").type, at("address").value, unit()], ["text", "0x76", "= 118"]);
  type(at("address"), "119");
  leave(at("address"));
  await settle();
  assert.deepEqual([at("address").value, unit()], ["0x77", "= 119"]);
  const inputs = at("input").children.map((n) => n.textContent);
  assert.ok(inputs[16].endsWith(" (not in this firmware)") && inputs[17].endsWith(" (not in this firmware)"), inputs[16]);
  assert.ok(!inputs[10].includes("firmware") && !inputs[18].includes("firmware"), "only the inputs that are left out");
  pick(at("input"), 7); // a pin again; the user's own number stays
  await settle();
  assert.deepEqual([at("address").type, at("address").value, unit()], ["number", "119", ""]);
  pick(at("type"), 1);
  await settle();
  assert.equal(at("name").value, "Co2", "from the table of the device");
  const equation = at("factor_b").parent.parent.parent.children.find((n) => n.className === "unit");
  assert.deepEqual([at("unit").parent.parent.hidden, equation.textContent], [true, "= ppm"], "the type decides on the unit");
  pick(at("type"), 9);
  await settle();
  type(at("unit"), "psi");
  leave(at("unit"));
  await settle();
  assert.deepEqual([at("unit").parent.parent.hidden, equation.textContent], [false, "= psi"], "the last type has a unit of the user");

  // The usual address comes with the description of the input, 0 where there is none.
  const second = all.filter((n) => n.tagName === "DETAILS")[1];
  second.open = true;
  second.dispatchEvent(new Event("toggle"));
  await settle();
  for (const [input, address] of [[23, "1"], [16, "0x5A"], [7, "0"]]) {
    pick(byId("sensor-2-input"), input);
    await settle();
    assert.equal(byId("sensor-2-address").value, address, "input " + input);
  }

  // The note of an update, until the user has seen it.
  const notes = all.filter((n) => n.className === "warning" && n.tagName === "DIV");
  assert.deepEqual(notes.map((n) => n.hidden), [true, true, true, false, true, true, true]);
  assert.match(notes[3].textContent, /guess whether the equation/);
  notes[3].children[1].dispatchEvent(new Event("click"));
  await settle();
  assert.deepEqual([notes[3].hidden, seen], [true, ["sensor/4", "{\"values\":{}}"]]);
}
{
  const all = await open("wx");
  assert.equal(all.find((n) => n.tagName === "H2").textContent, "Weather now", "above the settings");
  const values = all.filter((n) => n.tagName === "DD").map((n) => [n.className, n.textContent]);
  assert.deepEqual(values, [["", "21.5 \u00b0C"], ["old", "40 %, old"], ["", "--"], ["", "0.012 A"]]);
}
{
  // Fields without a sensor are folded, a refused one never is.
  const all = await open("wx"), [used, unused] = all.filter((n) => n.className === "pairs");
  const keys = (part) => part.children.map((n) => n.children[0].htmlFor.slice(16));
  assert.deepEqual(keys(used), ["temperature", "pressure"]);
  assert.deepEqual([keys(unused).length, ...keys(unused).slice(0, 2)], [24, "wind_dir", "wind_speed"]);
  assert.equal(byId("weather_sources-temperature").children[2].textContent, "SENSOR#2 <b> (average)");
  // Only sensors with the unit of the field are offered. One of another quantity stays.
  const offered = (key) => byId("weather_sources-" + key).children.map((n) => n.textContent);
  assert.deepEqual(offered("soil_temp"), ["NONE", "SENSOR#2 <b>", "SENSOR#2 <b> (average)"]);
  assert.deepEqual([offered("rain"), offered("humidity")], [["NONE", "SENSOR#3 <b>"], ["NONE"]]);
  assert.deepEqual(offered("uv"), ["NONE"], "not the type with a unit of the user");
  const rain = byId("weather_sources-rain");
  pick(rain, 3);
  await settle();
  assert.ok(keys(unused).includes("rain"), "a row stays while the user works with it");
  submit(rain);
  await settle();
  assert.deepEqual(keys(used), ["temperature", "rain", "pressure"], "the usual order");
}
console.log("Sensor and weather pages passed");
process.exit(0);
