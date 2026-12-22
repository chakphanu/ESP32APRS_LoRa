import { h, get, poll, pill } from "./core.js";
import { text, states } from "./text.js";

// The pages in the order of the menu. A page with a tab name is still one of
// the old pages; the others are modules of the same name.
const pages = [
  ["dashboard", "DashBoard"], ["messages", "MSG"], ["packets"], ["gnss"], ["radio"], ["igate", "IGATE"], ["digi", "DIGI"],
  ["tracker", "TRACKER"], ["wx"], ["tlm", "TLM"], ["sensor"], ["vpn", "VPN"], ["mqtt", "MQTT"],
  ["wifi", "WiFi"], ["mod", "MOD"], ["system", "System"], ["files", "File"], ["about", "About"],
];
const start = "packets";

const root = document.documentElement;
const main = h("main");
const state = h("div", { className: "state" });
const links = h("div");
const host = h("strong");
const version = h("span");

function toggleTheme() {
  const dark = matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  root.dataset.theme = localStorage.theme = (root.dataset.theme || dark) === "dark" ? "light" : "dark";
}

const burger = h("button", { className: "burger", ariaLabel: text.menu, ariaExpanded: "false",
  onclick: () => openMenu(!document.body.classList.contains("open")) }, "\u2261");
function openMenu(open) {
  document.body.classList.toggle("open", open);
  burger.ariaExpanded = String(open);
}

async function show() {
  const wanted = location.hash.slice(2);
  const name = pages.some((p) => p[0] === wanted && !p[1]) ? wanted : start;
  openMenu(false);
  for (const link of links.children) link.ariaCurrent = link.hash === "#/" + name ? "page" : null;
  const last = main.firstChild;
  const page = h("div", { className: "page" }, text.loading);
  main.replaceChildren(page);
  if (last) last.dispatchEvent(new Event("leave"));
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
  document.title = host.textContent = system.host;
  version.textContent = system.version;
  links.replaceChildren(...pages.filter((p) => system[p[0]] !== false).map(([name, tab]) =>
    h("a", tab ? { href: "/#" + tab, title: text.oldPage } : { href: "#/" + name }, text[name])));
  addEventListener("hashchange", show);
  show();
}

function drawState(now) {
  // Receive only replaces the plain label of the same connection.
  const shown = Object.keys(states).filter((k) => k in now && k !== (now.aprs_is_rx ? "aprs_is" : "aprs_is_rx"));
  state.replaceChildren(...shown.map((k) => pill(h("span"), now[k], states[k])));
}

if (localStorage.theme) root.dataset.theme = localStorage.theme;
document.body.append(
  h("header", null,
    burger,
    host, version, h("button", { onclick: toggleTheme }, text.theme)),
  h("nav", null, state, links), main);

// The device may be busy for a moment, so ask until it answers.
(async () => {
  for (;;) {
    try { drawMenu(await get("system")); break; } catch (e) { await new Promise((done) => setTimeout(done, 2000)); }
  }
  poll(state, "state", 10, drawState);
})();
