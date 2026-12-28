import { h, api, get, poll, hasChanges } from "./core.js";
import { text } from "./text.js";
import { help, language, languageFor, languages } from "./help.js";

// The tabs, with the names that users know from the old pages, in groups: what is used
// often, the APRS station, the network and the device. Each is a module of the same name.
const pages = [["dashboard", "messages"], ["radio", "igate", "digi", "tracker", "wx", "tlm", "sensor"],
  ["wifi", "vpn", "mqtt"], ["mod", "system", "files", "logging", "memory", "about"]];
// The class of each group, which gives its tabs a color in app.css.
const groups = ["often", "station", "network", "device"];
// Pages without a tab of their own, and the tab from which they open.
const inside = { packets: "dashboard", gnss: "dashboard", commands: "system" };
const start = "dashboard";
// A tab has the flag of its name in "system", or the one named here. Without the flag
// of this list the build does not have the page.
const needs = { logging: "log_page" };

const product = "ESP32APRS_LoRa";
const root = document.documentElement;
const main = h("main");
const tabs = h("nav", { ariaLabel: text.menu });
const host = h("small");
// While any station may command the device. Nobody can close it.
const insecure = h("p", { className: "alarm", hidden: true }, help.insecure + " ", h("a", { href: "#/commands" }, text.commands));
const version = h("span");

function toggleTheme() {
  const dark = matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  root.dataset.theme = localStorage.theme = (root.dataset.theme || dark) === "dark" ? "light" : "dark";
}

// The language is a setting of the device. True: the page has to be loaded again for it. The
// browser asks first if there are changes that are not saved.
function useLanguage(chosen) {
  localStorage.lang = languageMenu.value = chosen;
  if (languageFor(chosen) === language) return false;
  location.reload();
  return true;
}

const languageMenu = h("select", { ariaLabel: text.language, title: text.language, onchange: async () => {
  const chosen = languageMenu.value;
  languageMenu.disabled = true;
  try {
    const { tag } = await get("settings/web"), { error } = await api("PATCH", "settings/web", { values: { language: chosen } }, tag);
    if (error) throw new Error(error);
    useLanguage(chosen);
  } catch (e) {
    languageMenu.value = localStorage.lang || "";
    alert(e.message);
  }
  languageMenu.disabled = false;
} }, h("option", { value: "" }, text.auto), Object.entries(languages).map(([value, name]) => h("option", { value }, name)));

let last, shown;

// Another page was chosen, by a tab, a link or the buttons of the browser.
function move() {
  if (location.hash === shown) return; // back after the question
  if (hasChanges() && !confirm(help.leaveQuestion)) location.hash = shown;
  else show();
}

// The tab of the page that is shown.
let current;
function mark(tab) {
  current = tab;
  for (const link of tabs.children) {
    link.ariaCurrent = link.id === "tab-" + tab ? "page" : null;
    // On a phone the row of tabs is wider than the display.
    if (link.ariaCurrent) tabs.scrollLeft = link.offsetLeft - (tabs.clientWidth - link.offsetWidth) / 2;
  }
}

async function show() {
  shown = location.hash;
  const wanted = shown.slice(2);
  const name = Object.hasOwn(inside, wanted) || pages.some((group) => group.includes(wanted)) ? wanted : start, tab = inside[name] || name;
  mark(tab);
  const page = h("div", { className: "page" }, text.loading);
  main.replaceChildren(...(inside[name] ? [h("p", { className: "way" }, h("a", { href: "#/" + tab }, text[tab]), " \u203a " + text[name])] : []), page);
  if (last) last.dispatchEvent(new Event("leave"));
  last = page;
  try {
    const module = await import("./" + name + ".js");
    page.replaceChildren();
    if (page.isConnected) await module.default(page);
  } catch (e) {
    page.replaceChildren(h("div", { className: "card" }, h("p", { className: "error" }, help.pageFailed), h("p", { className: "dim" }, e.message),
      h("button", { type: "button", onclick: show }, text.again)));
  }
}

function drawMenu(system) {
  if (useLanguage(system.language || "")) return;
  document.title = system.host;
  // The name of a new device is that of the product.
  host.textContent = system.host === product ? "" : system.host;
  version.textContent = "V" + system.version;
  const has = (name) => (needs[name] ? system[needs[name]] : system[name] !== false);
  const draw = () => tabs.replaceChildren(...pages.flatMap((names, i) => names.filter(has)
    .map((name) => h("a", { id: "tab-" + name, href: "#/" + name, className: groups[i] }, text[name]))));
  draw();
  // The card of syslog tells whether the page Logging is on, so its tab comes or goes at once.
  addEventListener("logpage", ({ detail }) => { system.log_page = detail; draw(); mark(current); });
  addEventListener("hashchange", move);
  addEventListener("beforeunload", (event) => { if (hasChanges()) event.preventDefault(); });
  poll(insecure, "state", 10, (now) => { insecure.hidden = !now.commands_insecure; });
  show();
}

root.lang = language;
if (localStorage.theme) root.dataset.theme = localStorage.theme;
document.body.append(
  h("header", null, h("h1", null, product, " ", host), h("p", null, h("button", { type: "button", onclick: toggleTheme }, text.theme),
    languageMenu, h("a", { href: "/logout", onclick: () => { delete sessionStorage.login; } }, text.logout))),
  insecure, tabs, main, h("p", { className: "lost" }, help.offline), h("footer", null, product + " Web Configuration ", version));

// The device may be busy for a moment, so ask until it answers.
(async () => {
  for (;;) {
    try { drawMenu(await get("system")); break; } catch (e) { await new Promise((done) => setTimeout(done, 2000)); }
  }
})();
