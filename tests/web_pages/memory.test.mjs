// web/memory.js: the bar of the chip, who uses how much, the remainders and the stacks.
import assert from "node:assert/strict";
import { document, settle } from "./dom.mjs";

let waits = [];
const realTimeout = globalThis.setTimeout;
globalThis.setTimeout = (run, ms, ...rest) => (ms === 10000 ? (waits.push(run), 0) : realTimeout(run, ms, ...rest));
const answers = [], asked = [];
globalThis.fetch = async (url) => {
  asked.push(url.replace("/api/v1/", ""));
  return new Response(JSON.stringify(answers.shift()));
};

const full = { sram: 524288, code: 86528, data: 91903, heap: 301824, free: 80000, least: 61440, block: 40960, rtc_heap: 8192, rtc_free: 8000,
  psram: 0, psram_free: 0, restart_below: 40000, refused: 0,
  ledger: [{ owner: "Settings", kind: "fixed", bytes: 4088 }, { owner: "<img src=x>", kind: "heap", bytes: 11520 }, { owner: "Log rows", kind: "heap", bytes: 50000 }],
  stacks: [{ name: "LOOP", free: 4000, size: 8192 }, { name: "NET", free: 1535, size: 6144 }, { name: "SENSOR", free: 896, size: 3584 },
    { name: "<b>wifi", free: 1200 }] };

const page = document.createElement("div");
document.body.replaceChildren(page);
const all = (tag) => [...page.all()].filter((n) => n.tagName === tag);
const rows = (table) => all("TABLE")[table].children[1].children.map((row) => row.children.map((cell) => cell.textContent));
const shown = (words) => assert.match(page.textContent, words);
const next = async (answer) => {
  answers.push(answer);
  assert.equal(waits.length, 1);
  waits.pop()();
  await settle();
};

answers.push(full);
await (await import(process.env.WEB + "/memory.js")).default(page);
shown(/Chip RAM.*Loading/);
await settle();
assert.deepEqual(asked, ["memory"]);
assert.deepEqual(all("H2").map((n) => n.textContent), ["Chip RAM (byte)", "Heap (KByte)", "Who uses it (byte)", "Stacks (byte)"]);

// The bar: the heap without its RTC memory, and what is left of the chip.
const bar = () => [...page.all()].find((n) => n.className === "stack");
assert.deepEqual(bar().children.map((n) => [n.className, n.style.flexGrow]),
  [["part-code", 86528], ["part-data", 91903], ["part-used", 221632], ["part-free", 72000], ["part-system", 52225]]);
assert.equal(bar().getAttribute("role"), "img");
assert.equal(bar().getAttribute("ariaLabel"), "Code in RAM 86,528, Fixed data 91,903, Heap used 221,632, Heap free 72,000, Cache and system 52,225");
shown(/Code in RAM86,528Fixed data91,903Heap used221,632Heap free72,000Cache and system52,225SRAM of the chip524,288The heap also has 8,192 byte of RTC memory/);
shown(/Heap used\/free\/total:216.6\/78.1\/294.8Lowest free since the start:60.0Largest free block:40.0Restart when free is below:39.1/);
assert.doesNotMatch(page.textContent, /PSRAM used|Unknown PSRAM/);

// By size, the stacks of known size in one row, and then what is unknown.
assert.deepEqual(rows(0), [
  ["Log rows", "50,000", "16.6 %", "Heap"],
  ["Task stacks", "17,920", "5.9 %", "Heap"],
  ["<img src=x>", "11,520", "3.8 %", "Heap"],
  ["Settings", "4,088", "4.4 %", "Fixed"],
  ["Unknown fixed data", "87,815", "95.6 %", "Fixed"],
  ["Unknown heap", "142,384", "47.2 %", "Heap"],
]);
// Less than a quarter free is marked; a stack without a size shows only what is free.
assert.deepEqual(rows(1), [
  ["LOOP", "4,192", "8,192", "4,000"],
  ["NET", "4,609", "6,144", "1,535 (low)"],
  ["SENSOR", "2,688", "3,584", "896"],
  ["<b>wifi", "-", "-", "1,200"],
]);
assert.deepEqual(all("TABLE")[1].children[1].children.map((n) => n.className), ["", "old", "", ""]);
assert.equal(all("IMG").length, 0);
assert.doesNotMatch(page.textContent, /list full/);

// The numbers are read one after the other and may not fit: no negative rest. A board with PSRAM, a full list,
// and a chip whose size is not known.
const { sram, ...unknown } = full;
await next({ ...unknown, rtc_heap: 0, rtc_free: 0, psram: 8388608, psram_free: 8000000, refused: 3,
  ledger: [{ owner: "Rain", kind: "heap", bytes: 300000 }, { owner: "Settings", kind: "fixed", bytes: 100000 }, { owner: "Log rows", kind: "psram", bytes: 65536 }] });
assert.deepEqual(rows(0).map(([owner, bytes, share]) => [owner, bytes, share]), [
  ["Rain", "300,000", "99.4 %"], ["Settings", "100,000", "108.8 %"], ["Log rows", "65,536", "0.8 %"], ["Task stacks", "17,920", "5.9 %"],
  ["Unknown fixed data", "0", "0.0 %"], ["Unknown heap", "0", "0.0 %"], ["Unknown PSRAM", "323,072", "3.9 %"],
]);
assert.deepEqual(bar().children.map((n) => n.className), ["part-code", "part-data", "part-used", "part-free"]);
assert.doesNotMatch(page.textContent, /SRAM of the chip|RTC memory/);
shown(/PSRAM used\/free\/total:379.5\/7812.5\/8192.0/);
shown(/3 notes found the list full/);

// Without the sizes of the sections, and with numbers that do not add up.
const { code, data, stacks, ...bare } = full;
await next({ ...bare, ledger: [], sram: 1000 });
assert.deepEqual(bar().children.map((n) => n.className), ["part-used", "part-free"]);
assert.deepEqual(rows(0).map(([owner]) => owner), ["Unknown heap"]);
assert.deepEqual(rows(1), []);
console.log("Memory page passed");
process.exit(0);
