// The log of the device as it is written. The device keeps only the last lines, so this
// page collects them while it is open.
import { h, card, fill, get, poll, deviceTime } from "./core.js";
import { text, labels, choices } from "./text.js";
import { help } from "./help.js";

const maxRows = 5000;
// The severities of syslog for the levels of the menu: error, warning, info and debug.
const severities = [3, 4, 6, 7];
const debug = severities.length - 1;
// A line of the log macros: "[ms][E][file:line] function(): message".
const form = /^\[\s*\d+\]\[[EWIDV]\]\[([^\]]+:\d+)\] (.+?)\(\): ([^]*)$/;

export default async function logging(page) {
  const { time_zone: zone } = await get("dashboard");
  const date = (at) => deviceTime(at / 1000, zone).slice(0, 19).replace("T", " ");
  // A row is a line of the device {at, level, source, words, times} or a word of this page {note}.
  // fresh: not drawn yet. gone: drawn and to be taken away. frozen: the rows at the pause.
  let rows = [], fresh = [], gone = [], frozen = null;
  let start, last = 0, first = true;
  // By level, source and message: the row of an error, a warning or an information.
  const seen = new Map();

  const list = h("div", { className: "debuglog" });
  const level = h("select", { ariaLabel: labels.level, onchange: redraw }, choices.level.map((name, i) => h("option", { value: i }, name)));
  level.value = choices.level.length - 1;
  const search = h("input", { type: "search", ariaLabel: text.search, placeholder: text.search, oninput: redraw });
  const pause = h("button", { type: "button", onclick: () => {
    frozen = frozen ? null : rows.slice();
    pause.textContent = frozen ? text.resume : text.pause;
    draw();
  } }, text.pause);
  const clear = h("button", { type: "button", onclick: () => {
    rows = [], fresh = [], gone = [], frozen &&= [];
    seen.clear();
    list.replaceChildren();
  } }, text.clear);
  const save = h("button", { type: "button", onclick: download }, text.download);
  page.append(card(text.logTitle, h("p", { className: "dim" }, help.logHelp), h("div", { className: "bar logbar" }, level, search, pause, clear, save), list));

  function shows(row) {
    return row.note != null ||
      (row.level <= Number(level.value) && (row.source + " " + row.words).toLowerCase().includes(search.value.toLowerCase()));
  }

  const count = (row) => (row.times > 1 ? "x" + row.times : "");

  function node(row) {
    row.node = row.note != null ? h("div", { className: "note" }, row.note)
      : h("div", { className: "level-" + row.level }, h("time", null, date(row.at).slice(11)), h("b", null, choices.level[row.level]),
        count(row) ? h("strong", null, count(row)) : null, row.source ? h("i", null, row.source) : null, h("span", null, row.words));
    return row.node;
  }

  // Adds the new rows. It follows them only while the user looks at the end.
  function draw() {
    if (frozen) return;
    const atEnd = list.scrollHeight - list.scrollTop - list.clientHeight < 8;
    for (const row of gone.splice(0)) row.node?.remove();
    list.append(...fresh.splice(0).filter(shows).map(node));
    if (atEnd) list.scrollTop = list.scrollHeight;
  }

  // For another filter. While paused the newer rows stay away.
  function redraw() {
    if (!frozen) fresh = [], gone = [];
    list.replaceChildren(...(frozen || rows).filter(shows).map(node));
    list.scrollTop = list.scrollHeight;
  }

  // The row leaves the rows that are collected.
  function drop(row) {
    row.dropped = true;
    if (row.node) gone.push(row);
    if (seen.get(row.key) === row) seen.delete(row.key);
  }

  function add(more) {
    for (const row of more) {
      // A repeat moves to the end. The device counts it.
      if (row.note == null && row.level < debug) {
        row.key = JSON.stringify([row.level, row.source, row.words]);
        const older = seen.get(row.key);
        if (older) drop(rows.splice(rows.lastIndexOf(older), 1)[0]);
        seen.set(row.key, row);
      }
      rows.push(row);
      fresh.push(row);
    }
    for (const row of rows.splice(0, Math.max(0, rows.length - maxRows))) drop(row);
    fresh = fresh.filter((row) => !row.dropped);
    draw();
  }

  function download() {
    const lines = rows.filter(shows).map((row) => row.note ??
      [date(row.at), choices.level[row.level], row.source, row.words, count(row)].filter(Boolean).join(" "));
    const href = URL.createObjectURL(new Blob([lines.join("\n") + "\n"], { type: "text/plain" }));
    h("a", { href, download: "device-log.txt" }).click();
    setTimeout(() => URL.revokeObjectURL(href), 10000);
  }

  poll(page, () => "log?after=" + last, 2, (now) => {
    if (start !== undefined && now.start !== start) {
      // This answer began after a number of the last start: ask again from the first line.
      start = now.start;
      last = 0;
      first = true;
      seen.clear(); // What the last start has logged stays where it is.
      add([{ note: help.logRestarted }]);
      return "again";
    }
    start = now.start;
    const more = [];
    for (const [number, ms, severity, times, line] of now.lines) {
      if (number <= last) continue;
      // What the device had before this page was opened has gaps as it is.
      if (!first && number > last + 1) more.push({ note: fill(help.logMissed, { count: number - last - 1 }) });
      const parts = line.match(form);
      // The time is by the age of the line, also across the wrap of the millis of the device.
      more.push({ at: Date.now() - ((now.now - ms) | 0), level: severities.findIndex((least) => severity <= least), times,
        source: parts ? parts[1] + " " + parts[2] : "", words: parts ? parts[3] : line });
      last = number;
    }
    first &&= now.more;
    add(more);
    if (now.more) return "again";
  });
}
