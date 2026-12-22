// The files in flash and on the SD card, and the log in RAM.
import { h, api, card, deviceTime, fill, get } from "./core.js";
import { text, fileColumns, logColumns } from "./text.js";
import { help } from "./help.js";
import { upload } from "./upload.js";

const size = (bytes) => (bytes > 1e6 ? (bytes / 1048576).toFixed(2) + " MByte" : (bytes / 1024).toFixed(2) + " KByte");
const heads = (names) => h("thead", null, h("tr", null, names.map((name) => h("th", null, name))));

export default async function files(page) {
  const result = h("p", { role: "status" }), sent = h("p", { role: "status" }), lists = h("div", { className: "page" });
  let zone = 0;
  const say = (node, words, bad) => { node.className = bad ? "error" : ""; node.textContent = words; };

  async function change(what, question) {
    if (!confirm(question)) return;
    try {
      await api("POST", "files", what);
      say(result, text.done);
    } catch (e) { say(result, e.message, true); }
    result.scrollIntoView({ block: "nearest" });
    await redraw();
  }

  function table(list, onCard) {
    const mark = onCard ? { card: true } : {};
    return h("table", { className: "files" }, heads(fileColumns), h("tbody", null, list.map((f) => {
      const link = (words) => h("a", { href: "/download?FILE=" + encodeURIComponent(f.name) + (onCard ? "&card=1" : ""), download: f.name }, words);
      // Before the clock is set, a file gets a time near 1970.
      const time = f.time > 1e9 ? deviceTime(f.time, zone).slice(0, 19).replace("T", " ") : text.unknown;
      return f.directory ? h("tr", null, h("td", null, f.name + "/"), h("td"), h("td", null, time), h("td"), h("td"))
        : h("tr", null, h("td", null, link(f.name)), h("td", null, f.size), h("td", null, time),
          h("td", null, h("button", { type: "button", className: "delete", ariaLabel: text.deleteFile + " " + f.name,
            onclick: () => change({ delete: f.name, ...mark }, fill(help.deleteQuestion, f) + (!onCard && f.name === "default.cfg" ? "\n\n" + help.deleteSettings : "")) }, "X")),
          h("td", null, link(text.download)));
    })));
  }

  function logCard(now) {
    const rows = now.log.map((l) => {
      const link = "/logram?kind=" + l.name;
      return h("tr", null, h("td", null, l.name), h("td", null, l.rows), h("td", null, l.oldest || text.unknown), h("td", null, l.newest || text.unknown),
        h("td", null, h("a", { href: link, target: "_blank" }, text.view)), h("td", null, h("a", { href: link + "&download=1" }, text.download)));
    });
    return card(text.ramLog, h("p", { className: "dim" }, fill(help.ramLogHelp, { used: size(now.log_used), total: size(now.log_size) })),
      h("table", { className: "files times" }, heads(logColumns), h("tbody", null, rows)),
      h("div", { className: "actions" }, h("button", { type: "button", className: "delete", onclick: () => change({ clear_log: true }, text.clearLog + "?") }, text.clearLog)));
  }

  async function draw() {
    const now = await get("files"), onCard = now.card && await get("files?card=1");
    zone = now.time_zone;
    lists.replaceChildren(...[now.log && logCard(now),
      onCard && card(text.sdCard, onCard.missing ? h("p", null, text.noCard) : [h("p", { className: "dim" }, onCard.type + ", " + size(onCard.total)), table(onCard.files, true)]),
      card(text.files, h("p", { className: "dim" }, `${text.totalSpace} ${size(now.total)}, ${text.usedSpace} ${size(now.used)}`), table(now.files))].filter(Boolean));
  }

  const redraw = () => draw().catch((e) => say(result, e.message, true));

  const file = h("input", { type: "file", id: "upload-file" }), bar = h("i"), send = h("button", { className: "primary" }, text.upload);
  const form = h("form", { className: "chatbar", onsubmit: async (event) => {
    event.preventDefault();
    if (send.disabled || !file.files.length) return;
    send.disabled = true;
    try {
      say(sent, await upload("/upload", "data", file.files[0], (part) => { bar.style.width = part + "%"; }));
      file.value = "";
    } catch (e) { say(sent, e.message || help.uploadFailed, true); }
    send.disabled = false;
    bar.style.width = 0;
    await redraw();
  } }, h("label", { htmlFor: "upload-file" }, text.file), file, send);
  page.append(result, lists, card(text.uploadTitle, form, h("div", { className: "meter" }, bar), sent, h("p", { className: "dim" }, help.uploadHelp)));
  await draw();
}
