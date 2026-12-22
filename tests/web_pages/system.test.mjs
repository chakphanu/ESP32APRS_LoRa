// web/system.js: the actions, and what the user is told before the browser is cut off.
import assert from "node:assert/strict";
import { document, byId, button, settle } from "./dom.mjs";

let asked = [], refuse = null, answers = [];
globalThis.confirm = (question) => { answers.push(question); return answers.yes; };
const waits = [], realTimeout = globalThis.setTimeout;
globalThis.setTimeout = (run, ms, ...rest) => (ms === 3000 ? (waits.push(run), 0) : realTimeout(run, ms, ...rest));
globalThis.fetch = async (url, { method, body }) => {
  const path = url.replace("/api/v1/", "");
  asked.push([method, path, body && JSON.parse(body)]);
  if (path === "system") return new Response(JSON.stringify({ display: false, log: true }));
  if (path === "gnss") return new Response(JSON.stringify({ time: 1800000000 }));
  if (path.startsWith("device/")) return new Response(refuse || "{}", { status: refuse ? 409 : 200 });
  const fields = path.includes("web_login") ? [{ key: "web_user", value: "admin", max: 31, needed: true }, { key: "web_password", set: true, max: 63, needed: true }]
    : path.includes("power") ? [{ key: "enable", value: false, drives: true }] : [{ key: "log_flash", value: false }];
  return new Response(JSON.stringify({ tag: "1", fields }));
};
const page = document.createElement("div");
document.body.replaceChildren(page);
await (await import(process.env.WEB + "/system.js")).default(page);
await settle();
const posts = () => asked.filter(([method]) => method === "POST");
assert.match(page.textContent, /2027-01-15 08:00:00/);
assert.ok(!asked.some(([, path]) => path.includes("display")));

// The password cannot be removed, and the page warns before it changes.
assert.ok(![...page.all()].some((n) => n.tagName === "BUTTON" && n.textContent === "Remove"));
const user = byId("web_login-web_user");
user.value = "me";
user.dispatchEvent(new Event("change"));
assert.match(page.textContent, /asks for the new user and password/);

answers.yes = false;
button("Restart").click();
button("Factory settings").click();
await settle();
assert.equal(answers.length, 2);
assert.match(answers[1], /WiFi networks/);
assert.deepEqual(posts(), []);
answers.yes = true;
button("Restart").click();
await settle();
assert.deepEqual(posts(), [["POST", "device/restart", undefined]]);
assert.match(page.textContent, /Restarting/);
waits.shift()();
await settle();
assert.match(page.textContent, /The device is back/);
asked = [];
button("Set the clock to the time of this browser").click();
await settle();
assert.ok(Math.abs(posts()[0][2].utc - Date.now() / 1000) < 5);
refuse = JSON.stringify({ error: "New settings are on trial" });
button("Factory settings").click();
await settle();
assert.match(page.textContent, /on trial/);
console.log("System page passed");
process.exit(0);
