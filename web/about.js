// What the device is, who made it, and the update of the firmware.
import { h, card, facts, get, job, usage } from "./core.js";
import { text, aboutRows, wifiModes, author } from "./text.js";
import { help } from "./help.js";
import { waitForStart } from "./reach.js";
import { upload } from "./upload.js";

const server = "http://fw.nakhonthai.net/LoRa/";
const releases = "https://github.com/nakhonthai/ESP32APRS_LoRa/releases";
const link = (href, words = href) => h("a", { href, target: "_blank", rel: "noopener" }, words);

export default async function about(page) {
  const now = await get("device/about");
  const list = (title, names, ...values) => { const node = facts(title, names); node.set(...values.map((v) => (v === "" ? null : v))); return node; };
  const cards = [
    list(text.systemInfo, aboutRows.system, now.board, `V${now.version}${now.build}`, now.rf, now.chip, now.revision, now.chip_id, now.flash / 1024 + " KByte",
      usage(now.psram - now.psram_free, now.psram) + " KByte", now.files == null ? "--" : usage(now.files_used, now.files) + " KByte", now.start_cause),
    list(text.memoryTitle, [...aboutRows.memory, ...now.stacks.map(({ name }) => aboutRows.stack(name))], usage(now.ram_size - now.ram, now.ram_size),
      (now.ram_least / 1024).toFixed(1), (now.ram_block / 1024).toFixed(1), ...now.stacks.map(({ free, size }) => usage(size - free, size))),
    list(text.developer, author.map(([name]) => name), ...author.map(([, words, address]) => (address ? link(address, words) : words))),
    list(text.wifiStatus, aboutRows.wifi, wifiModes[now.wifi] + (now.standard && ` (802.11${now.standard})`), now.mac, now.channel, now.tx_power + " dBm", now.ssid, now.ip, now.gateway, now.dns),
  ];
  if (now.modem != null)
    cards.push(list(text.modemStatus, aboutRows.modem, now.modem_maker, now.modem, now.imei, now.imsi, now.operator, now.modem_rssi == null ? "N/A" : now.modem_rssi + " dBm", now.modem_ip, now.modem_gateway));

  const buttons = [];
  // One update at a time, and none while the device restarts.
  const run = async (say, job) => {
    buttons.forEach((b) => { b.disabled = true; });
    try { await job(); } catch (e) { say(e.message || help.uploadFailed, true); }
    buttons.forEach((b) => { b.disabled = false; });
  };
  const status = () => {
    const node = h("p", { role: "status" });
    return [node, (words, bad) => { node.className = bad ? "error" : ""; node.textContent = words; }];
  };
  const button = (props, words) => { const node = h("button", props, words); buttons.push(node); return node; };

  const file = h("input", { type: "file", id: "firmware-file", accept: ".bin" }), bar = h("i"), [sent, saySent] = status();
  const manual = h("form", { className: "chatbar", onsubmit: (event) => {
    event.preventDefault();
    if (!file.files.length || buttons[0].disabled) return;
    if (!confirm(`${help.installQuestion}\n${file.files[0].name}\n\n${help.installHelp}`)) return;
    run(saySent, async () => {
      saySent(text.sending);
      saySent(await upload("/update", "update", file.files[0], (part) => { bar.style.width = part + "%"; }));
      await waitForStart(saySent);
    }).then(() => { bar.style.width = 0; });
  } }, h("label", { htmlFor: "firmware-file" }, text.file), file, button({ className: "primary" }, text.firmwareUpload));
  cards.push(card(text.manualUpdate, manual, h("div", { className: "meter" }, bar), sent, h("p", null, text.supportFirmware + " ", link(releases))));
  page.append(h("div", { className: "grid two" }, cards.slice(0, -1)), cards.at(-1));

  // Some boards have no files on the server.
  if (!now.file) return;
  const [state, say] = status();
  let name, address;
  const found = h("dd");
  const choose = (version, build) => {
    name = `${now.file}_V${version.replaceAll(".", "")}${build}.bin`;
    address = server + encodeURIComponent(name);
    found.replaceChildren(link(address, name));
  };
  choose(now.version, now.build);
  const check = button({ type: "button", onclick: () => run(say, async () => {
    say(text.checking);
    const latest = await job("device/release");
    if (!latest.newer) return say(help.isLatest);
    choose(latest.version, latest.build);
    say(`${text.newVersion} V${latest.version}${latest.build} (${latest.date})`);
  }) }, text.checkVersion);
  const update = button({ type: "button", className: "primary", onclick: () => {
    if (!confirm(`${help.installQuestion}\n${address}\n\n${help.installHelp}`)) return;
    run(say, async () => {
      say(help.downloading);
      await job("device/update", { url: address }, true);
      say(text.restarting);
      await waitForStart(say);
    });
  } }, text.firmwareUpdate);
  page.append(card(text.onlineUpdate, h("dl", { className: "details" }, h("dt", null, text.firmwareFile), found, h("dt", null, text.currentVersion), h("dd", null, `V${now.version}${now.build}`)),
    state, h("div", { className: "actions" }, check, update)));
}
