// web/logging.js: the lines of the answers become rows, and what the page does with them.
import assert from "node:assert/strict";
import { document, button, settle, type, pick } from "./dom.mjs";

// The next request of poll() waits here until the test lets it go.
let waits = [];
const realTimeout = globalThis.setTimeout;
globalThis.setTimeout = (run, ms, ...rest) => (ms === 2000 ? (waits.push(run), 0) : ms === 10000 ? 0 : realTimeout(run, ms, ...rest));
const asked = [], answers = [];
globalThis.fetch = async (url) => {
  const path = url.replace("/api/v1/", "");
  if (path === "dashboard") return new Response('{"time_zone":7}');
  asked.push(path);
  return new Response(JSON.stringify(answers.shift() ?? { start: 2, now: 0, lines: [], more: false }));
};
const real = Date.now;
Date.now = () => 1800000000000; // 2027-01-15 08:00:00 UTC
let saved;
URL.createObjectURL = (blob) => { saved = blob; return "blob:log"; };
URL.revokeObjectURL = () => {};

const page = document.createElement("div");
document.body.replaceChildren(page);
const answer = (lines, more = false, start = 1, now = 100000) => ({ start, now, lines, more });
const next = async (...more) => {
  answers.push(...more);
  assert.equal(waits.length, 1);
  waits.pop()();
  await settle();
};

// The first load takes two requests, and what is missing in it is not told.
answers.push(answer([[5, 98000, 3, 1, "[1][E] <img src=x onerror=alert(1)>"], [9, 99000, 4, 1, "[2][W] second"]], true),
  answer([[12, 100000, 6, 1, "third"]]));
await (await import(process.env.WEB + "/logging.js")).default(page);
await settle();
const list = [...page.all()].find((n) => n.className === "debuglog");
const rows = () => list.children.map((n) => n.textContent);
const words = () => list.children.map((n) => n.children.at(-1)?.textContent ?? n.textContent);
assert.deepEqual(asked, ["log?after=0", "log?after=9"]);
assert.deepEqual(words(), ["[1][E] <img src=x onerror=alert(1)>", "[2][W] second", "third"]);
// The age of the line, on the clock of the device.
assert.deepEqual(rows()[0], "14:59:58Error[1][E] <img src=x onerror=alert(1)>");
assert.deepEqual(list.children.map((n) => n.className), ["level-0", "level-1", "level-2"]);
assert.ok(![...page.all()].some((n) => n.tagName === "IMG"));

// A line that comes again is left out, a gap is told, and the rows stay as they are.
const first = list.children[0];
await next(answer([[12, 100000, 6, 1, "third"], [13, 100000, 7, 1, "fourth"], [17, 100000, 7, 1, "fifth"]]));
assert.equal(asked.at(-1), "log?after=12");
assert.deepEqual(words().slice(3), ["fourth", "3 lines missed", "fifth"]);
assert.equal(list.children[0], first);

// The level and the search.
const level = [...page.all()].find((n) => n.tagName === "SELECT"), search = [...page.all()].find((n) => n.tagName === "INPUT");
assert.deepEqual(level.options.map((o) => o.textContent), ["Error", "Warning", "Info", "Debug"]);
pick(level, "1");
assert.deepEqual(words(), ["[1][E] <img src=x onerror=alert(1)>", "[2][W] second", "3 lines missed"]);
pick(level, "3");
type(search, "SECOND");
assert.deepEqual(words(), ["[2][W] second", "3 lines missed"]);
button("DOWNLOAD").click();
assert.equal(await saved.text(), "2027-01-15 14:59:59 Warning [2][W] second\n3 lines missed\n");
type(search, "");
assert.equal(words().length, 6);

// It follows the end only while the user is there.
Object.assign(list, { scrollTop: 0, scrollHeight: 500, clientHeight: 100 });
await next(answer([[18, 100000, 6, 1, "above"]]));
assert.equal(list.scrollTop, 0);
list.scrollTop = 400;
list.scrollHeight = 500;
await next(answer([[19, 100000, 6, 1, "at the end"]]));
assert.equal(list.scrollTop, 500);

// Paused: it goes on to collect, and draws nothing.
button("Pause").click();
await next(answer([[20, 100000, 6, 1, "while paused"]]));
assert.equal(asked.at(-1), "log?after=19");
assert.equal(words().at(-1), "at the end");
type(search, "paused");
assert.deepEqual(words(), ["3 lines missed"]);
type(search, "");
assert.equal(words().at(-1), "at the end");
button("Resume").click();
assert.equal(words().at(-1), "while paused");

// Another start: a row for it, and all again from the first line, without a gap.
answers.push(answer([[25, 100, 6, 1, "not from the start"]], false, 2), answer([[3, 100, 6, 1, "new start"]], false, 2));
waits.pop()();
await settle();
assert.deepEqual(asked.slice(-2), ["log?after=20", "log?after=0"]);
assert.deepEqual(words().slice(-2), ["The device restarted", "new start"]);
await next(answer([[5, 100, 6, 1, "after a gap"]], false, 2));
assert.deepEqual(words().slice(-2), ["1 lines missed", "after a gap"]);

// The millis of the device have gone around.
await next(answer([[6, 0xfffffc18, 6, 1, "before the wrap"]], false, 2, 1000));
assert.match(rows().at(-1), /^14:59:58/);

button("Clear").click();
assert.equal(list.children.length, 0);

// Not more than 5000 rows, the oldest go, also from a list that is paused meanwhile.
const many = (from, count) => answer(Array.from({ length: count }, (_, i) => [from + i, 0, 6, 1, "line " + (from + i)]), false, 2);
await next(many(7, 4000));
const kept = list.children[2000];
await next(many(4007, 1100));
assert.equal(list.children.length, 5000);
assert.deepEqual([words()[0], words().at(-1)], ["line 107", "line 5106"]);
assert.equal(list.children[1900], kept);
button("Pause").click();
await next(many(5107, 10));
assert.equal(words()[0], "line 107");
button("Resume").click();
assert.equal(list.children.length, 5000);
assert.deepEqual([words()[0], words().at(-1)], ["line 117", "line 5116"]);
assert.equal(asked.at(-1), "log?after=5106");

// The parts of a line of the log, and the repeats of errors, warnings and information.
button("Clear").click();
let number = 5116;
// [severity, times, letter, line of the file, message]
const lines = (...all) => answer(all.map(([severity, times, letter, at, message]) =>
  [++number, 100000, severity, times, `[   ${number}][${letter}][wifi.cpp:${at}] connect(): ${message}\r\n`.trim()]), false, 2);
const offline = (times) => [3, times, "E", 10, "no answer"], slow = (times) => [4, times, "W", 20, "slow <b>"], detail = [7, 1, "D", 30, "detail"];
await next(lines(offline(1), slow(1), detail, detail));
assert.deepEqual([...list.children[0].children].map((n) => [n.tagName, n.textContent]),
  [["TIME", "15:00:00"], ["B", "Error"], ["I", "wifi.cpp:10 connect"], ["SPAN", "no answer"]]);
assert.deepEqual(words(), ["no answer", "slow <b>", "detail", "detail"]);
const detailRow = list.children[2];
await next(lines(offline(2)));
assert.deepEqual(words(), ["slow <b>", "detail", "detail", "no answer"]);
assert.equal(rows().at(-1), "15:00:00Errorx2wifi.cpp:10 connectno answer");
assert.equal(list.children[1], detailRow);
// Two that take turns, also within one answer. Debug lines stay one row each.
await next(lines(slow(2), offline(3), slow(3), detail));
assert.deepEqual(words(), ["detail", "detail", "no answer", "slow <b>", "detail"]);
assert.match(rows()[2], /Errorx3/);
assert.match(rows()[3], /Warningx3/);
// Another level, source or message is another row.
await next(lines([4, 1, "W", 10, "no answer"], [3, 1, "E", 11, "no answer"], [3, 1, "E", 10, "no reply"]));
assert.equal(words().length, 8);
// The search looks at the source too, and the download has the last time and the count.
type(search, "wifi.cpp:20");
assert.deepEqual(words(), ["slow <b>"]);
button("DOWNLOAD").click();
assert.equal(await saved.text(), "2027-01-15 15:00:00 Warning wifi.cpp:20 connect slow <b> x3\n");
type(search, "");
pick(level, "0");
assert.deepEqual(words(), ["no answer", "no answer", "no reply"]);
pick(level, "3");
// A row that moves while paused stays where it was until the page draws again.
button("Pause").click();
await next(lines(offline(4)));
pick(level, "0");
assert.deepEqual(words(), ["no answer", "no answer", "no reply"]);
assert.match(rows()[0], /x3/);
pick(level, "3");
assert.equal(words().length, 8);
button("Resume").click();
assert.equal(words().length, 8);
assert.match(rows().at(-1), /Errorx4wifi\.cpp:10 connectno answer/);
// After a restart the rows of before stay.
answers.push(answer([], false, 3), answer([[1, 0, 3, 1, "[  1][E][wifi.cpp:10] connect(): no answer"]], false, 3));
waits.pop()();
await settle();
assert.deepEqual(words().slice(-2), ["The device restarted", "no answer"]);
assert.equal(words().filter((w) => w === "no answer").length, 4);

Date.now = real;
console.log("Logging page passed");
process.exit(0);
