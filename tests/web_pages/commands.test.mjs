// web/commands.js: what the page offers, and that nothing is confirmed by itself.
import assert from "node:assert/strict";
import { document, byId, button, type, pick, settle } from "./dom.mjs";

let device = { device: "0000A1B2C3D4", mode: "off", factory_password: true, key: "none", key_id: "", used: 0, total: 0, next_batch: "000",
  trial: "idle", trial_batch: "000", seconds_left: 0 };
let sending = { state: "empty", batch: "000", to: "", parts: 0, left: 0, requests: 0, sent: 0, seconds: 0, answer: "", may_confirm: false };
let posts = [], problem = "";
globalThis.fetch = async (url, { method, body }) => {
  if (method === "POST") {
    posts.push([url.replace("/api/v1/commands/", ""), JSON.parse(body)]);
    return new Response(JSON.stringify(problem ? { error: problem, code: problem.split(" ")[0], ...(problem.includes(" ") && { line: +problem.split(" ")[1] }) } : {}), { status: problem ? 422 : 200 });
  }
  return new Response(JSON.stringify(url.endsWith("sending") ? sending : device));
};
// The polls follow each other at once, so a test sees the next answer.
const realTimeout = setTimeout;
globalThis.setTimeout = (run, ms) => realTimeout(run, ms > 100 ? 1 : ms);
const wait = async () => { for (let i = 0; i < 6; i++) await settle(); };

const page = document.createElement("div");
document.body.replaceChildren(page);
(await import(process.env.WEB + "/commands.js")).default(page);
await wait();
const hiddenAbove = (node) => { for (; node; node = node.parent) if (node.hidden) return true; return false; };
const seen = (words) => [...page.all()].some((n) => !n.children.length && words.test(n.textContent) && !hiddenAbove(n));

// The factory password: neither a key nor another mode.
assert.ok(seen(/0000A1B2C3D4/) && seen(/None yet/) && seen(/web password of your own/));
assert.ok(button("Store the key").disabled && byId("commands-mode").disabled);
device = { ...device, factory_password: false, key: "ready", key_id: "0a1b2c3d", used: 10, total: 1024, next_batch: "00A" };
await wait();
assert.ok(seen(/0a1b2c3d/) && seen(/^10 \/ 1024$/) && seen(/^00A$/) && !seen(/web password of your own/));
type(byId("commands-key"), "  SAT1:abc \n");
button("Store the key").click();
await wait();
assert.deepEqual(posts.pop(), ["key", { key: "SAT1:abc" }]);
assert.equal(byId("commands-key").value, "");
// A private key stays in the browser, wherever it is pasted. The input makes one line of it.
const secret = '{ "height": 10, "id": "0a1b", "seed": "' + "5e".repeat(24) + '", "next": 0 }';
for (const [id, label] of [["commands-key", "Store the key"], ["commands-batch", "Send"]]) {
  for (const pasted of [secret, "SAT1:abc " + secret, "5e".repeat(24)]) {
    type(byId(id), pasted);
    button(label).click();
    await wait();
    assert.ok(!posts.length && byId(id).value === "" && seen(/This is a private key.*make a new key/), id + pasted);
  }
}
type(byId("commands-key"), "abc");
button("Store the key").click();
await wait();
assert.ok(!posts.length && seen(/not the line that signed_at.py export prints/));
// A refusal leaves the mode as it was and says why.
const mode = byId("commands-mode");
assert.deepEqual([...mode.options].map((o) => o.textContent), ["Off", "Require signed", "Insecure (no identity check)"]);
problem = "on_trial";
pick(mode, "signed");
document.body.focus();
await wait();
assert.deepEqual(posts.pop(), ["mode", { mode: "signed" }]);
assert.ok(mode.value === "off" && seen(/New settings are on trial/));
problem = "";
// Insecure says first what it means. Without a yes nothing is sent.
let asked = [], yes = false;
globalThis.confirm = (words) => { asked.push(words); return yes; };
device = { ...device, mode: "signed" };
pick(mode, "signed");
await wait();
assert.deepEqual([posts.pop(), asked], [["mode", { mode: "signed" }], []]);
pick(mode, "insecure");
await wait();
assert.ok(!posts.length && mode.value === "signed" && asked.length === 1);
assert.match(asked[0], /Any station, by RF or through APRS-IS, can then change and restart this device.*call signs can be faked/s);
yes = true;
device = { ...device, mode: "insecure" };
pick(mode, "insecure");
await wait();
assert.deepEqual(posts.pop(), ["mode", { mode: "insecure", agreed: true }]);
assert.ok(mode.value === "insecure" && asked.length === 2);
// Strangers may have changed settings, and the save has kept them.
assert.ok(!seen(/look through the pages/));
pick(mode, "off");
await wait();
assert.deepEqual(posts.pop(), ["mode", { mode: "off" }]);
assert.ok(seen(/^Saved, with all settings.*Other stations may have changed.*look through the pages/));
device = { ...device, mode: "off" };
await wait();
pick(mode, "signed");
await wait();
assert.ok(posts.pop() && !seen(/look through the pages/));
device = { ...device, mode: "insecure" };
document.body.focus();
await wait();
// With the factory password it can still be switched off.
device = { ...device, factory_password: true };
document.body.focus();
await wait();
assert.ok(!mode.disabled && mode.value === "insecure");
device = { ...device, factory_password: false };
device = { ...device, trial: "on_trial", trial_batch: "009", seconds_left: 541 };
await wait();
assert.ok(seen(/Batch 009: .*Nothing can be saved.* 10 min/));
// The owner does not have to wait for one of a stranger.
device = { ...device, trial_batch: "AT!3" };
await wait();
assert.ok(seen(/^AT!3: .*Choose Off, or save anything.*at once.* 10 min/) && !seen(/Nothing can be saved/));
device = { ...device, trial: "restarting", seconds_left: 0 };
await wait();
assert.ok(seen(/^AT!3: The device restarts/));
device = { ...device, trial: "on_trial", trial_batch: "009", seconds_left: 541 };
await wait();

// A batch goes out as it was pasted.
const pasted = 'N0CALL-7>APE32L::N0CALL-10:#00Aa"\\<b>\nnext';
type(byId("commands-batch"), pasted);
pick(byId("commands-pace"), 2000);
problem = "not_a_part 2";
button("Send").click();
await wait();
assert.deepEqual(posts.pop(), ["send", { batch: pasted, to: "", pace: 2000 }]);
assert.ok(seen(/^Line 2: This is not a line/));
problem = "";
sending = { state: "sending", batch: "00A", to: "N0CALL-10", parts: 20, left: 15, requests: 1, sent: 6, seconds: 60, answer: "", may_confirm: false };
await wait();
assert.ok(button("Send").disabled && !button("Stop").disabled && seen(/6 messages sent, 1 requests/));
assert.ok([...page.all()].some((n) => n.style.width === "25%"));

// The answer is text from the air. The confirmation appears after the change only.
sending = { ...sending, state: "answered", left: 0, answer: "TRIAL, CONFIRM WITHIN 10 MIN" };
await wait();
assert.ok(hiddenAbove(byId("commands-confirm")) && seen(/^TRIAL, CONFIRM/));
sending = { ...sending, answer: "1/1 <img src=x>", may_confirm: true };
await wait();
assert.ok(seen(/^1\/1 <img src=x>$/) && ![...page.all()].some((n) => n.tagName === "IMG"));
const keep = button("Keep the new settings");
assert.ok(!hiddenAbove(keep) && keep.disabled && seen(/Anybody can fake the answer/));
type(byId("commands-confirm"), secret);
pick(byId("commands-heard"), true);
keep.click();
await wait();
assert.ok(!posts.length && byId("commands-confirm").value === "" && keep.disabled);
type(byId("commands-confirm"), "#00A!secret");
keep.click();
await wait();
assert.equal(posts.length, 0);
pick(byId("commands-heard"), true);
await wait();
assert.ok(!keep.disabled);
// Another batch needs to be heard again.
sending = { ...sending, batch: "00B" };
await wait();
assert.ok(keep.disabled && !byId("commands-heard").checked);
pick(byId("commands-heard"), true);
keep.click();
await wait();
assert.deepEqual(posts.pop(), ["confirm", { line: "#00A!secret" }]);
assert.ok(keep.disabled && !byId("commands-heard").checked);
console.log("Signed commands page passed");
process.exit(0);
