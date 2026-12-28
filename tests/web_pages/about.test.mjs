// web/about.js: the update of the firmware, by a file and from the server.
import assert from "node:assert/strict";
import { document, byId, button, settle } from "./dom.mjs";

let asked = [], questions = [], yes = true, answers;
globalThis.confirm = (question) => { questions.push(question); return yes; };
const waits = [], realTimeout = globalThis.setTimeout;
globalThis.setTimeout = (run, ms, ...rest) => (ms === 3000 || ms === 2000 ? (waits.push(run), 0) : realTimeout(run, ms, ...rest));
const pass = async () => { waits.shift()(); await settle(); };
const about = { board: "LilyGo T-Beam-1W", file: "TBEAM_S3_1W", version: "0.9", build: "e", rf: "SX1262", chip: "ESP32-S3", revision: 0, chip_id: "ABCD", flash: 16777216,
  psram_free: 8000000, psram: 8388608, psram_chip: 8388608, files_used: 1024, files: 2048, start_cause: "user request (web)", last_crash: "", wifi: 3, standard: "bgn", mac: "00:00:5E:00:53:01", channel: 6, tx_power: 19.5, ssid: "<b>net", ip: "192.0.2.7", gateway: "192.0.2.1", dns: "192.0.2.1" };
globalThis.fetch = async (url, { method, body }) => {
  const path = url.replace("/api/v1/", "");
  asked.push([method, path, body && JSON.parse(body)]);
  const answer = answers[method + " " + path];
  if (!answer) throw new Error("no network");
  const [status, content] = Array.isArray(answer) ? answer : [200, answer];
  return new Response(JSON.stringify(content), { status });
};
let result = [200, '{"done":"The firmware is installed. The device restarts","code":"installed"}'], sent = [];
globalThis.XMLHttpRequest = class extends EventTarget {
  upload = new EventTarget();
  open(...how) { this.how = how; }
  send(data) {
    sent.push([...this.how, data.get("update").name]);
    [this.status, this.responseText] = result;
    setTimeout(() => this.dispatchEvent(new Event("load")));
  }
};
const page = document.createElement("div");
async function open(more) {
  answers = { "GET device/about": { ...about, ...more }, "GET system": { version: "0.9f" } };
  [asked, questions, sent] = [[], [], []];
  document.body.replaceChildren(page);
  page.replaceChildren();
  await (await import(process.env.WEB + "/about.js")).default(page);
}
const links = () => [...page.all()].filter((n) => n.tagName === "A").map((n) => n.href), shown = (words) => assert.match(page.textContent, words);
const posts = () => asked.filter(([method]) => method === "POST");

await open();
shown(/Hardware Version:LilyGo T-Beam-1WFirmware Version:V0.9eRF Module:SX1262/);
shown(/AP\+STA \(802.11bgn\).*19.5 dBmSSID:<b>net/);
shown(/1.0\/1.0\/2.0 KByteLast Restart:user request \(web\)Last Crash:-Developer/);
await open({ last_crash: "loopTask, build 1a2b" });
shown(/Last Crash:loopTask, build 1a2b/);
await open();
shown(/379.5\/7812.5\/8192.0 KByte/); // The device gives the free PSRAM.
shown(/PSRAM in Chip \(eFuse\):8 MBytePSRAM used/);
assert.doesNotMatch(page.textContent, /PPPoS/);
assert.ok(links().includes("http://fw.nakhonthai.net/LoRa/TBEAM_S3_1W_V09e.bin"));

// A chip that has PSRAM which the firmware does not use, one without, and one that cannot tell.
await open({ psram: 0, psram_free: 0, psram_chip: 2097152 });
shown(/PSRAM in Chip \(eFuse\):2 MByte/);
await open({ psram_chip: 0 });
shown(/PSRAM in Chip \(eFuse\):none/);
await open({ psram_chip: null });
shown(/PSRAM in Chip \(eFuse\):--PSRAM used/);
await open();

// Another version changes the file that the button installs.
let number = 0;
const job = async (path, end) => {
  answers["POST device/" + path] = { job: ++number };
  answers["GET device/job"] = { job: number, running: true };
  button(path === "release" ? "Check New Version" : "Firmware Update").click();
  await settle();
  if (path === "release") shown(/Checking/);
  if (!end) return;
  await pass();
  assert.ok(button("Firmware Update").disabled);
  answers["GET device/job"] = { job: number, running: false, ...end };
  await pass();
  assert.ok(!button("Firmware Update").disabled);
};
await job("release", { failed: "The server of the firmware does not answer" });
shown(/does not answer/);
await job("release", { result: { version: "0.9", build: "e", date: "", newer: false } });
shown(/latest version/);
// Another browser has started a job of its own.
await job("release", { job: 77, result: {} });
shown(/started something else/);
await job("release", { result: { version: "1.0", build: "a", date: "2026-12-30", newer: true } });
shown(/New version available: V1.0a \(2026-12-30\)/);
yes = false;
asked = [];
button("Firmware Update").click();
await settle();
assert.deepEqual(posts(), []);
yes = true;
const address = "http://fw.nakhonthai.net/LoRa/TBEAM_S3_1W_V10a.bin";
await job("update");
assert.deepEqual(posts(), [["POST", "device/update", { url: address }]]);
assert.ok(questions[1].includes(address));
shown(/Downloading/);
await pass();
shown(/Downloading/);
assert.ok(button("Firmware Update").disabled && button("Firmware UpLoad").disabled);
answers["GET device/job"] = { job: number, running: false, failed: "The server does not have this file" };
await pass();
shown(/does not have this file/);
assert.ok(!button("Firmware Update").disabled);
// A good one ends with the restart.
await job("update");
delete answers["GET device/job"];
await pass();
shown(/Restarting/);
await pass();
shown(/The device is back. V0.9f/);
// Not even started: the device is away.
delete answers["POST device/update"];
button("Firmware Update").click();
await settle();
shown(/The device does not answer/);
answers["POST device/update"] = [409, { error: "Another update is running" }];
button("Firmware Update").click();
await settle();
shown(/Another update is running/);

// A file from this computer.
const file = byId("firmware-file"), form = file.parent, send = () => form.dispatchEvent(new Event("submit"));
file.files = [];
send();
assert.equal(sent.length, 0);
file.files = [new File(["x"], "f.bin")];
yes = false;
send();
await settle();
assert.equal(sent.length, 0);
yes = true;
result = [500, '{"error":"Bad file","code":"update_failed"}'];
send();
await settle();
assert.deepEqual(sent, [["POST", "/update", "f.bin"]]);
shown(/Bad file/);
assert.equal(waits.length, 0);
result = [200, '{"done":"The firmware is installed. The device restarts","code":"installed"}'];
send();
await settle();
shown(/The device restarts/);
await pass();
shown(/The device is back/);

// During a format nobody knows the room of the files.
await open({ files_used: null, files: null });
shown(/FILE SYSTEM used\/free\/total:--/);
// A modem, and a board without files on the server.
await open({ file: "", modem_maker: "N/A", modem: "A7670E", imei: "1", imsi: "2", operator: "<i>", modem_rssi: null, modem_ip: "0.0.0.0", modem_gateway: "0.0.0.0" });
shown(/PPPoS StatusManufacturer:N\/AModel:A7670E.*RSSI:N\/A/);
assert.equal(button("Firmware Update"), undefined);
console.log("About page passed");
process.exit(0);
