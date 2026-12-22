// web/wifi.js: what it says before a save that ends the connection, and passwords.
import assert from "node:assert/strict";
import { document, byId, button, type, leave, pick, submit, settle } from "./dom.mjs";

let own, sent, set, bluetooth = true;
globalThis.fetch = async (url, { method, body }) => {
  const path = url.split("/api/v1/")[1].replace("settings/", "");
  if (path === "system") return new Response(JSON.stringify({ bluetooth }));
  const values = body && JSON.parse(body).values;
  sent.push([method, path, values]);
  const now = { enable: true, network: "Shack", wifi_power: 44, bt_name: "x", ...values };
  if (values && "wifi_password" in values) set = values.wifi_password !== "";
  const fields = path.startsWith("bluetooth") ? ["enable", "bt_name"] : path === "wifi" || path === "wifi/check" ? ["enable", "wifi_power"] : ["enable", "network"];
  const answer = fields.map((key) => (key === "wifi_power" ? { key, value: now[key], options: [[44, "11 dBm"], [78, "19.5 dBm"]] }
    : { key, value: now[key], ...(key === "enable" ? {} : { max: 31 }) }));
  if (fields.includes("network")) answer.push({ key: "wifi_password", set, max: 62 });
  return new Response(JSON.stringify({ tag: "1", ...(method === "PATCH" ? { saved: true } : {}), fields: answer }));
};
const page = document.createElement("div");
document.body.replaceChildren(page);
const formOf = (node) => { while (node.tagName !== "FORM") node = node.parent; return node; };
const warning = (id) => { const node = [...formOf(byId(id)).all()].find((n) => n.classList.contains("warning")); return node.hidden ? "" : node.textContent; };
const placeholder = () => byId("wifi_own-wifi_password").placeholder;
async function open(address) {
  globalThis.location = { hostname: address };
  sent = [];
  set = true;
  page.replaceChildren();
  await (await import(process.env.WEB + "/wifi.js")).default(page);
  await settle();
}

// In the network of the device itself a change of that network ends the connection.
await open("192.168.4.1");
assert.match(page.textContent, /in the network of the device itself, at 192\.168\.4\.1/);
assert.match(page.textContent, /reset button.*http:\/\/192\.168\.4\.1/);
assert.equal(warning("wifi_own-enable"), "", "nothing is changed yet");
type(byId("wifi_own-network"), "Field");
leave(byId("wifi_own-network"));
assert.match(warning("wifi_own-enable"), /lose the connection\. Join it again.* Field, http:\/\/192\.168\.4\.1$/);
pick(byId("wifi_own-enable"), false);
assert.match(warning("wifi_own-enable"), /only be reached in a network that it has joined/);
pick(byId("wifi-wifi_power"), 78);
assert.equal(warning("wifi-enable"), "");
assert.ok(!sent.some(([method]) => method === "PATCH"));
submit(byId("wifi_own-enable"));
await settle();
assert.deepEqual(sent.at(-1), ["PATCH", "wifi_own", { network: "Field", enable: false }]);
assert.equal(warning("wifi_own-enable"), "");

// A browser in another network loses it with a change of the networks to join.
await open("10.0.0.7");
assert.match(page.textContent, /reaches the device at 10\.0\.0\.7/);
pick(byId("wifi-enable"), false);
assert.match(warning("wifi-enable"), /this page no longer answers.*display or the router/);
pick(byId("wifi_own-enable"), false);
assert.equal(warning("wifi_own-enable"), "");
pick(byId("bluetooth-enable"), false);
assert.match(warning("bluetooth-enable"), /after a restart/);

// An empty input keeps the password, and the button removes it.
await open("10.0.0.7");
const password = byId("wifi_own-wifi_password");
assert.equal(password.type, "password");
assert.equal(placeholder(), "(unchanged)");
type(password, "12345678");
leave(password);
type(password, "");
leave(password);
await settle();
assert.ok([...formOf(password).all()].filter((n) => n.tagName === "BUTTON" && !n.hidden && n.textContent === "Apply Change")[0].disabled, "no change is left");
const remove = [...formOf(password).all()].find((n) => n.classList.contains("remove"));
remove.click();
await settle();
assert.equal(placeholder(), "(removed)");
submit(password);
await settle();
assert.deepEqual(sent.at(-1), ["PATCH", "wifi_own", { wifi_password: "" }]);
assert.equal(placeholder(), "(none)");
assert.ok(remove.hidden);

bluetooth = false;
await open("10.0.0.7");
assert.ok(!byId("bluetooth-enable"), "a build without Bluetooth has no settings for it");
console.log("WiFi page passed");
process.exit(0);
