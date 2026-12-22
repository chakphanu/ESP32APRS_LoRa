// web/sensor.js and web/wx.js: readings that are too old, and the address of an
// I2C device.
import assert from "node:assert/strict";
import { document, byId, type, leave, pick, settle } from "./dom.mjs";

globalThis.location = { hostname: "device" };
const sensor = { enabled: true, name: "<b>", unit: "C", digits: 2, value: 21.5, average: null, age: 9, old: false };
const answers = {
  sensors: { bme_address: 118, sensors: [sensor, { ...sensor, age: 900, old: true }, { ...sensor, enabled: false },
    { ...sensor, unit: "A", digits: 3, value: 0.15 }] },
  weather: { enabled: true, temperature: 21.5, humidity: 40, pressure: null, old: ["humidity"] },
};
const stored = { type: 6, name: "", unit: "", input: 7, address: 4 };
globalThis.fetch = async (url, { body }) => {
  const now = { ...stored, ...(body ? JSON.parse(body).values : {}) };
  const number = (key, max, more) => ({ key, value: now[key], ...more, min: 0, max, step: 1 });
  return new Response(JSON.stringify(answers[url.split("/api/v1/")[1]] || { tag: "1", fields: [
    number("type", 28), number("input", 34, { drives: true }),
    number("address", 65535, now.input >= 10 && now.input <= 13 ? { hex: true } : {})] }));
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
  assert.deepEqual(rows.map((n) => [n.className, n.children.at(-1).textContent]), [["", "9 s"], ["old", "15 min, old"], ["", "9 s"]]);
  assert.deepEqual(rows.map((n) => n.children[1].textContent), ["21.50 C", "21.50 C", "0.150 A"]);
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
  pick(at("input"), 7); // a pin again; the user's own number stays
  await settle();
  assert.deepEqual([at("address").type, at("address").value, unit()], ["number", "119", ""]);
}
{
  const values = (await open("wx")).filter((n) => n.tagName === "DD").map((n) => [n.className, n.textContent]);
  assert.deepEqual(values, [["", "21.5 \u00b0C"], ["old", "40 %, old"], ["", "--"]]);
}
console.log("Sensor and weather pages passed");
process.exit(0);
