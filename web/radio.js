// The settings and the state of each radio.
import { h, about, api, fill, get, pill, poll, words } from "./core.js";
import { text, labels, ownLabels, radioStates, presets as names } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";

const aisMode = 3, aisServer = { server: "aprs.nakhonthai.net", port: 24580 };
const fsk = { bitrate: 9.6, bandwidth: 15.6, shaping: 2, encoding: 0 };
const presets = {
  uhf: { mode: 1, freq: 433.775, bandwidth: 125, sf: 12, cr: 5, sync: 18, ax25: false },
  vhf: { mode: 1, freq: 144.41, bandwidth: 10.4, sf: 8, cr: 5, sync: 18, ax25: true },
  cb: { mode: 1, freq: 923, bandwidth: 125, sf: 12, cr: 5, sync: 18, ax25: true },
  g3ruh: { mode: 2, freq: 433.275, ...fsk, ax25: true },
  ais: { mode: aisMode, freq: 161.975, ...fsk },
};

// A modem chosen by hand gets the usual values as well, except where the user has
// entered another one.
const { mode: _, ax25: __, ...lora } = presets.uhf;
const usual = { 1: lora, 2: { freq: 433.275, ...fsk, ax25: true }, 3: { freq: 161.975, ...fsk }, 4: { freq: 433.275, ...fsk, ax25: true } };

// What comes out of a PA behind the chip, or null: from the points of the board, with
// straight lines between them, or from the gain that the user has entered.
function behindPa(curve, power, value) {
  for (let i = 1; i < curve.length; i++) {
    const [[from, low], [to, high]] = curve.slice(i - 1);
    if (power >= from && power <= to) return low + (power - from) * (high - low) / (to - from);
  }
  return curve.length || !(value("pa_gain") > 0) ? null : Math.min(power + value("pa_gain"), value("max_power"));
}

// SX1272 to SX1279 by their numbers. They stand their highest power only for a short time.
const sx127x = (chip) => chip >= 6 && chip <= 10;
const shortOnly = (chip, power) => sx127x(chip) && power > 17;

const presetButtons = (keys, form) => h("div", { className: "presets" }, text.presets,
  keys.map((key) => h("button", { type: "button", onclick: () => form().fill(presets[key]) }, names[key])));

// Radio 1 also shows the pause between transmissions, which counts for both.
// refill tells that DIO1 is wired, so that the radio can send a frame longer than its FIFO.
function radioCard(group, title, { pa, output_curve: curve }, onMode, first, refill) {
  const state = pill(h("span"), false, "-"), reason = h("p", { className: "error" }), unfit = h("p", { className: "warning", hidden: true });
  const hint = h("p", { className: "hint dim" }), power = h("p", { className: "hint" });
  const explained = h("p", { className: "hint dim" }), care = h("p", { className: "hint warning", hidden: true });
  const limitNote = h("p", { className: "hint warning", hidden: true });
  let transmits = false, lowered = false;
  // For a stored power that the chip refuses, the driver takes the next lower
  // one. Its state tells when there is none and the radio only receives.
  function showPower() {
    const wanted = form.value("power"), field = form.stored("power");
    if (wanted === undefined) return;
    const lower = field?.issue && transmits ? (field.options || []).map(([dBm]) => dBm).filter((dBm) => dBm < wanted) : [];
    const sent = lower.length ? Math.max(...lower) : wanted;
    if (sent !== wanted) form.note("power", text.stored + " " + wanted + " dBm, " + text.chipSends + " " + sent + " dBm.");
    const output = behindPa(curve, sent, form.value), behind = pa === "fitted" || output !== null;
    power.textContent = behind ? text.output + ": " + (output === null ? text.notKnown : about(output)) : "";
    explained.textContent = behind ? help.externalPa + (curve.length ? " " + help.paTable : "") : "";
    const cares = [lowered && help.powerLowered, pa === "own" && help.ownPa, shortOnly(form.value("chip"), sent) && help.shortOnly].filter(Boolean).join(" ");
    if (care.textContent !== cares) care.textContent = cares;
    care.hidden = !cares;
    // The points of the board take the place of these two, but a refused value must be seen.
    if (curve.length) for (const key of ["pa_gain", "max_power"]) form.line(key).hidden = !form.refused(key);
  }
  const own = (...keys) => keys.map((key) => group + "." + key), theForm = () => form;
  const page = sheet(title, [h("p", { className: "state" }, state), reason, unfit,
    ...own("enable", "chip", "mode"), hint, ...own("freq", "freq_offset", "pa_gain", "max_power", "power"), power, explained, care,
    ...own("lna_gain", "rx_boost", "cad", "preamble", "bandwidth", "ax25", "truncate"), limitNote, "transmit.tx_timeslot",
    { title: text.loraPart, items: [...own("sf", "sync", "cr"), presetButtons(["vhf", "uhf", "cb"], theForm)] },
    { title: text.fskPart, items: [...own("bitrate", "shaping", "encoding"), presetButtons(["g3ruh", "ais"], theForm)] },
  ]);
  const form = page.add(group, { onEdit: (key, now) => key === "mode" ? usual[now] : null, onDraw: (value) => {
    hint.textContent = help.modeHints[value("mode")] || "";
    const isFsk = [2, 4].includes(value("mode"));
    form.line("ax25").hidden = isFsk; // APRS over FSK is AX.25
    // The FIFO of an SX127x holds 64 bytes. Other chips take longer frames.
    const limited = isFsk && !refill && sx127x(value("chip"));
    form.line("truncate").hidden = limitNote.hidden = !limited;
    limitNote.textContent = limited ? (value("truncate") ? help.longCut : help.longDropped) : "";
    showPower();
    onMode();
  } });
  if (first) page.add("transmit");
  form.card = page.node;
  form.show = (now) => {
    // The device sets the chip up after it has stored the settings. Off with a
    // code is a new start after a failure. The result is not known in both cases.
    const key = now[group + "_unfit"], held = Boolean(now[group + "_held"] && key);
    const starting = !held && (now[group + "_pending"] || (now[group] === "off" && now[group + "_code"]));
    const name = starting ? "off" : now[group], failed = name === "failed", code = now[group + "_code"];
    const only = !starting && !held && now[group + "_rx_only"];
    pill(state, name !== "off" && !failed && !held, held ? radioStates.held : starting ? text.starting : only && !failed ? text.rxOnly : radioStates[name]);
    state.classList.toggle("bad", failed || only || held);
    // Right after a save the device may not have looked at the new settings yet.
    unfit.hidden = !key || starting;
    unfit.classList.toggle("error", held);
    const which = { name: ownLabels[group + "." + key] || labels[key] };
    unfit.textContent = unfit.hidden ? "" : held ? fill(help.unfitHeld, which) : only ? fill(help.unfitReceives, which) : fill(help.unfitUsed, which);
    reason.textContent = failed || only ? (only && !failed ? help.rxOnlyReason + " " : "") +
      (help.radioReasons[code] || help.radioError) + " (" + code + ")" : "";
    transmits = !only && !held && (name === "listening" || name === "paused" || name === "transmitting");
    lowered = now[group + "_power_lowered"];
    showPower();
  };
  return form;
}

// The AIS server is a setting of the IGate, so only a click changes it.
function aisCard() {
  const now = h("p"), message = h("p", { role: "status" });
  const address = aisServer.server + ":" + aisServer.port;
  const use = h("button", { type: "button", onclick: change }, text.useAisServer + " " + address);
  const node = h("section", { className: "card", hidden: true }, h("h2", null, text.aisServer), h("p", { className: "dim" }, help.aisHelp), now, use, message);
  let tag, loaded = false;
  function draw(answer) {
    const [server, port] = ["server", "port"].map((key) => answer.fields.find((field) => field.key === key).value);
    tag = answer.tag;
    now.textContent = text.presentServer + " " + server + ":" + port;
    use.hidden = server + ":" + port === address;
  }
  const fail = (e) => { message.className = "error"; message.textContent = e.message; };
  async function change() {
    use.disabled = true;
    try {
      const answer = await api("PATCH", "settings/server", { values: aisServer }, tag);
      draw(answer);
      message.className = answer.saved ? "dim" : "error";
      message.textContent = words(answer) || (answer.saved ? text.saved : help.notSaved);
    } catch (e) {
      fail(e);
    }
    use.disabled = false;
  }
  node.show = (on) => {
    node.hidden = !on;
    if (on && !loaded) {
      loaded = true;
      get("settings/server").then(draw).catch((e) => { loaded = false; fail(e); });
    }
  };
  return node;
}

export default async function radio(page) {
  // The DIO1 pin of radio 1. Radio 2 does not use one to send.
  const [{ radios }, pins] = await Promise.all([get("system"), get("settings/radio_pins").catch(() => null)]);
  const dio1 = pins?.fields.find((field) => field.key === "irq_pin")?.value >= 0;
  const ais = aisCard(), forms = [];
  const onMode = () => ais.show(forms.some((form) => form.value("mode") === aisMode));
  forms.push(radioCard("radio", text.radio1, radios[0], onMode, true, dio1));
  if (radios[1]) forms.push(radioCard("radio2", text.radio2, radios[1], onMode));
  page.append(...forms.map((form) => form.card), ais);
  poll(page, "radio", 3, (now) => forms.forEach((form) => form.show(now)));
}
