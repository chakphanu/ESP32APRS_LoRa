// web/core.js and web/app.js with a device that is busy, silent or restarts.
import assert from "node:assert/strict";
import { document, button, byId, type, commit, settle } from "./dom.mjs";

// Waits of the pages take no time here, and the test counts them.
let waits = [], running = 0, most = 0;
const realTimeout = globalThis.setTimeout;
globalThis.setTimeout = (run, ms = 0) => { waits.push(ms); return realTimeout(run, Math.min(ms, 1)); };
const answers = new Map(), asked = [];
globalThis.fetch = async (url, options) => {
  const path = url.replace("/api/v1/", "");
  asked.push([options.method, path, options.headers["If-Match"], options.body]);
  most = Math.max(most, ++running);
  await new Promise((done) => setImmediate(done));
  running--;
  const next = answers.get(path), [status, body] = (Array.isArray(next[0]) ? (next.length > 1 ? next.shift() : next[0]) : next);
  if (status === 0) throw new Error("no network");
  return new Response(body, { status });
};
const count = (path) => asked.filter((a) => a[1] === path).length;

const { h, api, get, poll, later, fill, pieces } = await import(process.env.WEB + "/core.js");
// The values of a sentence, in the order of the language. A link stays a link.
assert.equal(fill("{b} after {a}, {b}.", { a: "one", b: 0 }), "0 after one, 0.");
assert.equal(h("p", null, pieces("See {link}!", { link: h("a", null, "MOD") })).textContent, "See MOD!");

// Text never becomes markup, and a missing child is left out.
assert.deepEqual(h("p", null, "<b>", null, ["x", [undefined, 1]]).nodes, ["<b>", "x", "1"]);

// A busy device is asked again, up to four times.
answers.set("a", [[503, "{}"], [503, "{}"], [200, '{"x":1}']]);
assert.deepEqual(await get("a"), { x: 1 });
assert.equal(count("a"), 3);
assert.deepEqual(waits.filter((ms) => ms >= 100), [1000, 1000]);
answers.set("b", [503, '{"error":"busy"}']);
await assert.rejects(get("b"), /busy/);
assert.equal(count("b"), 4);

// The tag goes with the change. A refusal with fields is an answer, another one is not.
answers.set("settings/x", [412, '{"error":"changed","fields":[]}']);
assert.equal((await api("PATCH", "settings/x", { values: { k: 1 } }, "0a")).error, "changed");
assert.deepEqual(asked.at(-1), ["PATCH", "settings/x", '"0a"', '{"values":{"k":1}}']);
answers.set("c", [500, "not JSON"]);
await assert.rejects(get("c"), /HTTP 500/);
answers.set("c", [401, ""]);
await assert.rejects(get("c"), /not logged in/);
// The page has words for a code; for one that it does not know the device has some.
answers.set("c", [422, '{"error":"not_a_part","code":"not_a_part","line":3}']);
await assert.rejects(get("c"), /^Error: Line 3: This is not a line/);
answers.set("c", [409, '{"error":"Of a newer device.","code":"constructor"}']);
await assert.rejects(get("c"), /^Error: Of a newer device\.$/);
answers.set("c", [429, '{"error":"Try again in 4 s"}']);
await assert.rejects(get("c"), /in 4 s/);

// One request at a time, also after a failed one.
answers.set("d", [0]);
answers.set("e", [200, "{}"]);
most = 0;
const results = await Promise.allSettled([get("d"), get("e"), get("e")]);
assert.deepEqual(results.map((r) => r.status), ["rejected", "fulfilled", "fulfilled"]);
assert.equal(most, 1);

// A closed part builds its content once, when it is opened.
let built = 0;
const part = later("More", () => { built++; return h("p", null, "content"); });
part.dispatchEvent(new Event("toggle"));
assert.equal(built, 0);
part.open = true;
part.dispatchEvent(new Event("toggle"));
part.dispatchEvent(new Event("toggle"));
assert.equal(built, 1);

// A page asks as long as it is shown.
const page = h("div");
document.body.append(page);
answers.set("p", [[200, '{"n":1}'], [0], [200, '{"n":2}']]);
const drawn = [];
poll(page, "p", 1, (now) => {
  drawn.push(now.n, document.body.classList.contains("offline"));
  if (now.n === 2) page.remove();
});
await settle(); await settle(); await settle();
assert.deepEqual(drawn, [1, false, 2, false]);
// Only a device that does not answer at all is away. It may refuse a question.
const away = () => document.body.classList.contains("offline");
for (const [answer, gone] of [[[0], true], [[500, "{}"], false], [[0], true], [[200, "{}"], false]]) {
  answers.set("q", answer);
  await get("q").catch(() => {});
  assert.equal(away(), gone, answer);
}
const total = count("p");
await settle();
assert.equal(count("p"), total, "a page that was left asks no more");

// The whole page. The radio page needs the system first: a device that stays
// busy gives a message and a button, not an empty page.
answers.set("system", [200, '{"host":"<b>","version":"1","radio2":false,"radios":[{"pa":"none","output_curve":[]}],"mqtt":false}']);
answers.set("state", [200, '{"igate":true,"aprs_is":false,"commands_insecure":true}']);
answers.set("radio", [200, '{"radio":"listening","radio_code":0,"radio_rx_only":false}']);
answers.set("settings/radio", [200, '{"tag":"1","fields":[]}']);
answers.set("settings/vpn", [200, '{"tag":"1","fields":[{"key":"server","value":"a","max":19}]}']);
answers.set("settings/transmit", [200, '{"tag":"1","fields":[]}']);
globalThis.location = { hash: "#/radio", hostname: "device" };
globalThis.localStorage = {};
let loads = 0;
globalThis.location.reload = () => { loads++; };
globalThis.matchMedia = () => ({ matches: false });
const listeners = {}, moved = () => listeners.hashchange();
globalThis.addEventListener = (name, run) => { listeners[name] = run; };
globalThis.WebSocket = class { close() {} };
await import(process.env.WEB + "/app.js");
// The menu is there with the first answer; after that the device gets busy.
while (!document.title) await new Promise((done) => setImmediate(done));
answers.set("system", [503, "{}"]);
for (let i = 0; i < 8; i++) await settle();
const main = [...document.body.all()].find((n) => n.tagName === "MAIN");
assert.equal(document.title, "<b>");
assert.ok(main.textContent.includes("The page could not be loaded."), main.textContent);
answers.set("system", [200, '{"host":"x","version":"1","radio2":false,"radios":[{"pa":"none","output_curve":[]}]}']);
button("Try again").click();
for (let i = 0; i < 8; i++) await settle();
assert.ok(!main.textContent.includes("could not") && main.textContent.includes("Receiving"), main.textContent);
// The language is a setting of the device. Without the login it stays as it was.
const languageMenu = [...document.body.all()].find((n) => n.tagName === "SELECT" && n.title === "Language"), alerts = [];
globalThis.alert = (words) => alerts.push(words);
const choose = async (code) => { languageMenu.value = code; languageMenu.dispatchEvent(new Event("change")); for (let i = 0; i < 6; i++) await settle(); };
assert.deepEqual(languageMenu.options.map((o) => o.value), ["", "en", "th"]);
assert.equal(languageMenu.value, "");
answers.set("settings/web", [401, "{}"]);
await choose("th");
assert.deepEqual([localStorage.lang, languageMenu.value, loads, alerts.length, languageMenu.disabled], ["", "", 0, 1, false]);
answers.set("settings/web", [200, '{"tag":"1","fields":[]}']);
await choose("en"); // The language of the browser of this test, so nothing changes.
assert.deepEqual([localStorage.lang, loads], ["en", 0]);
await choose("th");
assert.deepEqual([localStorage.lang, loads, document.documentElement.lang, alerts.length], ["th", 1, "en", 1]);
// The tabs keep the old names and order. A page without a tab leaves that of its
// parent active and links back to it.
const nav = [...document.body.all()].find((n) => n.tagName === "NAV"), active = () => nav.children.filter((n) => n.ariaCurrent).map((n) => n.textContent);
assert.equal(nav.textContent, "DashBoardMSGRadioIGATEDIGITRACKERWXTLMSENSORWiFiVPNMODSystemFileMemoryAbout", "without MQTT");
// Each tab has the class of its group, which gives its color.
const tabsOf = (group) => nav.children.filter((n) => n.className === group).map((n) => n.textContent).join(" ");
assert.deepEqual(["often", "station", "network", "device"].map(tabsOf),
  ["DashBoard MSG", "Radio IGATE DIGI TRACKER WX TLM SENSOR", "WiFi VPN", "MOD System File Memory About"]);
assert.deepEqual(active(), ["Radio"]);
globalThis.location.hash = "#/packets";
moved();
await settle();
assert.deepEqual(active(), ["DashBoard"]);
assert.match(main.textContent, /^DashBoard . Packets/);
assert.equal(main.children[0].children[0].href, "#/dashboard");
// The card of syslog tells the menu about the page Logging.
listeners.logpage({ detail: true });
assert.match(nav.textContent, /FileLoggingMemory/);
assert.deepEqual(active(), ["DashBoard"]);
listeners.logpage({ detail: false });
assert.ok(!nav.textContent.includes("Logging"));
assert.deepEqual(active(), ["DashBoard"]);
// Names that every object has are no pages.
globalThis.location.hash = "#/constructor";
moved();
await settle();
assert.deepEqual(active(), ["DashBoard"]);
assert.ok(!/native code|could not/.test(main.textContent));
// Leaving a page with changes that are not saved asks first.
const questions = [];
let yes = false;
globalThis.confirm = (question) => { questions.push(question); return yes; };
const go = async (name) => { globalThis.location.hash = "#/" + name; moved(); for (let i = 0; i < 6; i++) await settle(); };
const closing = () => { const event = new Event("beforeunload", { cancelable: true }); listeners.beforeunload(event); return event.defaultPrevented; };
await go("vpn");
await go("radio");
await go("vpn");
assert.ok(!questions.length && !closing());
const field = byId("vpn-server");
type(field, "b");
commit(field);
await settle();
assert.ok(closing());
await go("radio");
assert.equal(questions.length, 1);
assert.deepEqual([globalThis.location.hash, active(), byId("vpn-server").value], ["#/vpn", ["VPN"], "b"]);
moved(); // The browser tells of the way back too.
assert.equal(questions.length, 1);
yes = true;
await go("radio");
assert.deepEqual([questions.length, active(), closing()], [2, ["Radio"], false]);
await go("vpn");
assert.ok(questions.length === 2 && byId("vpn-server").value === "a");
type(byId("vpn-server"), "c");
commit(byId("vpn-server"));
button("Undo").click();
await settle();
assert.ok(!closing());
// The bar is there while any station may command the device.
const bar = [...document.body.all()].find((n) => n.className === "alarm");
assert.match(bar.textContent, /^Any station can change/);
assert.equal(bar.hidden, false);
answers.set("state", [200, '{"igate":true,"aprs_is":false,"commands_insecure":false}']);
for (let i = 0; i < 4; i++) await settle();
assert.equal(bar.hidden, true);
console.log("API client and page loader passed");
process.exit(0);
