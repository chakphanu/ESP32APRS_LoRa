import { h, card, facts, pill, stream } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";

const maxRows = 200;
const weakest = -140, strongest = -20;

// The bytes of the packet as text. Bytes that print nothing show their value.
function readable(base64) {
  const bytes = Uint8Array.from(atob(base64), (c) => c.charCodeAt(0));
  return new TextDecoder().decode(bytes)
    .replace(/[\x00-\x1f\x7f-\x9f]/g, (c) => "<0x" + c.charCodeAt(0).toString(16).padStart(2, "0") + ">");
}

export default function packets(page) {
  const bar = h("i");
  const meter = h("div", { className: "meter", role: "meter", ariaLabel: text.rssi, ariaValueMin: weakest, ariaValueMax: strongest }, bar);
  const signal = facts(text.signal, [text.rssi, text.snr, text.freqError, text.source]);
  signal.append(meter);
  const status = pill(h("span"), false, text.disconnected);
  const list = h("div", { className: "log" }, h("p", { className: "dim" }, help.noPackets));
  let paused = false, empty = true;
  const pause = h("button", { onclick: () => { paused = !paused; pause.textContent = paused ? text.resume : text.pause; } }, text.pause);
  const clear = h("button", { onclick: () => { list.replaceChildren(h("p", { className: "dim" }, help.noPackets)); empty = true; } }, text.clear);
  page.append(signal, card(text.livePackets, h("div", { className: "bar" }, status, pause, clear), list));

  stream(page, "ws", (data) => {
    const p = JSON.parse(data);
    if (p.Active !== "1") return;
    // Only LoRa measures the last two.
    const by = "RF" + p.rfch, rssi = p.rssi + " dBm";
    const snr = p.snr && p.snr + " dB", error = p.freqErr && p.freqErr + " Hz";
    signal.set(rssi, snr, error, by);
    meter.ariaValueNow = p.rssi;
    bar.style.width = Math.min(100, Math.max(0, 100 * (p.rssi - weakest) / (strongest - weakest))) + "%";
    if (paused) return;
    if (empty) list.replaceChildren();
    empty = false;
    list.prepend(h("article", null,
      h("small", null, [new Date(p.timeStamp * 1000).toLocaleString(), by, rssi, snr && "SNR " + snr, error].filter(Boolean).join("  ")),
      h("code", null, readable(p.RAW))));
    if (list.childElementCount > maxRows) list.lastChild.remove();
  }, (up, full) => pill(status, up, up ? text.connected : full ? help.streamFull : text.disconnected));
}
