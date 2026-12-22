import { h, card, facts, pieces, pill, poll, stream } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { receiver, feed, hasFix, satellites, compass, dms } from "./nmea.js";

const maxLines = 200, maxBars = 24;
const show = (value, digits, unit) => (value === null ? null : value.toFixed(digits) + (unit ? " " + unit : ""));
const clock = (v) => v && v.slice(0, 2) + ":" + v.slice(2, 4) + ":" + v.slice(4, 6);

export default function gnss(page) {
  let r = receiver(), changed = true, paused = false, lines = [];
  const off = h("p", { className: "card", hidden: true }, pieces(help.gnssOff, { link: h("a", { href: "#/mod" }, text.mod) }));
  const status = pill(h("span"), false, text.disconnected), fix = pill(h("span"), false, text.noFix);
  const position = facts(text.position, [text.latitude, "", text.longitude, "", text.altitude, "", text.geoid, text.map]);
  const motion = facts(text.motion, [text.speed, "", text.course]);
  const quality = facts(text.quality, [text.fix, text.satellites, text.inView, "HDOP / VDOP / PDOP", text.error, text.lastFix]);
  const time = facts(text.time, [text.utc, text.date, text.deviceClock]);
  const device = facts(text.usedByDevice, [text.latitude, text.longitude, text.altitude, text.satellites, "HDOP"]);
  const bars = h("div", { className: "bars" }), level = h("p", { className: "dim" }), kinds = h("div", { className: "state" });
  const sentences = facts(text.sentences, [text.checksum, text.talker, text.note]);
  sentences.append(kinds);
  const log = h("pre", { className: "terminal" });
  const pause = h("button", { onclick: () => { paused = !paused; pause.textContent = paused ? text.resume : text.pause; } }, text.pause);
  const clear = h("button", { onclick: () => { r = receiver(); lines = []; changed = true; } }, text.clear);
  page.append(off, h("div", { className: "state" }, status, fix),
    h("div", { className: "grid" }, position, motion, quality, time, device, sentences),
    card(text.signals, bars, level), card(text.terminal, h("div", { className: "bar" }, pause, clear), log));

  function draw(now) {
    const live = hasFix(r, now), when = (value) => (live ? value : null);
    pill(fix, live, live ? text.hasFix : text.noFix);
    const lat = when(r.lat), lon = when(r.lon), knots = when(r.knots), course = when(r.course);
    const at = lat !== null && lon !== null && [lat.toFixed(5), lon.toFixed(5)];
    position.set(at ? at[0] : null, at ? dms(lat, "N", "S") : "", at ? at[1] : null, at ? dms(lon, "E", "W") : "",
      show(when(r.alt), 1, "m"), show(when(r.alt) === null ? null : r.alt * 3.28084, 0, "ft") ?? "", show(when(r.geoid), 1, "m"),
      at ? h("a", { target: "_blank", rel: "noreferrer", href: `https://www.openstreetmap.org/?mlat=${at[0]}&mlon=${at[1]}#map=16/${at.join("/")}` }, text.openMap) : null);
    motion.set(knots === null ? null : show(knots * 1.852, 1, "km/h"),
      knots === null ? "" : show(knots, 1, "kn") + " / " + show(knots * 1.150779, 1, "mph"),
      course === null ? null : course.toFixed(0) + "\u00b0 " + compass(course));
    const sats = satellites(r);
    quality.set(live ? [text.qualities[r.quality], r.mode].filter(Boolean).join(", ") : text.noFix, r.used, sats.view || null,
      [r.hdop, r.vdop, r.pdop].map((v) => show(v, 2) ?? "-").join(" / "), show(when(r.error), 1, "m"),
      r.fixAt ? Math.round((now - r.fixAt) / 1000) + " s" : null);
    time.set(clock(r.time), r.date, deviceTime ? new Date(now + deviceTime).toLocaleString() : null);
    sentences.set(r.good + " / " + r.bad, r.talker, r.note);
    kinds.replaceChildren(...[...r.kinds].sort().map(([kind, count]) => h("span", { className: "pill" }, kind + " " + count)));
    bars.replaceChildren(...sats.rows.slice(0, maxBars).map(([name, snr]) => {
      const bar = h("i");
      bar.style.height = Math.min(100, snr * 2) + "%";
      return h("div", null, h("small", null, snr || "-"), h("span", { className: snr >= 30 ? "good" : "" }, bar), h("small", null, name));
    }));
    level.textContent = sats.best ? text.strongest + " " + sats.best + " dB-Hz, " + text.average + " " + sats.average + " dB-Hz" : "";
    if (!sats.rows.length) bars.replaceChildren(h("p", { className: "dim" }, help.noSignals));
    if (!paused) {
      log.textContent = lines.join("\n");
      log.scrollTop = log.scrollHeight;
    }
  }

  let deviceTime = 0;
  poll(page, "gnss", 5, (d) => {
    off.hidden = d.enabled;
    deviceTime = d.time * 1000 - Date.now();
    device.set(show(d.lat, 5), show(d.lon, 5), show(d.alt, 1, "m"), d.satellites, show(d.hdop, 2));
  });
  stream(page, "ws_gnss", (data) => {
    for (const line of data.split(/[\r\n]+/)) if (line) {
      feed(r, line, Date.now());
      lines.push(line);
    }
    if (lines.length > maxLines) lines = lines.slice(-maxLines);
    changed = true;
  }, (up, full) => pill(status, up, up ? text.connected : full ? help.streamFull : text.disconnected));

  // The receiver sends many sentences in a second, so draw them together.
  let beat = 0;
  const timer = setInterval(() => {
    if (!page.isConnected) return clearInterval(timer);
    if (!document.hidden && (changed || beat % 4 === 0)) draw(Date.now());
    changed = false;
    beat++;
  }, 250);
}
