// The cards that open at the lamps of the dashboard, and what they share with other pages.
import { h, card, get, loggedIn, pill } from "./core.js";
import { text, labels, aboutRows, weatherUnits, pppStates } from "./text.js";
import { help } from "./help.js";

// Names and values for a <dl>: [name, value, class of the value].
export const rowNodes = (rows) => rows.flatMap(([name, value, kind]) => [h("dt", null, name), h("dd", { className: kind || "" }, value == null || value === "" ? "-" : value)]);

export const modemRows = (now) => [now.modem_maker, now.modem, now.imei, now.imsi, now.operator, now.modem_rssi == null ? "N/A" : now.modem_rssi + " dBm", now.modem_ip, now.modem_gateway]
  .map((value, i) => [aboutRows.modem[i], value]);

// What the link of the modem is doing and why, in one row. Older firmware does not say.
const modemStatus = ({ ppp_state, ppp_reason, ppp_retry }) => (!ppp_state ? []
  : [[text.status, [(pppStates[ppp_state] || ppp_state) + (ppp_retry == null ? "" : ", " + text.nextTry + " " + ppp_retry + " s"),
    help.pppReasons[ppp_reason]].filter(Boolean).join(". ")]]);

export const weatherRows = ({ enabled, old, energy_rows, ...fields }) => Object.keys(fields).map((key) => [labels[key], fields[key] === null ? text.unknown
  : Number(fields[key].toFixed(key === "battery_current" ? 3 : 2)) + " " + weatherUnits[key] + (old.includes(key) ? ", " + text.old : ""), old.includes(key) ? "old" : ""]);

// Each state is: on or not, its word, and the reason if there is one.
export const uplinkState = (now) => [now.aprs_is || now.aprs_is_rx, now.aprs_is ? text.connected : now.aprs_is_rx ? text.rxOnly : now.igate ? text.notConnected : text.off, help.linkStates[now.aprs_is_state]];
const mode = (key) => (now) => [now[key], now[key] ? text.enabled : text.disabled];
const link = (key) => (now) => [now[key], now[key] ? text.connected : now[key + "_waits"] ? text.disconnected : text.notConnected];

const flag = (on) => (on ? text.enabled : text.disabled);
const unit = (value, name) => value == null ? null : value + name;
const server = (own) => [[labels.enable, flag(own.enable)], [labels.server, own.server], [labels.port, own.port]];

// By the key of the lamp. rows() gets the last answers of the polls, and "own" from the paths
// once they were read. They need a login if the card is not "open". What goes on the air is in
// the polls: it is no secret.
const cards = {
  igate: { title: text.igateTitle, state: mode("igate"),
    rows: ({ statistics, dashboard }) => [[labels.callsign, dashboard.igate_call], [labels.rf_to_inet, statistics.rf2inet], [labels.inet_to_rf, statistics.inet2rf]] },
  digi: { title: text.digiTitle, state: mode("digi"),
    rows: ({ statistics, dashboard }) => [[labels.callsign, dashboard.digi_call], [text.repeated, statistics.digi], [labels.repeat_delay, unit(dashboard.digi_delay, " ms")]] },
  wx: { title: text.wxTitle, state: mode("wx"), paths: ["weather"], open: true,
    rows: ({ dashboard }, own) => [[labels.callsign, dashboard.wx_call], [labels.object, dashboard.wx_object], ...(own ? weatherRows(own) : [])] },
  tracker: { title: text.trackerTitle, state: mode("tracker"),
    rows: ({ dashboard }) => [[labels.callsign, dashboard.tracker_call], [labels.object, dashboard.tracker_object], [labels.smart, flag(dashboard.tracker_smart)],
      [labels.interval, unit(dashboard.tracker_interval, " s")]] },
  aprs_is: { title: "APRS-IS SERVER", state: uplinkState,
    rows: ({ dashboard, statistics }) => [["HOST", dashboard.server], ["PORT", dashboard.port], [labels.rf_to_inet, statistics.rf2inet], [labels.inet_to_rf, statistics.inet2rf]] },
  vpn: { title: "VPN", state: link("vpn"), paths: ["settings/vpn"],
    rows: (now, own) => (own ? [...server(own), [labels.vpn_address, own.vpn_address], [labels.gateway, own.gateway]] : []) },
  ppp: { title: text.modemStatus, state: link("ppp"), paths: ["device/about"], rows: (now, own) => [...modemStatus(now.state), ...(own ? modemRows(own) : [])] },
  mqtt: { title: "MQTT", state: link("mqtt"), paths: ["settings/mqtt", "settings/mqtt_topics"], rows: (now, own) => (own ? [...server(own), [labels.topic, own.topic]] : []) },
};
// The settings come as a list of fields.
const valuesOf = (answer) => (answer.fields ? Object.fromEntries(answer.fields.map(({ key, value }) => [key, value])) : answer);
const fresh = 10000; // ms

// One card at a time. The mouse opens it and closes it again. A click, a finger or the keyboard
// opens it to stay, until the next click or Escape.
export function lampCards(page) {
  const now = { state: {}, statistics: {}, dashboard: {} }, got = {};
  let shown, pinned, timer;

  const wait = (run, ms) => { clearTimeout(timer); timer = setTimeout(run, ms); };
  const onKey = (event) => { if (event.key === "Escape") close(); };
  // Not contains(): a button that was pressed may be gone by now.
  const onClick = (event) => { if (!event.composedPath().includes(shown.holder)) close(); };
  function close() {
    clearTimeout(timer);
    pinned = false;
    if (!shown) return;
    shown.lamp.ariaExpanded = "false";
    shown.box.remove();
    shown = null;
    document.body.removeEventListener("keydown", onKey);
    document.body.removeEventListener("click", onClick);
  }
  page.addEventListener("leave", close);

  function draw() {
    const { key, state, list } = shown, [on, words, reason] = cards[key].state(now.state);
    const rows = cards[key].rows(now, got[key]?.own), content = JSON.stringify([on, words, reason, rows]);
    if (content === shown.content) return; // The user may have marked some of it.
    shown.content = content;
    state.replaceChildren(pill(h("span"), on, words), reason || "");
    list.replaceChildren(...rowNodes(rows));
  }

  // The browser asks for the password when an answer needs it. A mouse on its way must not
  // cause that, so without a login there is a button.
  const offer = (mine, problem) => mine.foot.replaceChildren(...(problem ? [h("p", { className: "error" }, problem)] : []),
    h("button", { type: "button", onclick: () => { pinned = true; read(mine); } }, problem ? text.again : text.show));
  async function read(mine) {
    mine.busy = true;
    if (!got[mine.key]) mine.foot.replaceChildren(h("p", { className: "dim" }, text.loading));
    try {
      const answers = [];
      for (const path of cards[mine.key].paths) answers.push(valuesOf(await get(path)));
      got[mine.key] = { at: Date.now(), own: Object.assign({}, ...answers) };
      mine.foot.replaceChildren();
      mine.busy = false;
      if (shown === mine) draw();
    } catch (e) { offer(mine, e.message); }
  }
  // After a refusal it stays busy until the user asks again.
  function refresh() {
    const { paths, open } = cards[shown.key];
    if (!paths || shown.busy || Date.now() - (got[shown.key]?.at || 0) < fresh) return;
    if (open || loggedIn()) return read(shown);
    shown.busy = true;
    offer(shown);
  }

  function show(holder, lamp, key) {
    if (shown?.lamp === lamp) return;
    close();
    const state = h("p", { className: "state" }), list = h("dl"), foot = h("div");
    const box = card(cards[key].title, state, list, foot);
    box.className = "info card";
    box.style.top = lamp.offsetTop + "px";
    shown = { holder, lamp, key, state, list, foot, box };
    lamp.ariaExpanded = "true";
    lamp.after(box); // The next thing for the keyboard and a screen reader.
    document.body.addEventListener("keydown", onKey);
    document.body.addEventListener("click", onClick);
    draw();
    refresh();
  }

  return {
    // The card stands beside the holder of the lamps. A mouse that crosses another lamp on
    // the way to it does not change it.
    add(holder, lamps, keys) {
      const mouse = (node, name, run) => node.addEventListener(name, (event) => { if (event.pointerType === "mouse" && !pinned) run(); });
      mouse(holder, "pointerenter", () => clearTimeout(timer));
      mouse(holder, "pointerleave", () => wait(close, 300));
      lamps.forEach((lamp, i) => {
        lamp.ariaExpanded = "false";
        mouse(lamp, "pointerenter", () => wait(() => show(holder, lamp, keys[i]), 150));
        mouse(lamp, "pointerleave", () => clearTimeout(timer));
        lamp.addEventListener("click", () => {
          if (pinned && shown?.lamp === lamp) return close();
          show(holder, lamp, keys[i]);
          clearTimeout(timer);
          pinned = true;
        });
      });
    },
    update(name, answer) {
      now[name] = answer;
      if (!shown) return;
      draw();
      refresh();
    },
  };
}
