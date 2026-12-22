// web/station.js and the pages that use it: channels, PHG, the usual symbols and
// the telemetry of the device.
import assert from "node:assert/strict";
import { document, byId, button, pick, submit, settle } from "./dom.mjs";

globalThis.location = { hostname: "device" };
const sensors = [{ name: "Temp" }, { name: "<b>" }, ...Array(8).fill({ name: "" })];
const stored = { phg: "", symbol: "L&", sensor: 2, precision: 0, offset: 0, factor_b: 1, factor_c: 0, counter: 0, name: "", unit: "" };
const sent = [];
globalThis.fetch = async (url, { method, body }) => {
  const path = url.split("/api/v1/")[1];
  if (path === "sensors") return new Response(JSON.stringify({ sensors }));
  if (path === "state") return new Response(JSON.stringify({ igate: true, aprs_is: false, aprs_is_rx: false, aprs_is_state: "no_server" }));
  sent.push([method, path.replace("settings/", ""), body && JSON.parse(body).values]);
  const now = { ...stored, ...(body ? JSON.parse(body).values : {}) };
  const text = (key, max) => ({ key, value: now[key], max }), number = (key) => ({ key, value: now[key], min: -9999, max: 9999 });
  if (path.includes("number")) return new Response(JSON.stringify({ tag: "1", fields: [number("counter"), text("name", 9), text("unit", 7), number("factor_b")] }));
  return new Response(JSON.stringify({ tag: "1", saved: true, fields: path.includes("channel")
    ? [{ key: "sensor", value: now.sensor, options: [...Array(11).keys()].map((n) => [n]) }, number("precision"), number("offset"), number("factor_b"), number("factor_c")]
    : [text("symbol", 2), text("phg", 7)] }));
};
const page = document.createElement("div");
document.body.replaceChildren(page);
async function open(words) {
  const node = [...page.all()].find((n) => n.tagName === "DETAILS" && n.firstChild.textContent === words);
  node.open = true;
  node.dispatchEvent(new Event("toggle"));
  await settle();
  return node;
}
await (await import(process.env.WEB + "/igate.js")).default(page);
await settle();
assert.deepEqual(sent.map(([, group]) => group), ["igate", "server"], "the other parts load when they are opened");
assert.match(page.textContent, /^APRS-ISNot connected The server cannot be reached\./);

const card = await open("Position and status");
const symbol = byId("igate_beacon-symbol"), usual = [...card.all()].filter((n) => n.className === "usual");
assert.equal(usual.length, 1, "only a symbol has the list");
assert.deepEqual(usual[0].children.slice(0, 2).map((n) => n.textContent), ["Usual symbols", "Lz  LoRa IGate"]);
pick(usual[0], "/r");
await settle();
assert.ok(symbol.value === "/r" && usual[0].value === "");
const digits = [...card.all()].filter((n) => n.tagName === "SELECT").slice(-4);
assert.deepEqual(digits.map((n) => n.children.at(-1).textContent), ["81 W", "5120 ft", "9 dB", "North"]);
[5, 1, 3, 0].forEach((digit, i) => pick(digits[i], digit));
button("Use").click();
await settle();
assert.equal(byId("igate_beacon-phg").value, "PHG5130");
submit(byId("igate_beacon-phg"));
await settle();
assert.deepEqual(sent.at(-1), ["PATCH", "igate_beacon", { symbol: "/r", phg: "PHG5130" }]);

await open("Telemetry in the position");
sent.length = 0;
await open("Channel 3");
assert.deepEqual(sent, [["GET", "igate_channel/3", undefined]]);
const at = (key) => byId("igate_channel-3-" + key);
assert.deepEqual(at("sensor").children.slice(0, 4).map((n) => n.textContent), ["Off", "1 Temp", "2 <b>", "3"]);
pick(at("precision"), 2);
await settle();
assert.equal(at("factor_b").value, "0.01");
pick(at("precision"), 5);
await settle();
assert.equal(at("factor_b").value, "0.00001");
pick(at("offset"), 40.5);
await settle();
assert.equal(at("factor_c").value, "-40.5");

page.replaceChildren();
await (await import(process.env.WEB + "/tlm.js")).default(page);
await open("Numbers");
sent.length = 0;
await open("Channel 4");
assert.deepEqual(sent, [["GET", "telemetry_number/4", undefined]]);
pick(byId("telemetry_number-4-counter"), 7);
await settle();
assert.deepEqual(["name", "unit", "factor_b"].map((key) => byId("telemetry_number-4-" + key).value), ["Battery", "V", "0.1"]);
await open("Bits");
assert.equal([...page.all()].filter((n) => n.tagName === "SUMMARY" && n.textContent.startsWith("Channel")).length, 5 + 8);
console.log("Station pages passed");
process.exit(0);
