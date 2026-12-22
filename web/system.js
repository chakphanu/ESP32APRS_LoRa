// The device itself: name, login, clock, power, log and display, and what it can do.
import { h, api, get, poll } from "./core.js";
import { text } from "./text.js";
import { sheet } from "./form.js";
import { filterItems } from "./station.js";
import { ownAddress } from "./reach.js";

const recover = " " + text.reachHelp + " http://" + ownAddress;
const wait = (ms) => new Promise((done) => setTimeout(done, ms));

// The device answers again when it has started. Another address needs the user.
async function waitForStart(say) {
  for (let tries = 0; tries < 20; tries++) {
    await wait(3000);
    try { await get("system"); return say(text.isBack); } catch (e) { /* not yet */ }
  }
  say(text.notBack + recover);
}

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
  const row = (label, help, ...parts) => h("div", { className: "field" }, h("span", null, label), h("div", null, h("div", { className: "presets" }, parts), help && h("small", null, help)));
  const main = sheet(text.systemTitle, [
    "device.host_name", row(text.dateTime, text.dateTimeHelp, now, button(text.timeUpdate, "time", { body: () => ({ utc: Math.round(Date.now() / 1000) }) })),
    "clock.ntp_server", "device.restart_every", "clock.time_zone",
    row(text.control, text.controlHelp, button(text.restart, "restart", { question: text.restartQuestion, done: text.restarting, after: waitForStart }),
      button(text.factory, "factory", { question: text.factoryQuestion, done: text.factoryDone }), button(text.reload, "reload", { done: text.reloaded })),
    result, h("p", null, h("a", { href: "#/commands" }, text.commands)),
  ]);
  main.add("device");
  main.add("clock");

  const login = sheet(text.login, ["web_login.web_user", "web_login.web_password"]);
  login.add("web_login", { warn: () => text.loginWarning });

  const own = (group, ...keys) => keys.map((key) => group + "." + key);
  const power = sheet(text.power, [...own("power", "enable", "power_pin", "power_high", "sleep_time", "standby_delay", "power_mode"),
    h("p", { className: "dim" }, text.powerHelp),
    { title: text.events, className: "many", items: own("wait", "wait_tracker", "wait_telemetry", "wait_weather", "wait_igate", "wait_digi", "wait_wifi") },
    h("p", { className: "dim" }, text.eventsHelp)]);
  power.add("power", { warn: (value) => (value("enable") ? text.powerWarning + recover : "") });
  power.add("wait");
  page.append(main.node, login.node, power.node);

  if (has.log) {
    const log = sheet(text.log, [{ label: text.activate, cells: own("log", "log_tracker", "log_igate", "log_digi", "log_weather") }, "log.log_flash"]);
    log.add("log");
    page.append(log.node);
  }

  const rows = [1, 2, 3, 4], paths = sheet(text.ownPaths, [h("p", { className: "dim" }, text.ownPathsHelp), ...rows.map((n) => "own_path/" + n + ".own_path")]);
  for (const n of rows) paths.add("own_path/" + n, { nameOfRow: "PATH_" + n });
  page.append(paths.node);

  if (has.display) {
    const display = sheet(text.display, [...own("display", "enable", "flip", "show_sent", "show_heard", "head_up", "brightness", "popup_time", "off_after", "popup_distance"),
      { label: text.rxChannel, cells: own("display", "show_radio", "show_inet") }, filterItems("display_filter", text.shown)]);
    display.add("display", { warn: () => text.displayWarning });
    display.add("display_filter");
    page.append(display.node);
  }
}
