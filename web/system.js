// The device itself: name, login, clock, power, log and display, and what it can do.
import { h, api, get, poll } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { filterItems } from "./station.js";
import { reachHelp, waitForStart } from "./reach.js";

// The buttons say below them how it went.
function actions() {
  const result = h("p", { role: "status" });
  const say = (words) => { result.textContent = words; };
  const button = (label, path, { question, body, after, done = text.done }) => h("button", { type: "button", onclick: async () => {
    if (question && !confirm(question)) return;
    say(text.asked);
    try {
      await api("POST", "device/" + path, body && body());
      say(done);
      if (after) await after(say);
    } catch (e) { say(e.message); }
  } }, label);
  return { result, button };
}

export default async function system(page) {
  const has = await get("system");
  const now = h("span"), { result, button } = actions();
  poll(page, "gnss", 10, ({ time }) => { now.textContent = new Date(time * 1000).toISOString().slice(0, 19).replace("T", " ") + " " + text.utc; });
  const row = (label, hint, ...parts) => h("div", { className: "field" }, h("span", null, label), h("div", null, h("div", { className: "presets" }, parts), hint && h("small", null, hint)));
  const main = sheet(text.systemTitle, [
    "device.host_name", row(text.dateTime, help.dateTimeHelp, now, button(text.timeUpdate, "time", { body: () => ({ utc: Math.round(Date.now() / 1000) }) })),
    "clock.ntp_server", "device.restart_every", "clock.time_zone",
    row(text.control, help.controlHelp, button(text.restart, "restart", { question: help.restartQuestion, done: text.restarting, after: waitForStart }),
      button(text.factory, "factory", { question: help.factoryQuestion, done: help.factoryDone }), button(text.reload, "reload", { done: help.reloaded })),
    result, h("p", null, h("a", { href: "#/commands" }, text.commands)),
  ]);
  main.add("device");
  main.add("clock");

  const login = sheet(text.login, ["web_login.web_user", "web_login.web_password"]);
  login.add("web_login", { warn: () => help.loginWarning });

  const own = (group, ...keys) => keys.map((key) => group + "." + key);
  const power = sheet(text.power, [...own("power", "enable", "power_pin", "power_high", "sleep_time", "standby_delay", "power_mode"),
    h("p", { className: "dim" }, help.powerHelp),
    { title: text.events, className: "many", items: own("wait", "wait_tracker", "wait_telemetry", "wait_weather", "wait_igate", "wait_digi", "wait_wifi") },
    h("p", { className: "dim" }, help.eventsHelp)]);
  power.add("power", { warn: (value) => (value("enable") ? help.powerWarning + " " + reachHelp : "") });
  power.add("wait");
  page.append(main.node, login.node, power.node);

  if (has.syslog) {
    const syslog = sheet(text.syslogTitle, [h("p", { className: "dim" }, help.syslogHelp), ...own("syslog", "enable", "server", "port", "level", "log_page")]);
    syslog.add("syslog", { onCurrent: (value) => dispatchEvent(new CustomEvent("logpage", { detail: value("log_page") })) });
    page.append(syslog.node);
  }

  if (has.log) {
    const log = sheet(text.log, [{ label: text.activate, cells: own("log", "log_tracker", "log_igate", "log_digi", "log_weather") }, "log.log_flash"]);
    log.add("log");
    page.append(log.node);
  }

  const rows = [1, 2, 3, 4], paths = sheet(text.ownPaths, [h("p", { className: "dim" }, help.ownPathsHelp), ...rows.map((n) => "own_path/" + n + ".own_path")]);
  for (const n of rows) paths.add("own_path/" + n, { nameOfRow: "PATH_" + n });
  page.append(paths.node);

  if (has.display) {
    const display = sheet(text.display, [...own("display", "enable", "flip", "show_sent", "show_heard", "head_up", "brightness", "popup_time", "off_after", "popup_distance"),
      { label: text.rxChannel, cells: own("display", "show_radio", "show_inet") }, filterItems("display_filter", text.shown)]);
    display.add("display", { warn: () => help.displayWarning });
    display.add("display_filter");
    page.append(display.node);
  }
}
