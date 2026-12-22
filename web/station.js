// What the pages of the IGate, the digipeater, the tracker and the weather have in common.
import { h, get, later } from "./core.js";
import { text, directions } from "./text.js";
import { settingsForm, sheet } from "./form.js";

const average = 1000; // 3 is the newest value of sensor 3 and 1003 its average

// Names the options of a choice of sensors. It works without the names as well.
export const sensorNames = () => get("sensors").catch(() => ({ sensors: [] })).then(({ sensors }) => (value) => {
  const sensor = value % average;
  return value ? ["SENSOR#" + sensor, sensors[sensor - 1]?.name, value > average && "(" + text.average + ")"].filter(Boolean).join(" ") : text.none;
});

// Rows of a sheet that several pages have: one row for the ways that a report takes,
// one for the factors of a channel, and the position that a station sends.
const own = (group, ...keys) => keys.map((key) => group + "." + key);
export const txChannel = (group) => ({ label: text.txChannel, cells: own(group, "via_rf", "via_rf2", "via_inet") });
export const factors = (group) => ({ label: "EQNS", cells: own(group, "factor_a", "factor_b", "factor_c"), help: text.factorsHelp });
export const positionItems = (group) => ({ title: text.positionPart,
  items: [...own(group, "beacon", "interval", "use_gnss"), txChannel(group), ...own(group, "latitude", "longitude", "altitude")] });

// The four digits of a PHG text stand for steps of power, height, gain and direction.
const steps = [
  [...Array(10).keys()].map((p) => p * p + " W"), [...Array(10).keys()].map((n) => 10 * 2 ** n + " ft"),
  [...Array(10).keys()].map((dB) => dB + " dB"), directions,
];

// A choice for each digit, and the text itself. fill() of the form gets the text.
export function phgPart(group, fill) {
  const digits = steps.map((names, i) => h("select", { id: group + "-phg-" + i, onchange: () =>
    fill({ phg: "PHG" + digits.map((digit) => digit.value || 0).join("") }) },
  h("option", { value: "" }, "--"), names.map((name, value) => h("option", { value }, name))));
  const line = (i) => h("div", { className: "field" }, h("label", { htmlFor: digits[i].id }, text.phgParts[i]), h("div", null, digits[i]));
  const show = (value) => {
    const now = /^PHG(\d)(\d)(\d)([0-8])/.exec(value("phg")) || [];
    digits.forEach((digit, i) => { digit.value = now[i + 1] ?? ""; });
  };
  // The order of the choices is not that of the digits.
  return { show, items: { title: text.phg, items: [line(0), line(2), line(1), line(3), group + ".phg"] } };
}

// The position and the status that a station sends on its own.
export function beaconCard(group) {
  return later(text.beacon, () => {
    const phg = phgPart(group, (wanted) => form.fill(wanted));
    const page = sheet(null, [phg.items]);
    const form = page.add(group, { onDraw: phg.show });
    return page.node;
  });
}

// A list of settings with a path for each row. draw(row) gives the form of one.
export const rowsCard = (title, help, count, draw, name = text.channel) => later(title, () => h("div", null, h("p", { className: "dim" }, help),
  Array.from({ length: count }, (_, i) => later(name + " " + (i + 1), () => draw(i + 1)))));

// The five channels of the telemetry in a position report. A receiver turns the
// number back with the factors, so they follow the precision and the offset.
const onEdit = (key, now) => {
  if (key === "precision") return { factor_b: Number((10 ** -now).toFixed(5)) };
  if (key === "offset") return { factor_c: 0 - now };
};
export const channelsCard = (group) => rowsCard(text.channels, text.channelsHelp, 5, (row) => {
  const place = h("div");
  sensorNames().then((nameOf) => place.append(settingsForm(group + "/" + row, null, { nameOf, onEdit }).node));
  return place;
});

// The same channels as part of a sheet. page() gives the sheet.
export const channelItems = (group, page) => Array.from({ length: 5 }, (_, i) => later("CH A" + (i + 1), () => {
  const path = group + "/" + (i + 1);
  const place = h("div", null, [...own(path, "sensor", "name", "unit", "precision"), factors(path), path + ".offset"].map(page().build));
  sensorNames().then((nameOf) => place.prepend(page().add(path, { nameOf, onEdit }).node));
  return place;
}));

export const filterCard = (group, title, help) =>
  later(title, () => h("div", null, h("p", { className: "dim" }, help), settingsForm(group, null).node));

// The kinds of packets that a filter lets pass, as part of a sheet.
export const filterItems = (group, title) => ({ title, className: "many",
  items: ["message", "status", "telemetry", "weather", "object", "item", "query", "buoy", "position", "mice", "thirdparty", "all"].map((kind) => group + ".pass_" + kind) });
