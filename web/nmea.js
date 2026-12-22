// Reads the NMEA sentences of the receiver. It touches no page, so node tests it.
const num = (value) => (value === undefined || value === "" || isNaN(value) ? null : Number(value));

// ddmm.mmmm and a hemisphere as signed degrees.
function degrees(value, side) {
  const n = num(value);
  if (n === null || !side) return null;
  const whole = Math.floor(n / 100), result = whole + (n - whole * 100) / 60;
  return side === "S" || side === "W" ? -result : result;
}

// null is a value the receiver did not report. A reading keeps its last value
// until the same sentence says otherwise.
export const receiver = () => ({
  good: 0, bad: 0, kinds: new Map(), talker: null, note: null,
  fixAt: 0, fix: false, quality: null, mode: null, lat: null, lon: null, alt: null, geoid: null,
  knots: null, course: null, used: null, hdop: null, vdop: null, pdop: null, error: null, time: null, date: null,
  signals: new Map(),
});

const readers = {
  GGA(r, f) {
    r.time = f[1] || r.time;
    r.quality = num(f[6]);
    r.used = num(f[7]);
    r.hdop = num(f[8]);
    if (!r.quality) return false;
    r.lat = degrees(f[2], f[3]);
    r.lon = degrees(f[4], f[5]);
    r.alt = num(f[9]);
    r.geoid = num(f[11]);
    return true;
  },
  RMC(r, f) {
    r.time = f[1] || r.time;
    if (/^\d{6}$/.test(f[9])) r.date = "20" + f[9].slice(4) + "-" + f[9].slice(2, 4) + "-" + f[9].slice(0, 2);
    if (f[2] !== "A") return false;
    r.lat = degrees(f[3], f[4]);
    r.lon = degrees(f[5], f[6]);
    r.knots = num(f[7]);
    r.course = num(f[8]);
    return true;
  },
  GSA(r, f) {
    r.mode = { 2: "2D", 3: "3D" }[f[2]] || null;
    r.pdop = num(f[15]);
    r.vdop = num(f[17]);
  },
  GST(r, f) {
    const north = num(f[6]), east = num(f[7]);
    r.error = north === null || east === null ? null : Math.hypot(north, east);
  },
  // Satellites in view, four in each sentence. A newer receiver adds a signal
  // number at the end and sends one series for each signal.
  GSV(r, f) {
    const signal = f.length % 4 === 1 ? f[f.length - 1] : "", key = r.talker + signal;
    if (f[2] === "1") r.signals.set(key, { talker: r.talker, view: num(f[3]) || 0, next: [] });
    const series = r.signals.get(key);
    if (!series) return;
    for (let i = 4; i + 3 < f.length; i += 4) if (f[i]) series.next.push([f[i], num(f[i + 3])]);
    if (f[1] === f[2]) series.rows = series.next;
  },
  TXT(r, f) { r.note = f.slice(4).join(","); },
};

// Take one line. Returns false for a line that is not a whole sentence.
export function feed(r, line, now) {
  const star = line.lastIndexOf("*");
  if (line[0] !== "$" || star < 0) return false;
  let sum = 0;
  for (let i = 1; i < star; i++) sum ^= line.charCodeAt(i);
  if (sum !== parseInt(line.slice(star + 1, star + 3), 16)) {
    r.bad++;
    return false;
  }
  r.good++;
  const f = line.slice(1, star).split(",");
  // $P... is a sentence of the maker and has no talker.
  const kind = f[0][0] === "P" ? f[0] : f[0].slice(2);
  r.kinds.set(kind, (r.kinds.get(kind) || 0) + 1);
  if (f[0][0] !== "P") r.talker = f[0].slice(0, 2);
  const fix = Object.hasOwn(readers, kind) ? readers[kind](r, f) : undefined;
  if (fix !== undefined) r.fix = fix;
  if (fix) r.fixAt = now;
  return true;
}

// A receiver that stopped reporting has no fix any more.
export const hasFix = (r, now) => r.fix && now - r.fixAt < 10000;

const systems = { GP: "G", GL: "R", GA: "E", GB: "C", BD: "C", GQ: "J" };

// Every satellite once, with its strongest signal, best first.
export function satellites(r) {
  const best = new Map(), view = new Map();
  for (const { talker, view: count, rows } of r.signals.values()) {
    view.set(talker, Math.max(view.get(talker) || 0, count));
    for (const [id, snr] of rows || []) {
      const name = (systems[talker] || talker) + id;
      best.set(name, Math.max(best.get(name) || 0, snr || 0));
    }
  }
  const rows = [...best].sort((a, b) => b[1] - a[1]);
  // A satellite in view without a signal does not count for the average.
  const heard = rows.map((row) => row[1]).filter(Boolean);
  return {
    view: [...view.values()].reduce((a, b) => a + b, 0), rows, best: heard[0] ?? null,
    average: heard.length ? Math.round(heard.reduce((a, b) => a + b) / heard.length) : null,
  };
}

export const compass = (course) =>
  ["N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"][Math.round(course / 22.5) % 16];

// Degrees, minutes and seconds. Rounding first avoids 60 seconds.
export function dms(value, positive, negative) {
  const tenths = Math.round(Math.abs(value) * 36000), pad = (n, digits) => String(n).padStart(digits, "0");
  return Math.floor(tenths / 36000) + "\u00b0" + pad(Math.floor(tenths / 600) % 60, 2) + "'" +
    pad(((tenths % 600) / 10).toFixed(1), 4) + "\"" + (value < 0 ? negative : positive);
}
