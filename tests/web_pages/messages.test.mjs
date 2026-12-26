// The chat: the table, the hint for a long text, and sending.
import assert from "node:assert/strict";
import { document, byId, button, submit, settle } from "./dom.mjs";

const asked = [];
let encrypted = false, factory = false, version = 1, refuse = "", sent = null;
let saveResult = { saved: true };
const at = Math.floor(Date.now() / 1000);
const chat = [
  { time: at - 90000, call: "N0CALL-1", text: "<b>one</b>", state: "sent", number: 7 }, { time: at, call: "N0CALL-1", text: "two", state: "failed", number: 8 },
  { time: at, call: "N0CALL-1", text: "three", state: "waiting", left: 2, retries: 3, number: 9 }, { time: at, call: "N0CALL-2", text: "four", state: "received", number: "1aB" },
];
globalThis.fetch = async (path, { method, body }) => {
  asked.push(method + " " + path.slice(8));
  const answer = (value, status = 200) => new Response(JSON.stringify(value), { status });
  if (path.includes("/settings/")) {
    const shown = body ? JSON.parse(body).values.encrypt ?? encrypted : encrypted;
    const result = method === "PATCH" ? saveResult : {};
    if ("saved" in result) encrypted = shown;
    return answer({ tag: "1", ...result, fields: [{ key: "enable", value: true }, { key: "message_call", value: "N0CALL", max: 9 },
      { key: "encrypt", value: shown, drives: true }, { key: "aes_key", set: true, factory, max: 32 },
      { key: "retries", value: 3, min: 0, max: 99, step: 1 }] }, result.error ? 422 : 200);
  }
  if (method === "POST") {
    sent = JSON.parse(body);
    return refuse ? answer({ error: refuse }, 422) : answer({});
  }
  return answer(path.endsWith("seen=" + version) ? { version } : { version, time_zone: 0, retries: 1, messages: chat });
};
const wait = async () => { for (let i = 0; i < 8; i++) await settle(); };
const open = async () => {
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  (await import(process.env.WEB + "/messages.js")).default(page);
  await wait();
  return page;
};
const { sentBytes } = await import(process.env.WEB + "/messages.js");
// As mbedtls gives: a full block more when the text fills its blocks.
assert.deepEqual([["", 24], ["x".repeat(15), 24], ["x".repeat(16), 44], ["x".repeat(47), 64], ["x".repeat(48), 88]].map(([words, n]) => sentBytes(words, true) - n), [0, 0, 0, 0, 0]);
assert.equal(sentBytes("\u0e01a", false), 4);

let page = await open();
const rows = () => [...page.all()].filter((n) => n.tagName === "TR").slice(1);
const iso = (time) => new Date(time * 1000).toISOString();
assert.deepEqual(rows().map((row) => [row.className, ...row.children.map((cell) => cell.textContent)]), [
  ["sent", iso(at - 90000).slice(8, 10) + "d " + iso(at - 90000).slice(11, 16), "N0CALL-1", "<b>one</b>", "TX", "7"],
  ["failed", iso(at).slice(11, 19), "N0CALL-1", "two", "TF", "8"], ["waiting", iso(at).slice(11, 19), "N0CALL-1", "three", "2/3", "9"],
  ["received", iso(at).slice(11, 19), "N0CALL-2", "four", "RX", "1aB"]]);

const type = (id, value) => { byId(id).value = value; byId(id).dispatchEvent(new Event("input")); };
const note = () => [...page.children[0].all()].filter((n) => n.tagName === "P").at(-1);
type("chat-to", "n0call-3 ");
type("chat-text", "x".repeat(67));
assert.equal(note().textContent, "");
type("chat-text", "\u0e01".repeat(23));
assert.equal(note().textContent, "Other radios may cut this text (69/67)");
refuse = "Not sent: <i>";
submit(byId("chat-to"));
await wait();
assert.deepEqual([sent, note().textContent, note().className], [{ to: "N0CALL-3", text: "\u0e01".repeat(23) }, "Not sent: <i>", "error"]);
assert.equal(byId("chat-text").value, "\u0e01".repeat(23), "a refused text stays");
refuse = "";
submit(byId("chat-to"));
await wait();
assert.deepEqual([byId("chat-text").value, byId("chat-to").value, note().textContent, button("Send").disabled], ["", "N0CALL-3 ", "", false]);

// The first reply may arrive after the user starts the next message.
type("chat-text", "First message");
submit(byId("chat-to"));
type("chat-text", "x".repeat(68));
await wait();
assert.deepEqual(sent, { to: "N0CALL-3", text: "First message" });
assert.equal(byId("chat-text").value, "x".repeat(68));
assert.match(note().textContent, /68\/67/);
assert.ok(!button("Send").disabled);

// The table comes again only after a change.
version = 2;
chat.length = 0;
await new Promise((done) => setTimeout(done, 2100));
await wait();
assert.ok(asked.includes("GET messages?seen=1") && !rows().length);

encrypted = true;
page = await open();
type("chat-text", "x".repeat(48));
assert.match(note().textContent, /88\/67/);
const warned = () => [...page.all()].some((n) => n.className === "warning" && n.textContent.startsWith("This is the factory key.") && !n.hidden);
assert.ok(!warned(), "a key of its own");
factory = true;
page = await open();
assert.ok(warned());
type("message-aes_key", "0".repeat(32));
byId("message-aes_key").dispatchEvent(new Event("change"));
assert.ok(!warned(), "another key is typed in");
encrypted = false;
page = await open();
assert.ok(!warned());
byId("message-encrypt").checked = true;
byId("message-encrypt").dispatchEvent(new Event("change"));
assert.ok(warned(), "before the save");
// The length follows the active mode through a preview, a refusal and a save.
type("chat-text", "x".repeat(48));
await wait();
assert.equal(note().textContent, "");
saveResult = { error: "refused" };
submit(byId("message-encrypt"));
await wait();
assert.equal(note().textContent, "");
saveResult = { saved: true };
submit(byId("message-encrypt"));
await wait();
assert.match(note().textContent, /88\/67/);
byId("message-encrypt").checked = false;
byId("message-encrypt").dispatchEvent(new Event("change"));
await wait();
assert.match(note().textContent, /88\/67/, "a draft does not change what the device sends");
saveResult = { saved: false };
submit(byId("message-encrypt"));
await wait();
assert.equal(note().textContent, "", "the new setting is already in use in RAM");
console.log("Chat page passed");
process.exit(0);
