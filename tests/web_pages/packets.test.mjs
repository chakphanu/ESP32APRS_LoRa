// web/packets.js with the messages of the device.
import assert from "node:assert/strict";
import { document, settle } from "./dom.mjs";

const sockets = [];
globalThis.location = { hostname: "device" };
globalThis.WebSocket = class { constructor(url) { this.url = url; sockets.push(this); } close() {} };
globalThis.fetch = async () => new Response('{"enabled":true,"time":0,"lat":null,"lon":null,"alt":null,"satellites":null,"hdop":null}');
async function open(name) {
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  (await import(process.env.WEB + "/" + name + ".js")).default(page);
  await settle();
  return page;
}
const facts = (page) => {
  const all = [...page.all()], names = all.filter((n) => n.tagName === "DT"), values = all.filter((n) => n.tagName === "DD");
  // The first one counts: the GNSS page shows some names again for the device.
  return Object.fromEntries(names.map((n, i) => [n.textContent || "after " + names[i - 1].textContent, values[i].textContent]).reverse());
};

{
  const page = await open("packets");
  const say = (more) => sockets.at(-1).onmessage({ data: JSON.stringify({ Active: "1", rssi: "-91", rfch: "2", RAW: btoa("A>B:<b>"), timeStamp: "1", ...more }) });
  const newest = () => [...page.all()].find((n) => n.tagName === "ARTICLE").textContent;
  say({ snr: "0", freqErr: "-202" });
  assert.deepEqual(facts(page), { RSSI: "-91 dBm", SNR: "0 dB", "Frequency error": "-202 Hz", "Received by": "RF2" });
  assert.ok(newest().includes("SNR 0 dB  -202 Hz") && newest().endsWith("A>B:<b>"));
  // FSK and AIS measure neither.
  say({ snr: null, freqErr: null });
  assert.deepEqual(facts(page), { RSSI: "-91 dBm", SNR: "-", "Frequency error": "-", "Received by": "RF2" });
  assert.ok(!newest().includes("SNR") && !newest().includes("Hz") && !newest().includes("null"));
}
console.log("Packet page passed");
process.exit(0);
