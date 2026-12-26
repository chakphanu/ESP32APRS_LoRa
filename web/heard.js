// A heard station: its name, its symbol and what its last packet says.
import { h, get } from "./core.js";
import { text, labels, heardColumns, weatherUnits, packetTypes } from "./text.js";
import { help } from "./help.js";

// The pictures and the page of a station are on the site of the author, as before.
const site = "http://aprs.nakhonthai.net/";
const loaded = new Set(), missing = new Set();

// An object or an item has a name of its own.
export const stationName = (s) => (s.object ? `${s.object}(${s.call})` : s.call);

// The two characters stand there until the picture has arrived, so also without the Internet.
export function symbolIcon(symbol) {
  const table = symbol[0] === "/" ? 1 : /^[\\0-9A-Z]/.test(symbol) ? 2 : 0;
  if (!table || !/^.[!-~]$/.test(symbol)) return "-";
  const src = `${site}symbols/icons/${symbol.charCodeAt(1)}-${table}.png`;
  if (missing.has(src)) return symbol;
  const words = h("span", null, symbol);
  const image = h("img", { alt: symbol, width: 24, height: 24, referrerPolicy: "no-referrer",
    onload: () => { loaded.add(src); words.replaceWith(image); }, onerror: () => missing.add(src) });
  image.src = src;
  return loaded.has(src) ? image : words;
}

const round = (value, digits) => String(Number(value.toFixed(digits)));

// "min / avg / max unit". Without a direct frame, or without the measurement, there is none.
const range = (values, unit) => (values[0] == null ? text.unknown : values.join(" / ") + " " + unit);
const seconds = (ms) => (ms == null ? text.unknown : (ms / 1000).toFixed(1) + " s");

const space = "http://www.w3.org/2000/svg";
function shape(tag, attributes, ...children) {
  const node = document.createElementNS(space, tag);
  for (const name in attributes) node.setAttribute(name, attributes[name]);
  node.append(...children.flat());
  return node;
}

// One value of the last frames, the oldest at the left. The range stands beside it. A digipeated
// frame is a hollow point, and the line joins only the direct ones.
function graph(name, unit, samples, column, time) {
  const values = samples.map((sample) => sample[column]).filter((value) => value != null);
  if (!values.length) return null;
  const low = Math.min(...values), high = Math.max(...values);
  const x = (i) => (samples.length > 1 ? 56 + (254 * i) / (samples.length - 1) : 183);
  const y = (value) => (high > low ? 68 - (60 * (value - low)) / (high - low) : 38);
  const marks = samples.map((sample, i) => sample[column] != null && { x: x(i).toFixed(1), y: y(sample[column]).toFixed(1), sample }).filter(Boolean);
  const scale = (value, at) => [shape("line", { x1: 50, x2: 316, y1: at, y2: at }), shape("text", { x: 44, y: at + 4 }, String(value))];
  const picture = shape("svg", { viewBox: "0 0 320 76", role: "img", "aria-label": `${name} ${low} ... ${high} ${unit}` },
    high > low ? [...scale(high, 8), ...scale(low, 68)] : scale(high, 38),
    shape("polyline", { points: marks.filter((m) => !m.sample[3]).map((m) => m.x + "," + m.y).join(" ") }),
    marks.map((m) => shape("circle", { cx: m.x, cy: m.y, r: 3.5, ...(m.sample[3] ? { class: "hop" } : {}) },
      shape("title", {}, `${m.sample[column]} ${unit}, ${time(m.sample[0])}` + (m.sample[3] ? ", " + text.digipeated : "")))));
  return h("figure", null, h("figcaption", null, `${name} (${unit})`), picture);
}

// What the radio has heard of the station since it is in the table of the device.
function statistics(signal, time) {
  const list = [[text.frames, signal.direct + " / " + signal.digipeated],
    [text.rssiRange, range([signal.rssi_min, signal.rssi_avg, signal.rssi_max], "dBm")],
    [text.snrRange, range([signal.snr_min, signal.snr_avg, signal.snr_max], "dB")],
    [text.totalAirtime, seconds(signal.airtime)]];
  const { samples } = signal;
  return [h("h3", null, text.signalStats), details(list),
    graph(text.rssi, "dBm", samples, 1, time), graph(text.snr, "dB", samples, 2, time),
    samples.length > 1 && h("p", { className: "dim span" }, `${time(samples[0][0])} - ${time(samples.at(-1)[0])}`)].filter(Boolean);
}

const details = (list) => h("dl", { className: "details" }, list.map(([name, value]) => [h("dt", null, name), h("dd", null, value)]));

function rows(s, time) {
  const types = s.parsed ? s.types.map((type) => packetTypes[type]) : [text.unparsed];
  const list = [[text.time, time(s.time)], [text.packetType, types.join(", ") + (s.killed ? ", " + text.killed : "")],
    [text.packetSource, s.call], [text.destination, s.destination], [text.packetPath, s.path || "DIRECT"], [text.symbol, symbolIcon(s.symbol)]];
  if (s.position) {
    const at = (value, plus, minus) => Math.abs(value).toFixed(5) + "\u00b0 " + (value < 0 ? minus : plus);
    list.push([text.position, `${at(s.lat, "N", "S")}, ${at(s.lon, "E", "W")}` + (s.ambiguity ? " " + text.approximate : "")],
      [text.map, h("a", { href: `${site}station/${encodeURIComponent(s.call)}/`, target: "_blank", rel: "noopener" }, "aprs.nakhonthai.net")],
      [text.distance, s.distance == null ? text.unknown : `${s.distance.toFixed(1)} km / ${s.bearing}\u00b0`]);
  }
  if (s.speed != null) list.push([text.speed, s.speed + " km/h"]);
  if (s.course != null) list.push([text.course, s.course + "\u00b0"]);
  if (s.altitude != null) list.push([text.altitude, s.altitude + " m"]);
  if (s.comment) list.push([text.comment, s.comment]);
  if (s.message != null) list.push([text.messageTo + " " + s.to, s.message]);
  for (const [value, key] of s.weather || []) list.push([labels[key], round(value, 1) + " " + weatherUnits[key]]);
  if (s.telemetry_of) {
    const own = s.telemetry_of === s.call && !s.telemetry_object;
    list.push([text.telemetry, "#" + s.sequence + (own ? "" : ` ${s.telemetry_object || ""} (${s.telemetry_of})`)]);
    for (const c of s.channels)
      list.push([`A${c.channel} ${c.name}`, round(c.value, 2) + " " + c.unit + (c.value === c.raw ? "" : ` (${text.sentAs} ${round(c.raw, 2)})`)]);
    if (s.bits) list.push(["B1-B8", s.bits]);
  }
  const by = s.radio ? ["RF" + s.radio, s.rssi + " dBm", "SNR " + (s.snr ?? text.unknown), s.freq_error != null && s.freq_error + " Hz"] : ["INET"];
  list.push([text.source, by.filter(Boolean).join(", ")]);
  if (s.radio) list.push([text.airtime, s.airtime == null ? text.unknown : (s.airtime / 1000).toFixed(2) + " s"],
    [labels.cr, s.coding_rate == null ? text.unknown : "4/" + s.coding_rate]);
  list.push([text.packetLength, s.length + " " + text.bytes], [heardColumns[5], s.count]);
  return list;
}

export async function showStation(page, station, time) {
  const title = h("h2", null, stationName(station)), body = h("div", null, text.loading);
  const dialog = h("dialog", { className: "card", onclose: () => dialog.remove() }, title, body,
    h("div", { className: "actions" }, h("button", { type: "button", onclick: () => dialog.close() }, text.close)));
  page.append(dialog);
  dialog.showModal();
  try {
    const now = await get("station?row=" + station.row);
    // Another station may have taken the row meanwhile.
    title.textContent = stationName(now);
    const { signal } = now;
    const notes = [(signal?.digipeated || (now.radio && now.path.includes("*"))) && help.signalDigi,
      (now.airtime != null || signal?.airtime != null) && help.signalAirtime];
    body.replaceChildren(...[details(rows(now, time)), ...(signal ? statistics(signal, time) : []),
      ...notes.filter(Boolean).map((words) => h("p", { className: "dim" }, words)), h("pre", null, now.raw)]);
  } catch (e) {
    body.replaceChildren(h("p", { className: "error" }, e.message));
  }
}
