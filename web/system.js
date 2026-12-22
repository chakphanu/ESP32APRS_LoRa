// The device itself: name, login, clock, power, log and display, and what it can do.
import { h, api, card, get, later, poll } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { filterCard, rowsCard } from "./station.js";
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
  return card(text.actions, h("div", { className: "presets" },
    button(text.restart, "restart", { question: text.restartQuestion, done: text.restarting, after: waitForStart }),
    button(text.browserTime, "time", { body: () => ({ utc: Math.round(Date.now() / 1000) }) }),
    button(text.reload, "reload", { done: text.reloaded }),
    button(text.factory, "factory", { question: text.factoryQuestion, done: text.factoryDone })), result,
    h("p", null, h("a", { href: "#/commands" }, text.commands)));
}

export default async function system(page) {
  const has = await get("system");
  const now = h("p");
  poll(page, "gnss", 10, ({ time }) => { now.textContent = text.utc + " " + new Date(time * 1000).toISOString().slice(0, 19).replace("T", " "); });
  const clock = settingsForm("clock", text.clock);
  clock.form.before(now);
  page.append(actions(), settingsForm("device", text.device).node, clock.node,
    settingsForm("web_login", text.login, { warn: () => text.loginWarning }).node);
  if (has.display) page.append(later(text.display, () => settingsForm("display", null, { warn: () => text.displayWarning }).node),
    filterCard("display_filter", text.shown, text.filterHelp));
  page.append(later(text.power, () => h("div", null, h("p", { className: "dim" }, text.powerHelp),
    settingsForm("power", null, { warn: (value) => (value("enable") ? text.powerWarning + recover : "") }).node)),
    later(text.waits, () => h("div", null, h("p", { className: "dim" }, text.waitsHelp), settingsForm("wait", null).node)));
  if (has.log) page.append(later(text.log, () => h("div", null, h("p", { className: "dim" }, text.logHelp), settingsForm("log", null).node)));
  page.append(rowsCard(text.ownPaths, text.ownPathsHelp, 4, (row) => settingsForm("own_path/" + row, null).node, text.ownPath));
}
