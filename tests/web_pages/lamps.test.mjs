// The cards at the lamps of the dashboard: when they open and close, what they ask for and show.
import assert from "node:assert/strict";
import { document, settle } from "./dom.mjs";

const fields = (values) => ({ tag: "1", fields: Object.entries(values).map(([key, value]) => ({ key, value })) });
const answers = {
  "device/about": { modem_maker: "SIMCOM", modem: "<b>A7670", imei: "1", imsi: "", operator: "TH", modem_rssi: -71, modem_ip: "192.0.2.9", modem_gateway: "192.0.2.1" },
  "settings/vpn": fields({ enable: true, server: "vpn.example", port: 51820, vpn_address: "192.0.2.5", gateway: "192.0.2.1", private_key: "secret" }),
  "settings/mqtt": fields({ enable: false, server: "", port: 1883, password: "secret" }), "settings/mqtt_topics": fields({ topic: "/x" }),
  weather: { enabled: true, temperature: 25.126, humidity: null, old: ["humidity"] },
};
let asked = [], refuse = false;
globalThis.fetch = async (url) => {
  const path = url.slice(8);
  asked.push(path);
  return refuse ? new Response('{"error":"no"}', { status: 401 }) : new Response(JSON.stringify(answers[path]));
};
const { lampCards } = await import(process.env.WEB + "/lamps.js");
const page = document.createElement("div"), holder = document.createElement("section"), other = document.createElement("p");
const keys = ["igate", "digi", "wx", "tracker", "aprs_is", "vpn", "ppp", "mqtt"], lamp = {};
for (const key of keys) holder.append(lamp[key] = document.createElement("button"));
page.append(holder, other);
document.body.replaceChildren(page);
const cards = lampCards(page);
cards.add(holder, keys.map((key) => lamp[key]), keys);
// Before the first answers.
lamp.digi.click();
assert.match(page.textContent, /Station Callsign-Repeated-Repeat Delay-$/);
lamp.digi.click();
const state = { igate: true, aprs_is: false, aprs_is_state: "no_server", vpn: false, vpn_waits: true, ppp: true };
cards.update("state", state);
cards.update("statistics", { rf2inet: 4, inet2rf: 5, digi: 6 });
cards.update("dashboard", { server: "aprs.example", port: 14580, igate_call: "N0CALL-1", digi_call: "N0CALL", digi_delay: 300,
  tracker_call: "N0CALL-9", tracker_object: "", tracker_smart: true, tracker_interval: 60, wx_call: "N0CALL-13", wx_object: "WX" });

const fire = (node, name, more) => node.dispatchEvent(Object.assign(new Event(name), more));
const mouse = (node, name) => fire(node, name, { pointerType: "mouse" });
const pause = async (ms) => { await new Promise((done) => setTimeout(done, ms)); await settle(); };
const click = async (node) => { node.click(); await settle(); };
const boxes = () => [...page.all()].filter((n) => n.className === "info card");
const words = () => boxes().map((n) => n.textContent).join("|");
const ask = () => [...boxes()[0].all()].find((n) => n.tagName === "BUTTON");

// What goes on the air is shown to everybody, without a button.
for (const key of ["igate", "digi", "wx", "tracker", "aprs_is"]) {
  await click(lamp[key]);
  assert.ok(ask() === undefined && (key === "aprs_is" || words().includes("Station CallsignN0CALL")), key);
  await click(lamp[key]);
}
assert.deepEqual(asked, ["weather"]);
asked = [];

// The mouse has to rest on the lamp. A finger opens nothing by touching it.
mouse(lamp.ppp, "pointerenter");
mouse(lamp.ppp, "pointerleave");
fire(lamp.ppp, "pointerenter", { pointerType: "touch" });
await pause(200);
assert.equal(words(), "");
// Without a login it does not ask, or the browser would want the password.
mouse(lamp.ppp, "pointerenter");
await pause(200);
assert.equal(words(), "PPPoS StatusConnectedShow");
assert.deepEqual([asked, lamp.ppp.ariaExpanded], [[], "true"]);
await click(ask());
assert.equal(words(), "PPPoS StatusConnectedManufacturer:SIMCOMModel:<b>A7670IMEI:1IMSI:-Operator:THRSSI:-71 dBmIP:192.0.2.9Gateway:192.0.2.1");
// The button keeps it open: the window for the password takes the mouse away.
mouse(holder, "pointerleave");
await pause(350);
assert.equal(boxes().length, 1);
await click(lamp.ppp);
assert.equal(boxes().length, 0);
// It stays while the mouse goes from the lamps to the card, and closes when it leaves both.
mouse(lamp.ppp, "pointerenter");
await pause(200);
mouse(holder, "pointerleave");
mouse(holder, "pointerenter");
await pause(350);
assert.equal(boxes().length, 1);
mouse(holder, "pointerleave");
await pause(350);
assert.deepEqual([boxes().length, lamp.ppp.ariaExpanded], [0, "false"]);

// After the login every card asks by itself, and an answer of the last seconds is used again.
asked = [];
await click(lamp.ppp);
assert.ok(words().includes("SIMCOM") && !asked.length);
const shows = async (key, wanted) => {
  await click(lamp[key]);
  assert.deepEqual([boxes().length, words()], [1, wanted]);
  assert.ok(!words().includes("secret"));
};
await shows("igate", "[IGATE] Internet Gateway ModeEnabledStation CallsignN0CALL-1RF2INET4INET2RF5");
await shows("digi", "[DIGI] Digital Repeater ModeDisabledStation CallsignN0CALLRepeated6Repeat Delay300 ms");
await shows("wx", "[WX] Weather StationDisabledStation CallsignN0CALL-13Item/Obj NameWXTemperature25.13 \u00b0CHumidity--");
await shows("tracker", "[TRACKER] Tracker Position ModeDisabledStation CallsignN0CALL-9Item/Obj Name-Smart BeaconEnabledInterval60 s");
await shows("vpn", "VPNNot connected, trying againEnableEnabledServer Hostvpn.exampleServer Port51820Local Address192.0.2.5Gateway192.0.2.1");
await shows("mqtt", "MQTTNot connectedEnableDisabledServer Host-Server Port1883Topic/x");
await shows("aprs_is", "APRS-IS SERVERNot connectedThe server cannot be reached. Check its name, the port and the network. The next try follows by itself.HOSTaprs.examplePORT14580RF2INET4INET2RF5");
// The polls go on in an open card, and one that was opened by a click stays when the mouse leaves.
cards.update("state", { ...state, aprs_is: true, aprs_is_state: "verified" });
mouse(holder, "pointerleave");
await pause(350);
assert.ok(words().startsWith("APRS-IS SERVERConnectedHOST"));
// Another click, Escape, a click beside it and another page close it.
for (const end of [() => lamp.aprs_is.click(), () => fire(document.body, "keydown", { key: "Escape" }), () => fire(document.body, "click"), () => fire(page, "leave")]) {
  if (!boxes().length) await click(lamp.aprs_is);
  assert.equal(boxes().length, 1);
  end();
  assert.equal(boxes().length, 0);
}

// What the modem is doing and why, when the device says it. Without the keys, as older firmware
// answers, the card above has no such row.
const modemCard = async (now) => {
  cards.update("state", { ...state, ...now });
  await click(lamp.ppp);
  const shown = words();
  await click(lamp.ppp);
  return shown;
};
const { help } = await import(process.env.WEB + "/help.js");
assert.ok((await modemCard({ ppp_state: "waiting", ppp_reason: "no_sim", ppp_retry: 420 }))
  .startsWith("PPPoS StatusConnectedStatus:Waiting, next try in 420 s. " + help.pppReasons.no_sim + "Manufacturer:SIMCOM"));
assert.ok((await modemCard({ ppp_state: "online", ppp_reason: "", ppp_retry: null })).startsWith("PPPoS StatusConnectedStatus:OnlineManufacturer:"));
assert.ok((await modemCard({ ppp_state: "off", ppp_reason: "disabled", ppp_retry: null })).includes("Status:Off. " + help.pppReasons.disabled));
assert.ok((await modemCard({ ppp_state: "stopping", ppp_reason: "new_reason", ppp_retry: 0 })).includes("Status:Stopping, next try in 0 sManufacturer:"));
assert.ok((await modemCard({})).startsWith("PPPoS StatusConnectedManufacturer:"));
cards.update("state", state);

// A refusal is told once, and not asked again before the user wants it.
const later = Date.now() + 60000, clock = Date.now;
Date.now = () => later;
refuse = true;
asked = [];
await click(lamp.vpn);
assert.ok(words().includes("no") && ask().textContent === "Try again");
cards.update("state", state);
await settle();
assert.deepEqual([asked, sessionStorage.login], [["settings/vpn"], undefined]);
await click(lamp.mqtt);
assert.deepEqual([asked.length, ask().textContent], [1, "Show"]);
refuse = false;
await click(lamp.vpn);
await click(ask());
assert.ok(ask() === undefined && words().includes("vpn.example"));
Date.now = clock;
