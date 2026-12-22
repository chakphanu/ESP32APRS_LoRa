// web/mod.js: one form for each port that the chip has, and the way back to the device.
import assert from "node:assert/strict";
import { document, byId, submit, settle } from "./dom.mjs";

let custom = false;
let asked = [], system = { uarts: 2, i2c_buses: 1, modem: false, radio2: false };
globalThis.fetch = async (url, { method }) => {
  asked.push(url.replace("/api/v1/", ""));
  if (url.endsWith("/system")) return new Response(JSON.stringify(system));
  if (url.endsWith("settings/wiring")) {
    if (method === "PATCH") custom = !custom;
    return new Response(JSON.stringify({ tag: "1", saved: true, fields: [{ key: "custom_wiring", value: custom }] }));
  }
  assert.equal(method, "GET");
  const fields = url.includes("uart/") ? [{ key: "enable", value: false, ...(url.endsWith("2") ? { used: "gnss" } : { used: "of later" }) }, { key: "baud_rate", value: 0, options: [[0], [9600]] }]
    : url.endsWith("/radio_pins") ? [{ key: "cs_pin", fixed: true, value: 18, min: -1, max: 39 }, { key: "irq_pin", also: "uart/3", value: 26, min: -1, max: 39 }]
    : [{ key: "gnss_port", value: 4, options: [[0], [1], [2], [4]] }, { key: "enable", value: true }];
  return new Response(JSON.stringify({ tag: "1", fields }));
};
// Opens each part, and the ports in it.
const open = async (page) => {
  for (let last = -1; last !== asked.length;) {
    last = asked.length;
    for (const part of [...page.all()].filter((n) => n.tagName === "DETAILS" && !n.open)) {
      part.open = true;
      part.dispatchEvent(new Event("toggle"));
    }
    await settle();
  }
};
const show = async () => {
  asked = [];
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  await (await import(process.env.WEB + "/mod.js")).default(page);
  await settle();
  await open(page);
  return page;
};
const page = await show();
const groups = ["commands", "gnss", "i2c/1", "modbus", "radio_pins", "tnc", "uart/1", "uart/2"];
assert.deepEqual(asked.filter((path) => path !== "system").sort(), groups.map((group) => "settings/" + group));
const words = (id) => byId(id).children.map((option) => option.textContent);
assert.deepEqual(words("gnss-gnss_port"), ["None", "UART 0", "UART 1", "Server"]);
assert.deepEqual(words("uart-2-baud_rate"), ["Not set", "9600"]);
assert.match(page.textContent, /UART0 Modify.*UART1 Modify.*I2C_0.*AT-COMMAND CHANNEL.*Signed commands/s);
assert.ok(!page.textContent.includes("192.168.4.1"));
// A port that is off and still in use says so, until it is switched on.
const used = byId("uart-2-enable-used"), port = byId("uart-2-enable");
assert.match(used.textContent, /^Off here, but the GNSS receiver/);
assert.equal(byId("uart-1-enable-used").textContent, "");
port.checked = true;
port.dispatchEvent(new Event("change"));
await settle();
assert.equal(used.textContent, "");
port.checked = false;
port.dispatchEvent(new Event("change"));
await settle();
assert.match(used.textContent, /GNSS/);
const on = byId("uart-1-enable");
on.checked = true;
on.dispatchEvent(new Event("change"));
await settle();
assert.match(page.textContent, /Restart the device under System after the save.*http:\/\/192\.168\.4\.1/s);

system = { uarts: 3, i2c_buses: 2, modem: true, radio2: true };
await show();
for (const group of ["uart/3", "i2c/2", "modem", "radio2_pins"]) assert.ok(asked.includes("settings/" + group), group);
assert.ok(!asked.includes("settings/wiring"));

// The pins are read again after the switch was saved, and not before.
system = { uarts: 1, i2c_buses: 1, modem: false, radio2: false, wired_pins: true, free_pins: [2, 39] };
const wired = await show();
const reads = () => asked.filter((path) => path === "settings/radio_pins").length;
assert.equal(reads(), 1);
const wiring = byId("wiring-custom_wiring");
wiring.checked = true;
wiring.dispatchEvent(new Event("change"));
await settle();
assert.equal(reads(), 1);
submit(wiring);
await settle();
await open(wired);
assert.ok(custom);
assert.equal(reads(), 2);

// What the board has wired is shown only.
const fixed = byId("radio_pins-cs_pin");
assert.ok(fixed.disabled && !byId("radio_pins-irq_pin").disabled);
assert.equal(byId("radio_pins-cs_pin-used").textContent, "Wired on the board.");
// Who else has a pin. The number of a port is that of the chip.
assert.equal(byId("radio_pins-irq_pin-used").textContent, "UART2 has this pin, too.");
assert.match(wired.textContent, /Free on the headers: 2, 39\./);
assert.ok(!page.textContent.includes("Free on the headers"));
console.log("Hardware page passed");
process.exit(0);
