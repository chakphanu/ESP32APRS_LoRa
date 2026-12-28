// web/station.js and the pages that use it: channels, PHG, the usual symbols and
// the telemetry of the device.
import assert from "node:assert/strict";
import { document, byId, button, leave, pick, submit, settle, type } from "./dom.mjs";

globalThis.location = { hostname: "device" };
const sensors = [{ name: "Temp" }, { name: "<b>" }, ...Array(8).fill({ name: "" })];
const stored = { server: "", phg: "", symbol: "L&", sensor: 2, precision: 0, offset: 0, factor_b: 1, factor_c: 0, counter: 0, name: "", unit: "" };
const sent = [];
let refuse, counted;
globalThis.fetch = async (url, { method, body }) => {
  const path = url.split("/api/v1/")[1];
  if (path === "sensors") return new Response(JSON.stringify({ sensors }));
  if (path === "state") return new Response(JSON.stringify({ igate: true, aprs_is: false, aprs_is_rx: false, aprs_is_state: "no_server" }));
  if (path === "statistics") return counted ? new Response(JSON.stringify(counted)) : new Response("", { status: 500 });
  sent.push([method, path.replace("settings/", ""), body && JSON.parse(body).values]);
  const now = { ...stored, ...(body ? JSON.parse(body).values : {}) };
  const text = (key, max) => ({ key, value: now[key], max }), number = (key) => ({ key, value: now[key], min: -9999, max: 9999 });
  if (path.includes("number")) return new Response(JSON.stringify({ tag: "1", fields: [number("counter"), text("name", 9), text("unit", 7), number("factor_b")] }));
  const error = method === "PATCH" && path === "settings/" + refuse ? "refused" : undefined;
  return new Response(JSON.stringify({ tag: "1", saved: true, error, fields: path.includes("channel")
    ? [{ key: "sensor", value: now.sensor, options: [...Array(11).keys()].map((n) => [n]) }, number("precision"), number("offset"), number("factor_b"), number("factor_c")]
    : path.includes("beacon") ? [text("symbol", 2), text("phg", 7)] : path.includes("server") ? [text("server", 19)] : [] }));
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
const igate = (await import(process.env.WEB + "/igate.js")).default;
const downlink = () => [...page.all()].find((n) => n.tagName === "DL" && n.textContent.includes("Not heard")).textContent;
igate(page);
await settle();
assert.equal(downlink(), "Sent--Not heard--Own call--Repeated--", "no answer yet");
page.replaceChildren();
sent.length = 0;
counted = { inet2rf: 12, inet2rf_own: 0, inet2rf_not_heard: 345, inet2rf_repeated: 6 };
igate(page);
for (let i = 0; i < 8; i++) await settle(); // The requests go one after another.
assert.equal(downlink(), "Sent12Not heard345Own call0Repeated6");
assert.match(page.children[0].textContent, /Not heard/, "what is shown stands above the settings");
const groups = ["igate", "server", "igate_beacon", "rf_to_inet", "inet_to_rf"];
assert.deepEqual(sent.map(([, group]) => group), groups, "the channels load when they are opened");
assert.match(page.textContent, /\[IGATE\] Internet Gateway ModeAPRS-ISNot connectedThe server cannot be reached\./);

const symbol = byId("igate_beacon-symbol"), usual = [...page.all()].filter((n) => n.className === "usual");
assert.equal(usual.length, 1, "only a symbol has the list");
assert.deepEqual(usual[0].children.slice(0, 2).map((n) => n.textContent), ["Usual symbols", "Lz  LoRa IGate"]);
pick(usual[0], "/r");
await settle();
assert.equal(symbol.value, "/r");
const digits = [0, 1, 2, 3].map((i) => byId("igate_beacon-phg-" + i));
assert.deepEqual(digits.map((n) => n.children.at(-1).textContent), ["81 W", "5120 ft", "9 dB", "N"]);
assert.deepEqual(digits.map((n) => n.value), ["", "", "", ""], "nothing is stored");
for (const [i, digit] of [5, 1, 3, 0].entries()) { pick(digits[i], digit); await settle(); }
assert.equal(byId("igate_beacon-phg").value, "PHG5130");
type(byId("igate_beacon-phg"), "PHG7248");
leave(byId("igate_beacon-phg"));
assert.deepEqual(digits.map((n) => n.value), ["7", "2", "4", "8"], "the choices follow the text");
pick(digits[3], 0);
await settle();

// One button saves the changed groups, and only those.
pick(byId("server-server"), "a.example");
sent.length = 0;
submit(symbol);
await settle();
assert.deepEqual(sent, [["PATCH", "server", { server: "a.example" }], ["PATCH", "igate_beacon", { symbol: "/r", phg: "PHG7240" }]]);
const status = () => [...page.all()].find((n) => n.getAttribute("role") === "status").textContent;
assert.equal(status(), "Saved");
// What one group refuses does not keep the other one back.
refuse = "server";
pick(byId("server-server"), "b.example");
pick(symbol, "/#");
submit(symbol);
await settle();
assert.equal(status(), "refused The other changes are saved.");
assert.equal(byId("server-server").value, "b.example");
assert.ok(!button("Apply Change").disabled);
sent.length = 0;
button("Undo").click();
await settle();
assert.deepEqual(sent.map(([method, group]) => method + " " + group), groups.slice(0, 3).map((group) => "GET " + group));
assert.ok(button("Apply Change").disabled && byId("server-server").value === "");

sent.length = 0;
await open("CH A3");
assert.deepEqual(sent, [["GET", "igate_channel/3", undefined]]);
const at = (key) => byId("igate_channel-3-" + key);
assert.deepEqual(at("sensor").children.slice(0, 4).map((n) => n.textContent), ["NONE", "SENSOR#1 Temp", "SENSOR#2 <b>", "SENSOR#3"]);
pick(at("precision"), 2);
await settle();
assert.equal(at("factor_b").value, "0.01");
pick(at("precision"), 5);
await settle();
assert.equal(at("factor_b").value, "0.00001");
pick(at("offset"), 40.5);
await settle();
assert.equal(at("factor_c").value, "-40.5");
submit(at("offset"));
await settle();
assert.deepEqual(sent.at(-1), ["PATCH", "igate_channel/3", { precision: 5, factor_b: 0.00001, offset: 40.5, factor_c: -40.5 }]);

page.replaceChildren();
await (await import(process.env.WEB + "/tlm.js")).default(page);
await settle();
sent.length = 0;
await open("Channel A4");
assert.deepEqual(sent, [["GET", "telemetry_number/4", undefined]]);
pick(byId("telemetry_number-4-counter"), 7);
await settle();
assert.deepEqual(["name", "unit", "factor_b"].map((key) => byId("telemetry_number-4-" + key).value), ["Battery", "V", "0.1"]);
assert.equal([...page.all()].filter((n) => n.tagName === "SUMMARY" && /^Channel [AB]\d$/.test(n.textContent)).length, 5 + 8);
console.log("Station pages passed");
process.exit(0);
