// Who has reserved how much RAM. What is measured, what is known by its size and what is
// only an estimate are told apart, and what nobody has noted is "Other".
import { h, card, fill, poll, usage } from "./core.js";
import { text, memoryKinds, memoryParts, userColumns, stackColumns } from "./text.js";
import { help } from "./help.js";

const number = (n) => n.toLocaleString("en-US");
const kbyte = (bytes) => (bytes / 1024).toFixed(1);
const sum = (rows) => rows.reduce((all, row) => all + row.bytes, 0);
const rest = (total, taken) => Math.max(0, total - taken);
const share = (bytes, total) => (total ? (100 * bytes / total).toFixed(1) + " %" : "-");

const list = (rows) => h("dl", null, rows.map(([name, value]) => [h("dt", null, name), h("dd", null, value)]));
const table = (columns, rows) => h("table", null, h("thead", null, h("tr", null, columns.map((name) => h("th", null, name)))), h("tbody", null, rows));
const note = (words) => h("p", { className: "dim" }, words);

// One bar for the whole chip, with its numbers below.
function chipRam(now) {
  const rtc = now.rtc_heap || 0, heap = now.heap - rtc, free = now.free - (now.rtc_free || 0);
  const parts = [["code", now.code], ["data", now.data], ["used", heap - free], ["free", free]];
  if (now.sram != null && now.code != null && now.data != null && now.sram >= now.code + now.data + heap)
    parts.push(["system", now.sram - now.code - now.data - heap]);
  const known = parts.filter(([, bytes]) => bytes != null);
  const bar = h("div", { className: "stack", role: "img", ariaLabel: known.map(([key, bytes]) => `${memoryParts[key]} ${number(bytes)}`).join(", ") },
    known.map(([key, bytes]) => {
      const part = h("i", { className: "part-" + key });
      part.style.flexGrow = bytes;
      return part;
    }));
  const legend = list(known.map(([key, bytes]) => [[h("b", { className: "part-" + key }), memoryParts[key]], number(bytes)]));
  return [bar, legend, now.sram != null && list([[memoryParts.sram, number(now.sram)]]), rtc > 0 && note(fill(help.memoryRtc, { bytes: number(rtc) })),
    note(help.memoryChip)].filter(Boolean);
}

function heap(now) {
  const rows = [[text.heapUsage, usage(now.heap - now.free, now.heap)], [text.heapLeast, kbyte(now.least)], [text.heapBlock, kbyte(now.block)],
    [text.heapRestart, kbyte(now.restart_below)]];
  if (now.psram > 0) rows.push([text.psramUsage, usage(now.psram - now.psram_free, now.psram)]);
  return [list(rows), note(help.memoryHeap)];
}

function users(now) {
  const rows = [...(now.ledger || [])];
  const stacks = (now.stacks || []).reduce((all, { size }) => all + (size || 0), 0);
  if (stacks) rows.push({ owner: text.taskStacks, bytes: stacks, kind: "heap" });
  rows.sort((a, b) => b.bytes - a.bytes);
  const of = (...kinds) => rows.filter((row) => kinds.includes(row.kind));
  const totals = { fixed: now.data, heap: now.heap, estimate: now.heap, psram: now.psram };
  if (now.data != null) rows.push({ owner: text.otherData, bytes: rest(now.data, sum(of("fixed"))), kind: "fixed" });
  rows.push({ owner: text.otherHeap, bytes: rest(now.heap - now.free, sum(of("heap", "estimate"))), kind: "heap" });
  if (now.psram > 0) rows.push({ owner: text.otherPsram, bytes: rest(now.psram - now.psram_free, sum(of("psram"))), kind: "psram" });
  return [table(userColumns, rows.map(({ owner, bytes, kind }) =>
    h("tr", null, h("td", null, owner), h("td", null, number(bytes)), h("td", null, share(bytes, totals[kind])), h("td", null, memoryKinds[kind])))),
  now.refused > 0 && note(fill(help.memoryFull, { count: now.refused })), note(help.memoryUsers)].filter(Boolean);
}

function taskStacks(now) {
  const rows = (now.stacks || []).map(({ name, free, size }) => {
    const low = size > 0 && free < size / 4;
    return h("tr", { className: low ? "old" : "" }, h("td", null, name), h("td", null, size ? number(size - free) : "-"),
      h("td", null, size ? number(size) : "-"), h("td", null, number(free) + (low ? " " + text.stackLow : "")));
  });
  return [table(stackColumns, rows), note(help.memoryStacks)];
}

export default function memory(page) {
  const cards = [[text.chipRam, chipRam], [text.heapTitle, heap], [text.memoryUsers, users], [text.stacksTitle, taskStacks]]
    .map(([title, draw]) => { const body = h("div", null, text.loading); return { node: card(title, body), body, draw }; });
  page.append(...cards.map(({ node }) => node));
  poll(page, "memory", 10, (now) => cards.forEach(({ body, draw }) => body.replaceChildren(...draw(now))));
}
