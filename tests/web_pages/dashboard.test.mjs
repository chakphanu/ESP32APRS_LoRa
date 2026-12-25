// The dashboard: which parts it shows, the table of the heard stations and one of them.
import assert from "node:assert/strict";
import { document, settle } from "./dom.mjs";

let system = { vpn: true, mqtt: false, modem: false };
const state = { igate: true, digi: false, wx: false, tracker: true, aprs_is: false, aprs_is_rx: true, vpn: true };
const statistics = { radio_rx: 1, packet_rx: 2, packet_tx: 3, rf2inet: 4, inet2rf: 5, digi: 6, drop: 7, error: 8, wifi_rssi: null, heard: 1 };
const device = { uptime: 90061, ram: 100000, ram_size: 300000, files: 1024, files_size: 2048, cpu: 160, cpu_temperature: null, time_zone: -3.5, wifi: 1,
  radios: [{ on: true, mode: 1, frequency: 433.775, bandwidth: 125, sf: 12, cr: 5, bitrate: 9.6, power: 30, pa: "none", output: 30, output_estimate: false, gain: 2 }] };
const base = { killed: false, symbol: "/>", path: "", radio: 1, position: true, ambiguity: 0, distance: 5.04, bearing: 90, count: 1, rssi: -90.5, freq_error: 0 };
let stations = [
  { ...base, row: 0, time: 86400, call: "A" },
  { ...base, row: 1, time: 90000, call: "C", object: "<b>O", killed: true, path: "X*,WIDE1", distance: 12.6, ambiguity: 2, freq_error: -20, symbol: "" },
  { ...base, row: 3, time: 90001, call: "B", path: "TCPIP*,qAC,T2", radio: 0, position: false, distance: null, bearing: null, rssi: null, freq_error: null },
];
let detail = null;
const asked = [], pictures = [], create = document.createElement;
document.createElement = (tag) => { const node = create(tag); if (tag === "img") pictures.push(node); return node; };
globalThis.fetch = async (path) => {
  const name = path.slice(8);
  asked.push(name);
  const answer = { system, state, statistics, dashboard: device, stations: { stations }, gnss: { enabled: false, lat: null }, "device/network": { ssid: "Home <i>" } }[name] ?? detail;
  return new Response(JSON.stringify(answer ?? { error: "gone" }), { status: answer ? 200 : 404 });
};
const page = document.createElement("div");
document.body.replaceChildren(page);
await (await import(process.env.WEB + "/dashboard.js")).default(page);
const wait = async () => { for (let i = 0; i < 8; i++) await settle(); };
await wait();
const all = (tag) => [...page.all()].filter((n) => n.tagName === tag);
const card = (title) => [...page.all()].find((n) => n.className.startsWith("card") && n.firstChild.textContent.startsWith(title));
const values = (title) => [...card(title).all()].filter((n) => n.tagName === "DD").map((n) => n.textContent);
const table = () => all("TR").slice(1).map((row) => row.children.map((cell) => cell.textContent));

assert.deepEqual(all("H2").map((n) => n.textContent), ["Modes Enabled", "Network Status", "STATISTICS", "GPS Info [View]", "Radio Info", "WiFi", "LAST HEARD [RAW]"]);
assert.ok(card("GPS").hidden);
assert.deepEqual([...card("Modes").all()].filter((n) => n.className.startsWith("pill")).map((n) => n.className + n.textContent), ["pill onIGATE", "pill offDIGI", "pill offWX", "pill onTRACKER"]);
assert.deepEqual([...card("Network").all()].filter((n) => n.className.startsWith("pill")).map((n) => n.className + n.textContent), ["pill partAPRS-IS (RX only)", "pill onVPN"]);
assert.deepEqual(values("STATISTICS"), ["1", "2", "3", "4", "5", "6", "7/8"]);
assert.deepEqual(values("Radio Info"), ["433.775 MHz", "LoRa", "125 kHz", "12/5", "+30dBm(1.00W)", "2 dB"]);
assert.deepEqual(all("DT").slice(0, 5).map((n) => n.textContent), ["Up Time", "RAM(KByte)", "SPIFFS(KByte)", "CPU(Mhz)", "CPU.Temp(\u00b0C)"]);
assert.deepEqual(all("DD").slice(0, 5).map((n) => n.textContent), ["1D 01:01:01", "195.3/97.7/293.0used/free/total", "1.0/1.0/2.0used/free/total", "160", "--"]); // The device gives the free RAM.

// The newest first, at the time of the device.
assert.equal(all("TH")[0].textContent, "Time (-3.5)");
assert.deepEqual(table(), [
  ["01d 21:30", "/>", "B", "INET:T2", "-", "1", "-", "-"],
  ["01d 21:30", "-", "<b>O(C)", "DIGI(RF1): X*,WIDE1", "~13km/90\u00b0", "1", "-90.5", "-20"],
  ["01d 20:30", "/>", "A", "RF1: DIRECT", "5.0km/90\u00b0", "1", "-90.5", "-"]]);
// The picture takes the place of its characters when it has arrived.
const [first, second] = pictures;
assert.equal(first.src, "http://aprs.nakhonthai.net/symbols/icons/62-1.png");
first.dispatchEvent(new Event("load"));
assert.deepEqual([table()[0][1], all("IMG").length, table()[2][1]], ["", 1, "/>"]);
second.dispatchEvent(new Event("error"));
assert.equal(all("IMG").length, 1);
const order = () => table().map((row) => row[2]).join(" ");
const head = (name) => all("TH").find((n) => n.textContent.startsWith(name)).children[0];
head("DX").dispatchEvent(new Event("click"));
assert.equal(order(), "A <b>O(C) B");
// A station without the value stays last.
head("DX").dispatchEvent(new Event("click"));
assert.equal(order(), "<b>O(C) A B");
head("Callsign").dispatchEvent(new Event("click"));
assert.equal(order(), "<b>O(C) A B");

// The name of the network only on request. The next answer keeps it.
assert.ok(!asked.includes("device/network") && !page.textContent.includes("Home"));
[...card("WiFi").all()].find((n) => n.tagName === "BUTTON").dispatchEvent(new Event("click"));
await wait();
assert.deepEqual(values("WiFi"), ["AP", "Home <i>", "--"]);

// The list is asked for again only when the device has heard something.
asked.length = 0;
await new Promise((done) => setTimeout(done, 3200));
await wait();
assert.ok(asked.includes("statistics") && !asked.includes("stations"));
statistics.heard = 2;
stations = [];
await new Promise((done) => setTimeout(done, 3100));
await wait();
assert.ok(asked.includes("stations") && !table().length && card("LAST").textContent.includes("Waiting for packets"));

const { showStation } = await import(process.env.WEB + "/heard.js");
const made = document.createElement;
document.createElement = (tag) => Object.assign(made.call(document, tag), tag === "dialog" && { showModal() { this.open = true; }, close() { this.dispatchEvent(new Event("close")); } });
detail = { ...base, parsed: true, row: 0, time: 0, call: "A", types: ["object", "weather"], object: "O", destination: "APRS", lat: -13.75, lon: 100.5, altitude: 0, speed: null, course: null, comment: "<i>",
  weather: [[25.04, "temperature"]], sequence: 3, telemetry_of: "Z", channels: [{ channel: 2, name: "Volt", unit: "V", raw: 199, value: 19.9 }, { channel: 3, name: "", unit: "", raw: 7, value: 7 }], bits: "10000000", snr: -4, freq_error: 5, length: 9, raw: "A>B:<i>" };
await showStation(page, stations[0] || detail, String);
const rows = Object.fromEntries(all("DIALOG")[0].children[1].children[0].children.reduce((list, n, i, nodes) => (i % 2 ? list : [...list, [n.textContent, nodes[i + 1].textContent]]), []));
assert.equal(all("DIALOG")[0].children[0].textContent, "O(A)");
assert.deepEqual([rows.Position, rows.Altitude, rows.Speed, rows.Temperature, rows.Telemetry, rows["A2 Volt"], rows["A3 "], rows["Received by"]],
  ["13.75000\u00b0 S, 100.50000\u00b0 E", "0 m", undefined, "25 \u00b0C", "#3  (Z)", "19.9 V (sent as 199)", "7 ", "RF1, -90.5 dBm, SNR -4, 5 Hz"]);
all("DIALOG")[0].close();
assert.ok(!all("DIALOG").length);
detail = null;
await showStation(page, { ...base, row: 9, call: "A" }, String);
assert.ok(all("DIALOG")[0].textContent.includes("gone"));
// Watts only of what comes out toward the antenna, and that is an estimate behind a PA.
for (const [change, wanted] of [
  [{ pa: "fitted", output: 22.4, output_estimate: true }, ["+10dBm", "about 22 dBm (160 mW)"]], [{ pa: "fitted", output: null }, ["+10dBm", "not known"]],
  [{ pa: "own", output: 33, output_estimate: true }, ["+10dBm", "about 33 dBm (2 W)"]], [{ pa: "own", output: null }, ["+10dBm"]],
  [{ pa: "none", output: 10 }, ["+10dBm(10mW)"]]]) {
  device.radios = [{ ...device.radios[0], power: 10, output_estimate: false, ...change }];
  page.replaceChildren();
  await (await import(process.env.WEB + "/dashboard.js")).default(page);
  await wait();
  assert.deepEqual(values("Radio Info").slice(4, -1), wanted);
  assert.equal(card("Radio Info").textContent.includes("Output after external PA"), wanted.length > 1);
}
// During a format nobody knows the room of the files.
Object.assign(device, { files: null, files_size: null });
page.replaceChildren();
await (await import(process.env.WEB + "/dashboard.js")).default(page);
await wait();
assert.equal(all("DD")[2].textContent, "--");
// A tunnel whose server does not answer is no connection.
Object.assign(state, { aprs_is: true, aprs_is_rx: false, vpn: false, vpn_waits: true });
page.replaceChildren();
await (await import(process.env.WEB + "/dashboard.js")).default(page);
await wait();
assert.deepEqual(card("Network").lamps.map((n) => n.className + n.textContent), ["pill onAPRS-IS", "pill partVPN (connecting)"]);
console.log("Dashboard page passed");
process.exit(0);
