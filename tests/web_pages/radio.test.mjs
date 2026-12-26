// web/radio.js: what a modem chosen by hand fills in.
import assert from "node:assert/strict";
import { document, byId, button, type, leave, pick, settle } from "./dom.mjs";

const start = { mode: 1, freq: 433.775, bandwidth: 125, sf: 12, cr: 5, sync: 18, ax25: false, bitrate: 1.2, shaping: 0, encoding: 1,
  power: 10, pa_gain: 0, max_power: 22, chip: 4, truncate: false };
const fsk = [[14.6], [19.5], [29.3]], lora = [[62.5], [125], [250]];
let stored, state = { radio: "off", radio_code: 0, radio_rx_only: false, radio_pending: false };
let board = { pa: "none", output_curve: [] }, radios = 1, dio1 = -1;
const describe = (now) => Object.keys(start).map((key) => ({ key, value: now[key], ...(key === "mode"
  ? { drives: true, options: [[1, "LoRa"], [2, "G3RUH"], [3, "AIS"], [4, "GFSK"]] }
  : key === "bandwidth" ? { options: now.mode === 1 ? lora : fsk } : key === "ax25" || key === "truncate" ? {} : key === "chip" ? { drives: true, options: [[4, "SX1262"], [8, "SX1276"], [9, "SX1278"]] }
  : { min: -1000, max: 1000 }), ...(now[key] === -999 && { issue: "out_of_range" }) }));
globalThis.fetch = async (url, { method, body }) => {
  const path = url.split("/api/v1/")[1], sent = body ? JSON.parse(body).values : {};
  if (method === "PATCH") Object.assign(stored, sent);
  return new Response(JSON.stringify(path === "system" ? { radios: Array(radios).fill(board) } : path === "radio" ? state
    : path === "settings/radio_pins" ? { tag: "1", fields: [{ key: "irq_pin", value: dio1 }] }
    : { tag: "1", saved: true, fields: path.startsWith("settings/radio") ? describe({ ...stored, ...sent }) : [] }));
};
const { default: radio } = await import(process.env.WEB + "/radio.js");
const at = (key) => byId("radio-" + key);
async function open() {
  stored = { ...start };
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  await radio(page);
  await settle();
}
async function choose(mode) { pick(at("mode"), mode); await settle(); }
const shows = (wanted) => { for (const key in wanted) assert.equal(at(key).type === "checkbox" ? at(key).checked : at(key).value, wanted[key], key); };

const hidden = (key) => [...document.body.all()].find((n) => n.className.split(" ")[0] === "field" && [...n.all()].includes(at(key))).hidden;
await open();
await choose(3);
shows({ mode: "3", freq: "161.975", bitrate: "9.6", bandwidth: "14.6", shaping: "2", encoding: "0", ax25: false });
await choose(2);
shows({ freq: "433.275", ax25: true });
assert.ok(hidden("ax25")); // APRS over FSK is always AX.25
await choose(4);
shows({ ax25: true });
assert.ok(hidden("ax25"));
await choose(1);
assert.ok(!hidden("ax25"));
shows({ freq: "433.775", bandwidth: "125", sf: "12", sync: "18" });
assert.deepEqual(stored, start); // only a save stores them

// What the user has entered stays, whatever the modem.
await open();
type(at("freq"), "434.525");
leave(at("freq"));
await settle();
await choose(4);
shows({ freq: "434.525", bitrate: "9.6", bandwidth: "14.6" });
type(at("bitrate"), "4.8");
leave(at("bitrate"));
await choose(2);
shows({ freq: "434.525", bitrate: "4.8" });
// A preset is asked for by name, so it replaces everything it knows.
button("AIS").click();
await settle();
shows({ mode: "3", freq: "161.975", bitrate: "9.6" });
await choose(2);
shows({ freq: "433.275" });
// Undo forgets what was entered.
type(at("freq"), "434.5");
leave(at("freq"));
button("Undo").click();
await settle();
shows({ freq: "433.775" });
await choose(3);
shows({ freq: "161.975" });

// The state of the radio follows the save.
const label = () => [...document.body.all()].find((n) => n.classList.contains("pill")).textContent;
for (const [change, words] of [[{}, "Off"], [{ radio_pending: true }, "Starting"],
  [{ radio: "failed", radio_code: -2 }, "Starting"], [{ radio_pending: false }, "Failed"], [{ radio: "off" }, "Starting"],
  [{ radio: "listening", radio_code: -13, radio_rx_only: true, radio_pending: true }, "Starting"],
  [{ radio_pending: false }, "Receiving only"], [{ radio_code: 0, radio_rx_only: false }, "Receiving"]]) {
  state = { ...state, ...change };
  await open();
  assert.equal(label(), words);
}

// What comes out behind a PA, before a save. The words of the rules are in help.en.js.
const says = (wanted, none = []) => {
  const all = document.body.textContent;
  for (const words of wanted) assert.ok(all.includes(words), words + " | " + all);
  for (const words of none) assert.ok(!all.includes(words), words);
};
const power = async (dBm) => { type(at("power"), String(dBm)); leave(at("power")); await settle(); };
await open();
says(["TX Power (internal PA)"], ["Output after", "first number", "own PA", "1 % of it", "lowered"]);
type(at("pa_gain"), "20"); // an amplifier of the user
leave(at("pa_gain"));
await settle();
says(["Output after external PA: about 22 dBm (160 mW)"], ["maker's table"]);
board = { pa: "fitted", output_curve: [[-9, 3], [0, 14], [22, 33]] };
await open();
says(["Output after external PA: about 23 dBm (200 mW)", "first number", "maker's table"]);
assert.ok(hidden("pa_gain") && hidden("max_power") && !hidden("power"));
await power(22);
says(["about 33 dBm (2 W)"]);
await power(-9);
says(["about 3 dBm (2 mW)"]);
await power(-10);
says(["Output after external PA: not known"]);
assert.ok(hidden("pa_gain"));
start.max_power = -999; // refused, so the user has to see it
await open();
assert.ok(hidden("pa_gain") && !hidden("max_power"));
start.max_power = 22;
board = { pa: "fitted", output_curve: [] };
state = { ...state, radio_power_lowered: true };
await open();
says(["Output after external PA: not known", "lowered"], ["maker's table"]);
assert.ok(!hidden("pa_gain"));
board = { pa: "own", output_curve: [] };
state = { ...state, radio_power_lowered: false, radio_pending: true, radio_held: true, radio_unfit: "bandwidth" };
await open(); // The change waits, so it is pending as long.
assert.equal(label(), "Waiting");
says(["do not fit together: BW.", "sends nothing until"], ["all the same"]);
state = { ...state, radio_held: false };
await open(); // just saved
assert.equal(label(), "Starting");
says([], ["do not fit"]);
state = { ...state, radio_pending: false };
await open();
assert.equal(label(), "Receiving");
says(["do not fit together: BW.", "all the same"], ["sends nothing until"]);
state = { ...state, radio_rx_only: true };
await open();
says(["do not fit together: BW."], ["all the same"]);
state = { ...state, radio_unfit: null, radio_rx_only: false };
start.chip = 4;
await open();
says(["3 to 8 dBm"], ["Output after", "lowered", "1 % of it"]);
await power(20);
says(["3 to 8 dBm"], ["1 % of it"]);
start.chip = 8;
await open();
says([], ["1 % of it"]);
await power(20);
says(["1 % of it"]);
// Truncate Long Frames and its warning: only for an SX127x in an FSK mode without DIO1.
const lineOf = (id) => [...document.body.all()].find((n) => n.className.split(" ")[0] === "field" && [...n.all()].includes(byId(id)));
const warnings = () => [...document.body.all()].filter((n) => n.className === "hint warning" && !n.hidden && n.textContent.includes("at most 64 bytes"))
  .map((n) => n.textContent);
const offered = (wanted, id = "radio-truncate") => assert.equal(lineOf(id).hidden, !wanted, id);
const chip = async (number) => { pick(at("chip"), number); await settle(); };
start.chip = 4;
await open(); // LoRa on an SX1262
offered(false);
assert.deepEqual(warnings(), []);
await choose(2); // FSK, but not an SX127x
offered(false);
assert.deepEqual(warnings(), []);
for (const number of [8, 9]) {
  await chip(number); // the selects count, before a save
  offered(true);
  assert.equal(warnings().length, 1);
  assert.ok(warnings()[0].includes("are not sent") && !warnings()[0].includes("wrong value"));
}
at("truncate").checked = true;
at("truncate").dispatchEvent(new Event("change"));
await settle();
assert.ok(warnings()[0].includes("are cut") && warnings()[0].includes("wrong value") && !warnings()[0].includes("not sent"));
await choose(4);
offered(true);
for (const mode of [1, 3]) {
  await choose(mode);
  offered(false);
  assert.deepEqual(warnings(), []);
}
// With DIO1 radio 1 sends long frames. Radio 2 never does.
Object.assign(start, { chip: 9, mode: 4 });
radios = 2;
for (const [pin, first] of [[-1, true], [3, false]]) {
  dio1 = pin;
  await open();
  offered(first);
  offered(true, "radio2-truncate");
  assert.equal(warnings().length, first ? 2 : 1);
}
console.log("Radio page passed");
process.exit(0);
