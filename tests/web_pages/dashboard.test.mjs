// The dashboard: which parts it shows, the table of the heard stations and one of them.
import assert from "node:assert/strict";
import { document, settle } from "./dom.mjs";

let system = { vpn: true, mqtt: false, modem: false };
const state = { igate: true, digi: false, wx: false, tracker: true, aprs_is: false, aprs_is_rx: true, vpn: true };
const statistics = { radio_rx: 1, packet_rx: 2, packet_tx: 3, rf2inet: 4, inet2rf: 5, digi: 6, drop: 7, error: 8, wifi_rssi: null, heard: 1,
  radios: [{ rx_airtime: 12345, crc_errors: 2 }] };
const device = { uptime: 90061, ram: 100000, ram_size: 300000, files: 1024, files_size: 2048, cpu: 160, cpu_temperature: null, time_zone: -3.5, wifi: 1,
  radios: [{ on: true, mode: 1, frequency: 433.775, bandwidth: 125, sf: 12, cr: 5, bitrate: 9.6, power: 30, pa: "none", output: 30, output_estimate: false, gain: 2 }] };
const base = { killed: false, symbol: "/>", path: "", radio: 1, position: true, ambiguity: 0, distance: 5.04, bearing: 90, count: 1, rssi: -90.5, freq_error: 0,
  snr: -4.5, airtime: 1810, coding_rate: 5 };
let stations = [
  { ...base, row: 0, time: 86400, call: "A" },
  { ...base, row: 1, time: 90000, call: "C", object: "<b>O", killed: true, path: "X*,WIDE1", distance: 12.6, ambiguity: 2, freq_error: -20, symbol: "", snr: 7.2, airtime: null, coding_rate: null },
  { ...base, row: 3, time: 90001, call: "B", path: "TCPIP*,qAC,T2", radio: 0, position: false, distance: null, bearing: null, rssi: null, freq_error: null, snr: null, airtime: null, coding_rate: null },
];
let detail = null;
const asked = [];
let weather = { enabled: true, old: [] };
let sensors = [];
globalThis.fetch = async (path) => {
  const name = path.slice(8);
  asked.push(name);
  const answer = { system, state, statistics, dashboard: device, stations: { stations }, gnss: { enabled: false, lat: null }, "device/network": { ssid: "Home <i>" }, weather, sensors: { sensors } }[name] ?? detail;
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

assert.deepEqual(all("H2").map((n) => n.textContent), ["Modes Enabled", "Network Status", "STATISTICS", "GPS Info [View]", "Radio Info", "WiFi", "Sensors [View]", "LAST HEARD [RAW]"]);
assert.ok(card("Sensors").hidden, "no sensor in use");
assert.ok(card("GPS").hidden);
// A board without a battery: nothing about one, and no question about it.
const tiles = () => [...page.all()].find((n) => n.className === "tiles").children.map((n) => n.children.map((c) => c.textContent));
const readings = (title) => [...card(title).all()].filter((n) => n.tagName === "DD")
  .map((n) => [n.parent.children[0].textContent, n.textContent, n.className]);
const power = () => (card("Power") && !card("Power").hidden ? readings("Power") : []);
assert.ok(!card("Power") && !asked.includes("weather"));
assert.deepEqual([...card("Modes").all()].filter((n) => n.className.startsWith("pill")).map((n) => n.className + n.textContent), ["pill onIGATE", "pill offDIGI", "pill offWX", "pill onTRACKER"]);
assert.deepEqual([...card("Network").all()].filter((n) => n.className.startsWith("pill")).map((n) => n.className + n.textContent), ["pill partAPRS-IS (RX only)", "pill onVPN"]);
assert.deepEqual(values("STATISTICS"), ["1", "2", "3", "4", "5", "6", "7/8"]);
assert.deepEqual(values("Radio Info"), ["433.775 MHz", "LoRa", "125 kHz", "12/5", "+30dBm(1.00W)", "2 dB", "12.3 s (0.34%)", "2"]);
assert.deepEqual(all("DT").slice(0, 5).map((n) => n.textContent), ["Up Time", "RAM(KByte)", "SPIFFS(KByte)", "CPU(Mhz)", "CPU.Temp(\u00b0C)"]);
assert.deepEqual(all("DD").slice(0, 5).map((n) => n.textContent), ["1D 01:01:01", "195.3/97.7/293.0used/free/total", "1.0/1.0/2.0used/free/total", "160", "--"]); // The device gives the free RAM.

// The newest first, at the time of the device.
assert.equal(all("TH")[0].textContent, "Time (-3.5)");
assert.deepEqual(table(), [
  ["01d 21:30", "", "B", "INET:T2", "-", "1", "-", "-", "-", "-"],
  ["01d 21:30", "-", "<b>O(C)", "DIGI(RF1): X*,WIDE1", "~13km/90\u00b0", "1", "-90.5", "7.2", "-20", "--"],
  ["01d 20:30", "", "A", "RF1: DIRECT", "5.0km/90\u00b0", "1", "-90.5", "-4.5", "0", "1.81"]]);
// A symbol is a cell of the sheet of the device: nothing is loaded from another site.
const { symbolIcon } = await import("../../web/heard.js");
const icons = () => all("SPAN").filter((n) => n.className === "symbol");
assert.deepEqual([icons().length, all("IMG").length], [2, 0]);
assert.deepEqual([icons()[0].getAttribute("aria-label"), icons()[0].style.backgroundPosition], ["/>", "-312px -24px"]);
// 16 columns of 24 px, the primary table above the alternate one. An overlay is of the latter.
assert.deepEqual(["/!", "/0", "\\>", "N#", "/~"].map((s) => symbolIcon(s).style.backgroundPosition),
  ["0px 0px", "-360px 0px", "-312px -168px", "-48px -144px", "-312px -120px"]);
assert.deepEqual(["", "x>", "/", "/ "].map((s) => symbolIcon(s)), ["-", "-", "-", "-"]);
const order = () => table().map((row) => row[2]).join(" ");
const head = (name) => all("TH").find((n) => n.textContent.startsWith(name)).children[0];
head("DX").dispatchEvent(new Event("click"));
assert.equal(order(), "A <b>O(C) B");
// A station without the value stays last.
head("DX").dispatchEvent(new Event("click"));
assert.equal(order(), "<b>O(C) A B");
head("Callsign").dispatchEvent(new Event("click"));
assert.equal(order(), "<b>O(C) A B");
// SNR and airtime sort like the other values.
head("SNR").dispatchEvent(new Event("click"));
assert.equal(order(), "A <b>O(C) B");
head("SNR").dispatchEvent(new Event("click"));
assert.equal(order(), "<b>O(C) A B");
head("Airtime").dispatchEvent(new Event("click"));
assert.equal(order().split(" ")[0], "A");

// LAST HEARD takes the room of the side column, and the browser remembers it.
const board = () => [...page.all()].find((n) => n.className.split(" ").includes("board"));
const fold = () => [...page.all()].find((n) => n.className === "fold");
const folded = () => [board().classList.contains("folded"), fold().title, localStorage.side];
assert.equal(card("LAST HEARD").children[1], fold());
assert.deepEqual(folded(), [false, "Hide side panel", ""]);
fold().dispatchEvent(new Event("click"));
assert.deepEqual(folded(), [true, "Show side panel", "folded"]);
page.replaceChildren();
await (await import(process.env.WEB + "/dashboard.js")).default(page);
await wait();
assert.deepEqual(folded(), [true, "Show side panel", "folded"]);
fold().dispatchEvent(new Event("click"));
assert.deepEqual(folded(), [false, "Hide side panel", ""]);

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
// The counters of the radios follow while the page is open. Unknown is never 0.
statistics.radios = [{ rx_airtime: null, crc_errors: 3 }];
stations = [];
await new Promise((done) => setTimeout(done, 3100));
await wait();
assert.ok(asked.includes("stations") && !table().length && card("LAST").textContent.includes("Waiting for packets"));
assert.deepEqual(values("Radio Info").slice(-2), ["--", "3"]);

const { showStation } = await import(process.env.WEB + "/heard.js");
const made = document.createElement;
document.createElement = (tag) => Object.assign(made.call(document, tag), tag === "dialog" && { showModal() { this.open = true; }, close() { this.dispatchEvent(new Event("close")); } });
detail = { ...base, parsed: true, row: 0, time: 0, call: "A", types: ["object", "weather"], object: "O", destination: "APRS", lat: -13.75, lon: 100.5, altitude: 0, speed: null, course: null, comment: "<i>",
  packet_type: 9, weather: [[25.04, "temperature"]], sequence: 3, telemetry_of: "Z", channels: [{ channel: 2, name: "Volt", unit: "V", raw: 199, value: 19.9 }, { channel: 3, name: "", unit: "", raw: 7, value: 7 }], bits: "10000000", snr: -4, freq_error: 5, length: 9, raw: "A>B:<i>" };
await showStation(page, { ...detail, count: 0 }, String);
const rows = Object.fromEntries(all("DIALOG")[0].children[1].children[0].children.reduce((list, n, i, nodes) => (i % 2 ? list : [...list, [n.textContent, nodes[i + 1].textContent]]), []));
assert.equal(all("DIALOG")[0].children[0].textContent, "O(A)");
assert.equal(rows.PACKET, "1");
assert.deepEqual([rows.Position, rows.Altitude, rows.Speed, rows.Temperature, rows.Telemetry, rows["A2 Volt"], rows["A3 "], rows["Received by"], rows.Airtime, rows["Coding Rate"]],
  ["13.75000\u00b0 S, 100.50000\u00b0 E", "0 m", undefined, "25 \u00b0C", "#3  (Z)", "19.9 V (sent as 199)", "7 ", "RF1, -90.5 dBm, SNR -4, 5 Hz", "1.81 s", "4/5"]);
// Without statistics of the station there is nothing about them, and no word about digipeaters.
const drawn = (tag) => [...all("DIALOG")[0].all()].filter((n) => n.tagName === tag);
const said = (words) => all("DIALOG")[0].textContent.includes(words);
assert.ok(!said("Signal statistics") && !said("digipeater") && said("taken to be ours"));
all("DIALOG")[0].close();
const popup = async (change) => {
  detail = { ...detail, ...change };
  await showStation(page, detail, (t) => "T" + t);
  const nodes = drawn("DT");
  return Object.fromEntries(nodes.map((n) => [n.textContent, n.parent.children[n.parent.children.indexOf(n) + 1].textContent]));
};
let seen = await popup({ signal: { direct: 2, digipeated: 1, airtime: 5460, rssi_min: -110, rssi_avg: -105.2, rssi_max: -100.5, snr_min: -5, snr_avg: 1.1, snr_max: 7.2 } });
assert.deepEqual([seen["Direct / digipeated"], seen["RSSI min / avg / max"], seen["SNR min / avg / max"], seen["Total airtime"]],
  ["2 / 1", "-110 / -105.2 / -100.5 dBm", "-5 / 1.1 / 7.2 dB", "5.5 s"]);
assert.ok(said("that of the digipeater") && said("taken to be ours"));
all("DIALOG")[0].close();
// Only digipeated frames, no SNR and nothing about airtime.
seen = await popup({ airtime: null, coding_rate: null, snr: null, freq_error: null,
  signal: { direct: 0, digipeated: 1, airtime: null, rssi_min: null, rssi_avg: null, rssi_max: null, snr_min: null, snr_avg: null, snr_max: null } });
assert.deepEqual([seen["RSSI min / avg / max"], seen["SNR min / avg / max"], seen["Total airtime"], seen.Airtime, seen["Coding Rate"], seen["Received by"]],
  ["--", "--", "--", "--", "--", "RF1, -90.5 dBm, SNR --"]);
assert.ok(!said("taken to be ours") && said("that of the digipeater"));
all("DIALOG")[0].close();
// The Internet has no signal.
seen = await popup({ radio: 0, rssi: null, signal: undefined });
assert.deepEqual([seen["Received by"], seen.Airtime, seen["Coding Rate"]], ["INET", undefined, undefined]);
all("DIALOG")[0].close();
assert.ok(!all("DIALOG").length);

// A reused slot must not open a different station, object, radio, or packet type.
const selected = detail;
for (const replacement of [{ call: "B" }, { object: "P" }, { radio: 2 }, { packet_type: 64 }]) {
  detail = { ...selected, ...replacement, raw: "replacement packet" };
  await showStation(page, selected, String);
  assert.equal(all("DIALOG")[0].children[0].textContent, "O(A)");
  assert.match(all("DIALOG")[0].textContent, /This packet is no longer there/);
  assert.equal(all("PRE").length, 0);
  all("DIALOG")[0].close();
}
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
  assert.deepEqual(values("Radio Info").slice(4, -3), wanted);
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
// The battery, only of a board that has one.
system = { ...system, battery: true };
const onBoard = async (dashboard, bound) => {
  Object.assign(device, { battery: undefined, battery_percent: undefined }, dashboard);
  weather = { enabled: false, old: [], ...bound };
  page.replaceChildren();
  await (await import(process.env.WEB + "/dashboard.js")).default(page);
  await wait();
  return power();
};
assert.deepEqual(await onBoard({}, {}), []);
// What the board measures itself, with the percent of a gauge.
assert.deepEqual(await onBoard({ battery: 3.987, battery_percent: 76 }, {}), [["VBat(V)", "3.99", ""], ["Batt(%)", "76", ""]]);
assert.deepEqual(await onBoard({ battery: 3.987, battery_percent: 0 }, {}), [["VBat(V)", "3.99", ""], ["Batt(%)", "0", ""]]);
// The rows that are bound on the page Weather, also with weather off.
assert.deepEqual(await onBoard({}, { battery_volt: 13.068, battery_current: 0.0901, solar_volt: null }),
  [["VBat(V)", "13.07", ""], ["IBat(A)", "0.090", ""], ["VSolar(V)", "--", ""]]);
// The system tiles are of the device alone.
assert.deepEqual(tiles().map(([name]) => name), ["Up Time", "RAM(KByte)", "SPIFFS(KByte)", "CPU(Mhz)", "CPU.Temp(\u00b0C)"]);
// A bound row is the word of the user: it wins over the board, also without a value.
assert.deepEqual(await onBoard({ battery: 3.987 }, { battery_volt: 12.5 }), [["VBat(V)", "12.50", ""]]);
assert.deepEqual(await onBoard({ battery: 3.987 }, { battery_volt: null }), [["VBat(V)", "--", ""]]);
// An old value is marked, and a current may flow the other way.
assert.deepEqual(await onBoard({}, { battery_current: -0.25, solar_volt: 18.4, old: ["battery_current"] }),
  [["IBat(A)", "-0.250, old", "old"], ["VSolar(V)", "18.40", ""]]);
// The sensors in use. A row that the card of the battery shows is not shown twice.
const row = (name, value, more) => ({ enabled: true, name, unit: "V", digits: 2, value, old: false, unlikely: false, ...more });
sensors = [row("Temp", 31.24, { unit: "C", digits: 1 }), row("Off", 1, { enabled: false }), row("", null, { old: true }),
  row("VBAT", 13.07), row("Gas", 9000, { unit: "", digits: 0, unlikely: true })];
const bound = { battery_volt: 13.07, energy_rows: [4] };
await onBoard({}, bound);
assert.ok(!card("Sensors").hidden);
assert.deepEqual(readings("Sensors"), [["Temp", "31.2 C", ""], ["SENSOR#3", "--, old", "old"], ["Gas", "9000, out of range", ""]]);
assert.deepEqual(all("H2").map((n) => n.textContent).slice(-3), ["Power", "Sensors [View]", "LAST HEARD [RAW]"]);
system = { ...system, battery: false };
await onBoard({}, bound);
assert.ok(!card("Power"));
assert.deepEqual(readings("Sensors").map(([name]) => name), ["Temp", "SENSOR#3", "VBAT", "Gas"]);
console.log("Dashboard page passed");
process.exit(0);
