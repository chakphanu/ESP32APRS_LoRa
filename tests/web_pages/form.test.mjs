// web/form.js with a device that answers when the test lets it.
import assert from "node:assert/strict";
import { document, byId, button, type, commit, leave, pick, submit, settle } from "./dom.mjs";
const { settingsForm } = await import(process.env.WEB + "/form.js");

// A device with one group. The limits of freq follow the offset, those of sf the mode.
let stored, version, sent, hold, saved;
const device = () => {
  stored = { mode: 1, chip: 4, freq: 433.775, freq_offset: 0, preamble: 8, sync: 18, sf: 12, power: 10 };
  version = 1;
  sent = [];
  hold = null;
  saved = true;
};
function describe(values) {
  const range = (key, min, max, more) => ({
    key, value: values[key], min, max, ...more, ...(values[key] >= min && values[key] <= max ? {} : { issue: "out_of_range" }) });
  return [
    { key: "chip", value: values.chip, drives: true, options: [[4, "SX1262"], [9, "SX1278"]] },
    { key: "mode", value: values.mode, drives: true, options: [[1, "LoRa"], [3, "AIS"]] },
    range("freq", 150 + values.freq_offset / 1e6, 960 + values.freq_offset / 1e6, { unit: "MHz" }),
    range("freq_offset", -1e6, 1e6, { unit: "Hz", drives: true, step: 1 }),
    range("preamble", 5, 65535, { step: 1, advanced: true }),
    range("sync", 0, 255, { hex: true, step: 1 }),
    range("sf", 6, 12, { step: 1, ...(values.mode === 1 ? {} : { active: false }) }),
    values.chip === 9 ? { key: "power", value: values.power, options: [[10], [17], [20]], ...([10, 17, 20].includes(values.power) ? {} : { issue: "not_an_option" }) }
      : range("power", -9, 22, { step: 1 }),
  ];
}
globalThis.fetch = async (url, { method, headers, body }) => {
  sent.push([method, url.split("settings/")[1], body && JSON.parse(body).values, headers["If-Match"]]);
  // The device has taken the request; its answer may take long.
  let status = 200, answer;
  const now = { ...stored, ...(body ? JSON.parse(body).values : {}) }, tag = () => String(version);
  if (method !== "PATCH") answer = { tag: tag(), fields: describe(now) };
  else if (headers["If-Match"] !== `"${version}"`) [status, answer] = [412, { tag: tag(), error: "changed elsewhere", fields: describe(stored) }];
  else if (describe(now).some((field) => field.issue && field.key in JSON.parse(body).values))
    [status, answer] = [422, { tag: tag(), error: "refused", fields: describe(now) }];
  else {
    stored = now;
    version++;
    answer = { tag: tag(), saved, fields: describe(now) };
  }
  const words = JSON.stringify(answer);
  if (hold) await hold;
  return new Response(words, { status });
};
const slow = () => { let go; hold = new Promise((done) => { go = done; }); return async () => { hold = null; go(); await settle(); }; };

const at = (key) => byId("radio-" + key);
const row = (key) => { let node = at(key); while (!node.classList.contains("field")) node = node.parent; return node; };
const status = () => [...document.body.all()].find((n) => n.getAttribute("role") === "status").textContent;
async function open(options) {
  device();
  const form = settingsForm("radio", "Radio", options);
  document.body.replaceChildren(form.node);
  await settle();
  return form;
}
async function save(node) { submit(node); await settle(); }

// The answer to a check comes while the user types the next value.
{
  await open();
  type(at("freq_offset"), "500");
  leave(at("freq_offset"));
  const answer = slow(), freq = at("freq");
  await settle();
  for (const words of ["4", "43", "434"]) type(freq, words);
  await answer();
  assert.equal(at("freq"), freq, "the control in use stays");
  assert.equal(freq.value, "434");
  for (const words of ["434.", "434.5", "434.52", "434.525"]) type(freq, words);
  leave(freq);
  await settle();
  assert.equal(freq.value, "434.525");
  assert.equal(freq.max, 960.0005, "the new limits come when the field is left");
  await save(freq);
  assert.deepEqual(sent.at(-1).slice(0, 3), ["PATCH", "radio", { freq_offset: 500, freq: 434.525 }]);
  assert.equal(stored.freq, 434.525);
  assert.equal(status(), "Saved");
}
// Typed text is kept also when the focus is lost without a change event.
{
  await open();
  type(at("freq"), "434.5");
  document.activeElement = document.body;
  pick(at("mode"), 3);
  await settle();
  assert.equal(at("freq").value, "434.5");
}
// Limits that arrive for a focused control wait, and an unchanged field follows the device.
{
  await open();
  const answer = slow();
  pick(at("chip"), 9);
  at("power").focus();
  await settle();
  await answer();
  assert.equal(at("power").type, "number");
  document.body.focus();
  await settle();
  assert.equal(at("power").tagName, "SELECT");
  assert.deepEqual(at("power").options.map((o) => o.textContent), ["10", "17", "20"]);
}
// Hidden rows, and a refused value that stays visible.
{
  await open();
  pick(at("mode"), 3);
  await settle();
  assert.ok(row("sf").hidden && !row("freq").hidden);
  type(at("power"), "19");
  leave(at("power"));
  pick(at("chip"), 9);
  await settle();
  assert.equal(at("power").value, "19");
  assert.deepEqual(at("power").options.map((o) => o.textContent), ["19 (!)", "10", "17", "20"]);
  assert.ok(row("power").classList.contains("refused") && row("power").textContent.includes("Not possible"));
  // A screen reader finds the reason and the help from the control.
  assert.equal(at("power").ariaInvalid, "true");
  const words = at("power").getAttribute("aria-describedby").split(" ").map((id) => byId(id).textContent);
  assert.ok(words.at(-1).includes("Not possible"));
  assert.ok(at("freq").getAttribute("aria-describedby").split(" ").every(byId) && !at("freq").ariaInvalid);
  await save(at("power"));
  assert.equal(status(), "refused");
  assert.equal(stored.power, 10);
  pick(at("power"), 17);
  assert.ok(!row("power").classList.contains("refused") && !at("power").ariaInvalid);
  await save(at("power"));
  assert.deepEqual(stored, { ...stored, power: 17, chip: 9, mode: 3 });
}
// An error in the closed part opens it. Undo brings back what is stored.
{
  await open();
  const closed = [...document.body.all()].find((n) => n.tagName === "DETAILS");
  assert.ok(!closed.open);
  type(at("preamble"), "2");
  leave(at("preamble"));
  await save(at("preamble"));
  assert.ok(closed.open && row("preamble").classList.contains("refused"));
  type(at("sync"), "0x34");
  leave(at("sync"));
  assert.ok(row("sync").textContent.includes("= 52"));
  button("Undo").click();
  await settle();
  assert.equal(at("preamble").value, "8");
  assert.equal(at("sync").value, "0x12");
  assert.ok(button("Apply Change").disabled && button("Undo").disabled && !row("preamble").classList.contains("refused"));
}
// A refusal belongs to the value that was sent, not to the one typed since.
{
  await open();
  type(at("preamble"), "2");
  commit(at("preamble"));
  await save(at("preamble"));
  assert.ok(row("preamble").classList.contains("refused"));
  type(at("preamble"), "9");
  leave(at("preamble"));
  await settle();
  assert.ok(!row("preamble").classList.contains("refused"));
  stored.power = 19;
  button("Undo").click();
  await settle();
  pick(at("chip"), 9);
  const answer = slow();
  await settle();
  pick(at("power"), 17);
  await answer();
  assert.ok(!row("power").classList.contains("refused"));
}
// Checking limits must not acknowledge a concurrent edit to the same field.
{
  await open();
  type(at("freq"), "434.5");
  leave(at("freq"));
  stored.freq = 435.5;
  version++;
  type(at("freq_offset"), "500");
  leave(at("freq_offset"));
  await settle();
  assert.equal(sent.at(-1)[1], "radio/check");
  await save(at("freq"));
  assert.deepEqual(sent.at(-1), ["PATCH", "radio", { freq: 434.5, freq_offset: 500 }, '"1"']);
  assert.equal(status(), "changed elsewhere");
  assert.equal(stored.freq, 435.5);
  assert.equal(at("freq").value, "434.5");
  await save(at("freq"));
  assert.equal(sent.at(-1)[3], '"2"');
  assert.equal(stored.freq, 434.5);
}
// Somebody else saved first: nothing is lost on either side.
{
  await open();
  stored.sf = 9;
  version++;
  type(at("preamble"), "10");
  leave(at("preamble"));
  await save(at("preamble"));
  assert.deepEqual(sent.at(-1), ["PATCH", "radio", { preamble: 10 }, '"1"']);
  assert.equal(status(), "changed elsewhere");
  assert.equal(at("sf").value, "9");
  assert.equal(at("preamble").value, "10");
  assert.ok(!button("Apply Change").disabled);
  await save(at("preamble"));
  assert.deepEqual([stored.sf, stored.preamble], [9, 10]);
}
// A change made during a save stays, and is saved by the next one.
{
  await open();
  type(at("preamble"), "9");
  leave(at("preamble"));
  const answer = slow();
  submit(at("preamble"));
  await settle();
  type(at("sync"), "0x34");
  leave(at("sync"));
  type(at("power"), "99");
  assert.ok(button("Apply Change").disabled && button("Undo").disabled);
  submit(at("sync"));
  await answer();
  assert.equal(sent.filter(([method]) => method === "PATCH").length, 1);
  assert.equal(stored.preamble, 9);
  assert.equal(at("sync").value, "0x34");
  assert.equal(at("power").value, "99");
  assert.equal(status(), "Saved, except what you changed meanwhile.");
  assert.ok(!button("Apply Change").disabled);
  await save(at("sync"));
  assert.deepEqual(sent.at(-1), ["PATCH", "radio", { sync: 52 }, '"2"']);
  assert.equal(status(), "Saved");
  assert.ok(button("Apply Change").disabled);
}
// The same field again during its own save.
{
  await open();
  type(at("preamble"), "9");
  leave(at("preamble"));
  const answer = slow();
  submit(at("preamble"));
  await settle();
  type(at("preamble"), "10");
  leave(at("preamble"));
  await answer();
  assert.equal(at("preamble").value, "10");
  await save(at("preamble"));
  assert.equal(stored.preamble, 10);
}
// An update that reached RAM only can be retried with the new device tag.
{
  const { hasChanges } = await import(process.env.WEB + "/core.js");
  await open();
  type(at("freq"), "434.5");
  leave(at("freq"));
  saved = false;
  await save(at("freq"));
  assert.equal(stored.freq, 434.5);
  assert.match(status(), /Save again/);
  assert.ok(hasChanges() && !button("Apply Change").disabled);
  saved = true;
  await save(at("freq"));
  assert.deepEqual(sent.at(-1), ["PATCH", "radio", { freq: 434.5 }, '"2"']);
  assert.equal(status(), "Saved");
  assert.ok(!hasChanges() && button("Apply Change").disabled);
}
// A device that does not answer keeps the edits.
{
  await open();
  type(at("preamble"), "9");
  leave(at("preamble"));
  const answers = globalThis.fetch;
  globalThis.fetch = async () => { throw new Error("no network"); };
  await save(at("preamble"));
  globalThis.fetch = answers;
  assert.match(status(), /The device does not answer/);
  assert.equal(at("preamble").value, "9");
  await save(at("preamble"));
  assert.equal(stored.preamble, 9);
}
// A switch with two words is a choice, and still sends true or false.
{
  const sent = [];
  globalThis.fetch = async (url, { method, body }) => {
    const on = body ? JSON.parse(body).values.power_high : false;
    if (method === "PATCH") sent.push(JSON.parse(body).values);
    return new Response(JSON.stringify({ tag: "1", saved: true, fields: [{ key: "power_high", value: on }] }));
  };
  document.body.replaceChildren(settingsForm("power", "x").node);
  await settle();
  const node = byId("power-power_high");
  assert.deepEqual([node.value, ...node.options.map((o) => o.textContent)], ["0", "LOW", "HIGH"]);
  pick(node, 1);
  submit(node);
  await settle();
  assert.deepEqual([sent, node.value], [[{ power_high: true }], "1"]);
}
console.log("Settings form passed");
