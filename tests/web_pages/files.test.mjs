// web/files.js: the lists, and what the user is asked and told.
import assert from "node:assert/strict";
import { document, byId, button, settle } from "./dom.mjs";

let asked = [], refuse = null, questions = [], yes = true, clock = 7, onCard = null, log;
globalThis.confirm = (question) => { questions.push(question); return yes; };
const name = "a b&<i>.csv";
globalThis.fetch = async (url, { method, body }) => {
  asked.push([method, url.replace("/api/v1/", ""), body && JSON.parse(body)]);
  if (method === "POST") return new Response(refuse || "{}", { status: refuse ? 409 : 200 });
  if (url.endsWith("card=1")) return new Response(JSON.stringify(onCard));
  return new Response(JSON.stringify({ total: 3538944, used: 1234567, time_zone: clock, card: Boolean(onCard), log, log_used: 2048, log_size: 65536,
    files: [{ name, time: 1798000000, size: 12 }, { name: "default.cfg", time: 20, size: 3000 }, { name: "logs", time: 1798000000, directory: true }] }));
};
const sent = [];
let status = 200, reply = '{"done":"File uploaded successfully!","code":"uploaded"}';
globalThis.XMLHttpRequest = class extends EventTarget {
  upload = new EventTarget();
  open(...how) { this.how = how; }
  send(data) {
    sent.push([...this.how, data]);
    this.upload.dispatchEvent(Object.assign(new Event("progress"), { loaded: 1, total: 2 }));
    this.status = status;
    this.responseText = reply;
    this.dispatchEvent(new Event(status ? "load" : "error"));
  }
};
const { default: files } = await import(process.env.WEB + "/files.js");
const page = document.createElement("div");
document.body.replaceChildren(page);
await files(page);
const all = () => [...page.all()], links = () => all().filter((n) => n.tagName === "A").map((n) => n.href), posts = () => asked.filter(([method]) => method === "POST");
const deletes = () => all().filter((n) => n.tagName === "BUTTON" && n.textContent === "X");

assert.match(page.textContent, /Total space: 3.38 MByte, Used space: 1.18 MByte/);
assert.match(page.textContent, /2026-12-23 11:26:40/);
assert.match(page.textContent, /default.cfg3000--X/);
assert.match(page.textContent, /logs\/2026/);
assert.doesNotMatch(page.textContent, /RAM LOG|SD Card/);
assert.equal(links()[0], "/download?FILE=a%20b%26%3Ci%3E.csv");
assert.equal(deletes().length, 2);

// Nothing goes without a yes, and the settings file gets its own warning.
yes = false;
deletes()[0].click();
deletes()[1].click();
await settle();
assert.deepEqual(posts(), []);
assert.match(questions[0], /a b&<i>.csv\?$/);
assert.match(questions[1], /factory settings/);
yes = true;
deletes()[0].click();
await settle();
assert.deepEqual(posts(), [["POST", "files", { delete: name }]]);
assert.match(page.textContent, /^Done\./);
refuse = JSON.stringify({ error: "New settings are on trial." });
deletes()[1].click();
await settle();
assert.match(page.textContent, /^New settings are on trial\./);
refuse = null;

// The log and the card, on boards that have them.
log = [{ name: "trk", rows: 5, oldest: "2026-12-22 10:00:00", newest: "2026-12-22 11:00:00" }, { name: "wx", rows: 0, oldest: "", newest: "" }];
onCard = { type: "SDHC/SDXC", total: 32000000000, files: [{ name: "x.csv", time: 1798000000, size: 1 }] };
asked = [];
document.body.replaceChildren(page);
page.replaceChildren();
await files(page);
assert.match(page.textContent, /RAM LOG2.00 KByte of 64.00 KByte/);
assert.match(page.textContent, /trk52026-12-22 10:00:002026-12-22 11:00:00VIEWDOWNLOADwx0----/);
assert.ok(links().includes("/logram?kind=trk&download=1") && links().includes("/download?FILE=x.csv&card=1"));
deletes()[0].click();
await settle();
button("CLEAR RAM LOG").click();
await settle();
assert.deepEqual(posts().map(([, , body]) => body), [{ delete: "x.csv", card: true }, { clear_log: true }]);
onCard = { missing: true, files: [] };
page.replaceChildren();
await files(page);
assert.match(page.textContent, /Not detected/);

// The upload says how it went in the words of the device.
const file = byId("upload-file"), form = file.parent, last = () => all().filter((n) => n.getAttribute("role") === "status" || n.role === "status").at(-1).textContent;
file.files = [];
form.dispatchEvent(new Event("submit"));
assert.equal(sent.length, 0);
file.files = [new File(["{}"], "default.cfg")];
form.dispatchEvent(new Event("submit"));
await settle();
assert.deepEqual(sent[0].slice(0, 2), ["POST", "/upload"]);
assert.equal(sent[0][2].get("data").name, "default.cfg");
assert.equal(last(), "File uploaded successfully!");
for (const [code, words, shown] of [[409, '{"error":"on trial","code":"of_later"}', /^on trial$/], [401, "", /not logged in/], [0, "", /connection was lost/]]) {
  [status, reply] = [code, words];
  form.dispatchEvent(new Event("submit"));
  await settle();
  assert.match(last(), shown);
}
console.log("File page passed");
process.exit(0);
