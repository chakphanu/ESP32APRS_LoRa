// web/packets.js and web/gnss.js with the messages of the device.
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
  const state = () => [...page.all()].find((n) => n.className.startsWith("pill")).textContent;
  sockets.at(-1).onopen();
  assert.equal(state(), "Connected");
  sockets.at(-1).onclose({ code: 1013 });
  assert.match(state(), /^Too many browsers/);
  sockets.at(-1).onclose({ code: 1006 });
  assert.match(state(), /^Not connected/);
  // FSK and AIS measure neither.
  say({ snr: null, freqErr: null });
  assert.deepEqual(facts(page), { RSSI: "-91 dBm", SNR: "-", "Frequency error": "-", "Received by": "RF2" });
  assert.ok(!newest().includes("SNR") && !newest().includes("Hz") && !newest().includes("null"));
}
{
  const page = await open("gnss");
  const sentence = (body) => "$" + body + "*" + [...body].reduce((a, c) => a ^ c.charCodeAt(0), 0).toString(16).padStart(2, "0") + "\r\n";
  sockets.at(-1).onmessage({ data: sentence("GPGGA,120000,1345.0,N,10030.0,E,1,08,0.9,100.0,M,-27.0,M,,") + sentence("GPGSV,1,1,03,05,10,100,42,07,10,100,30,09,10,100,") });
  await new Promise((done) => setTimeout(done, 300));
  assert.equal(facts(page).Altitude, "100.0 m");
  assert.equal(facts(page)["after Altitude"], "328 ft");
  assert.ok(page.textContent.includes("Strongest 42 dB-Hz, average 36 dB-Hz"), page.textContent);
}
console.log("Packet and GNSS pages passed");
process.exit(0);
