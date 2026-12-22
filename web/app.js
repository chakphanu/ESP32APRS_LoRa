import { h, get, poll, hasChanges } from "./core.js";
import { text } from "./text.js";
import { help, language } from "./help.js";

// The tabs, with the names and the order that users know from the old pages. Each is a
// module of the same name.
const pages = ["dashboard", "radio", "igate", "digi", "tracker", "wx", "tlm", "sensor",
  "vpn", "mqtt", "messages", "wifi", "mod", "system", "files", "about"];
// Pages without a tab of their own, and the tab from which they open.
const inside = { packets: "dashboard", gnss: "dashboard", commands: "system" };
const start = "dashboard";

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

// The browser asks first if there are changes that are not saved.
function changeLanguage() {
  localStorage.lang = language === "th" ? "en" : "th";
  location.reload();
}

let last, shown;

// Another page was chosen, by a tab, a link or the buttons of the browser.
function move() {
  if (location.hash === shown) return; // back after the question
  if (hasChanges() && !confirm(help.leaveQuestion)) location.hash = shown;
  else show();
}

async function show() {
  shown = location.hash;
  const wanted = shown.slice(2);
  const name = Object.hasOwn(inside, wanted) || pages.includes(wanted) ? wanted : start, tab = inside[name] || name;
  for (const link of tabs.children) {
    link.ariaCurrent = link.id === "tab-" + tab ? "page" : null;
    // On a phone the row of tabs is wider than the display.
    if (link.ariaCurrent) tabs.scrollLeft = link.offsetLeft - (tabs.clientWidth - link.offsetWidth) / 2;
  }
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
  document.title = system.host;
  // The name of a new device is that of the product.
  host.textContent = system.host === product ? "" : system.host;
  version.textContent = "V" + system.version;
  tabs.replaceChildren(...pages.filter((name) => system[name] !== false).map((name) => h("a", { id: "tab-" + name, href: "#/" + name }, text[name])));
  addEventListener("hashchange", move);
  addEventListener("beforeunload", (event) => { if (hasChanges()) event.preventDefault(); });
  poll(insecure, "state", 10, (now) => { insecure.hidden = !now.commands_insecure; });
  show();
}

root.lang = language;
if (localStorage.theme) root.dataset.theme = localStorage.theme;
document.body.append(
  h("header", null, h("h1", null, product, " ", host), h("p", null, h("button", { type: "button", onclick: toggleTheme }, text.theme),
    h("button", { type: "button", onclick: changeLanguage }, text.language), h("a", { href: "/logout" }, text.logout))),
  insecure, tabs, main, h("p", { className: "lost" }, help.offline), h("footer", null, product + " Web Configuration ", version));

// The device may be busy for a moment, so ask until it answers.
(async () => {
  for (;;) {
    try { drawMenu(await get("system")); break; } catch (e) { await new Promise((done) => setTimeout(done, 2000)); }
  }
})();
