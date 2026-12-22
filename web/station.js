// What the pages of the IGate, the digipeater and the tracker have in common.
import { h, get, later } from "./core.js";
import { text, directions } from "./text.js";
import { settingsForm } from "./form.js";

const average = 1000; // 3 is the newest value of sensor 3 and 1003 its average

// Names the options of a choice of sensors. It works without the names as well.
export const sensorNames = () => get("sensors").catch(() => ({ sensors: [] })).then(({ sensors }) => (value) => {
  const sensor = value % average;
  return value ? [sensor, sensors[sensor - 1]?.name, value > average && "(" + text.average + ")"].filter(Boolean).join(" ") : text.off;
});

// The four digits of a PHG text stand for steps of power, height, gain and direction.
const steps = [
  [...Array(10).keys()].map((p) => p * p + " W"), [...Array(10).keys()].map((n) => 10 * 2 ** n + " ft"),
  [...Array(10).keys()].map((dB) => dB + " dB"), directions,
];

// The position and the status that a station sends on its own.
export function beaconCard(group) {
  return later(text.beacon, () => {
    const digits = steps.map((names, i) => h("select", { ariaLabel: text.phgParts[i] }, names.map((name, value) => h("option", { value }, name))));
    const form = settingsForm(group, null);
    return h("div", null, form.node, h("div", { className: "presets" }, text.phg, digits,
      h("button", { type: "button", onclick: () => form.fill({ phg: "PHG" + digits.map((digit) => digit.value).join("") }) }, text.use)));
  });
}

// The five channels of the telemetry in a position report. A receiver turns the
// number back with the factors, so they follow the precision and the offset.
export function channelsCard(group) {
  const onEdit = (key, now) => {
    if (key === "precision") return { factor_b: Number((10 ** -now).toFixed(5)) };
    if (key === "offset") return { factor_c: 0 - now };
  };
  return later(text.channels, () => {
    const names = sensorNames();
    return h("div", null, h("p", { className: "dim" }, text.channelsHelp), [1, 2, 3, 4, 5].map((row) => later(text.channel + " " + row, () => {
      const place = h("div");
      names.then((nameOf) => place.append(settingsForm(group + "/" + row, null, { nameOf, onEdit }).node));
      return place;
    })));
  });
}

export const filterCard = (group, title, help) =>
  later(title, () => h("div", null, h("p", { className: "dim" }, help), settingsForm(group, null).node));
