import { h, get } from "./core.js";
import { text } from "./text.js";

// The tabs, with the names and the order that users know from the old pages. One
// with a second name is still an old page; the others are modules of the same name.
const pages = [
  ["dashboard", "DashBoard"], ["radio"], ["igate"], ["digi"], ["tracker"], ["wx"], ["tlm"], ["sensor"],
  ["vpn"], ["mqtt"], ["messages", "MSG"], ["wifi"], ["mod"], ["system"], ["files", "File"], ["about", "About"],
];
// Pages without a tab of their own, and the tab from which they open.
const inside = { packets: "dashboard", gnss: "dashboard", commands: "system" };
const start = "packets";

const product = "ESP32APRS_LoRa";
const root = document.documentElement;
const main = h("main");
const tabs = h("nav", { ariaLabel: text.menu });
const host = h("small");
const version = h("span");

function toggleTheme() {
  const dark = matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  root.dataset.theme = localStorage.theme = (root.dataset.theme || dark) === "dark" ? "light" : "dark";
}

const address = ([name, old]) => (old ? "/#" + old : "#/" + name);
let last;

async function show() {
  const wanted = location.hash.slice(2);
  const name = inside[wanted] || pages.some((p) => p[0] === wanted && !p[1]) ? wanted : start;
  const tab = pages.find((p) => p[0] === (inside[name] || name));
  for (const link of tabs.children) {
    link.ariaCurrent = link.id === "tab-" + tab[0] ? "page" : null;
    // On a phone the row of tabs is wider than the display.
    if (link.ariaCurrent) tabs.scrollLeft = link.offsetLeft - (tabs.clientWidth - link.offsetWidth) / 2;
  }
  const page = h("div", { className: "page" }, text.loading);
  main.replaceChildren(...(inside[name] ? [h("p", { className: "way" }, h("a", { href: address(tab) }, text[tab[0]]), " \u203a " + text[name])] : []), page);
  if (last) last.dispatchEvent(new Event("leave"));
  last = page;
  try {
    const module = await import("./" + name + ".js");
    page.replaceChildren();
    if (page.isConnected) await module.default(page);
  } catch (e) {
    page.replaceChildren(h("div", { className: "card" }, h("p", { className: "error" }, text.pageFailed),
      h("button", { type: "button", onclick: show }, text.again)));
  }
}

function drawMenu(system) {
  document.title = system.host;
  // The name of a new device is that of the product.
  host.textContent = system.host === product ? "" : system.host;
  version.textContent = "V" + system.version;
  tabs.replaceChildren(...pages.filter((p) => system[p[0]] !== false).map((p) => h("a", { id: "tab-" + p[0], href: address(p) }, text[p[0]])));
  addEventListener("hashchange", show);
  show();
}

if (localStorage.theme) root.dataset.theme = localStorage.theme;
document.body.append(
  h("header", null, h("h1", null, product, " ", host), h("p", null, h("button", { type: "button", onclick: toggleTheme }, text.theme), h("a", { href: "/logout" }, text.logout))),
  tabs, main, h("footer", null, product + " Web Configuration ", version));

// The device may be busy for a moment, so ask until it answers.
(async () => {
  for (;;) {
    try { drawMenu(await get("system")); break; } catch (e) { await new Promise((done) => setTimeout(done, 2000)); }
  }
})();
