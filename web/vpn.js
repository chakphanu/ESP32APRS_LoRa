// The WireGuard VPN: the state of the tunnel, and three ways to set it up: a
// .conf file, the free service that gives a device its keys, or by hand.
import { h, api, card, get, pieces, poll, words } from "./core.js";
import { text, labels, ownLabels, vpnStates } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";
import { parseWireguard } from "./wg_file.js";
import { reachHelp, waitForStart } from "./reach.js";

const service = "http://hs1.hs5tqa.ampr.org:81/wg/create";
const link = (address) => h("a", { target: "_blank", rel: "noreferrer", href: address }, address);
// The settings that the sheet folds away, in the order of the group.
const manual = ["server", "port", "vpn_address", "netmask", "gateway", "public_key", "private_key", "preshared_key", "keepalive", "allowed_ips", "mtu"];
const labelOf = (key) => ownLabels["vpn." + key] || labels[key];
const row = (name, ...content) => h("div", { className: "field" }, h("span", null, name), h("div", null, content));
const age = (s) => (s < 120 ? s + " s" : s < 7200 ? Math.round(s / 60) + " min" : Math.round(s / 3600) + " h") + " " + text.ago;

// The service gives each address 10.44.a.b two names that work from anywhere.
function publicLinks(address) {
  const [, , a, b] = /^10\.44\.\d+\.\d+$/.test(address) ? address.split(".").map(Number) : [];
  if (b === undefined) return [];
  const port = a * 10000 + 8000 + b;
  return pieces(help.vpnPublic, { first: link(`http://hs${a}.hs5tqa.ampr.org:${port}`), second: link(`http://vpn.nakhonthai.net:${port}`) });
}

// The device stores no way of setup: the values tell which one it was.
function setupOf(value) {
  if (value("keepalive") || value("allowed_ips")) return "conf";
  if (/^10\.44\./.test(value("vpn_address") || "")) return "service";
  return value("public_key") ? "manual" : "conf";
}

export default function vpn(page) {
  // The state of the tunnel.
  const state = h("span", null, "-"), since = h("span", null, "-"), hint = h("small"), told = h("small", { role: "status" });
  const overlap = h("p", { className: "warning", hidden: true }, help.vpnOverlap);
  const again = h("button", { type: "button", disabled: true, onclick: reconnect }, text.vpnReconnect);
  function drawState(now) {
    state.textContent = vpnStates[now.vpn_state] || now.vpn_state || "-";
    since.textContent = now.vpn_handshake == null ? "-" : age(now.vpn_handshake);
    hint.textContent = help.vpnHints[now.vpn_state] || "";
    overlap.hidden = !now.vpn_overlap;
    again.disabled = !now.vpn_state || now.vpn_state === "off";
  }
  async function reconnect() {
    told.textContent = "";
    try {
      await api("POST", "device/vpn");
      told.textContent = text.done;
    } catch (e) {
      told.textContent = e.message;
    }
  }

  // The own public key, worked out by the device from the private key in use.
  const own = h("code", { id: "vpn-own-key" }, "-");
  let ownKey = "";
  function drawKey() {
    // A private key that is not saved yet has another public key.
    own.textContent = form?.value("private_key") === undefined ? ownKey || "-" : help.vpnKeyAfterSave;
  }
  async function loadKey() {
    try {
      ownKey = (await get("device/vpn")).public_key || "";
    } catch (e) {
      ownKey = "";
    }
    drawKey();
  }

  // The settings, and the way to set them up.
  const fold = h("details", null, h("summary", null, text.vpnFields)), links = h("p");
  let chosen = false, hasPeer = false, form;
  const setup = h("select", { id: "vpn-setup", onchange: () => { chosen = true; show(setup.value); } },
    h("option", { value: "conf" }, text.vpnConfFile), h("option", { value: "service" }, text.vpnService), h("option", { value: "manual" }, text.vpnManual));
  const whole = sheet(text.vpnTitle, [row(text.vpnState, state, " ", again, hint, told), row(text.vpnHandshake, since), overlap, "vpn.enable",
    h("div", { className: "field" }, h("label", { htmlFor: "vpn-setup" }, text.vpnSetup), h("div", null, setup)),
    row(text.vpnOwnKey, own, h("small", null, help.vpnOwnKeyHelp)), fold]);
  fold.append(...manual.map((key) => whole.build("vpn." + key)));

  // The .conf file. Its values go into the fields, as those of the free service do.
  let picked;
  const file = h("input", { type: "file", id: "vpn-conf", accept: ".conf", onchange: choose });
  const found = h("div"), said = h("span", { role: "status" });
  const apply = h("button", { type: "button", className: "primary", disabled: true, onclick: saveAndRestart }, text.vpnSaveRestart);
  const confCard = card(text.vpnConfTitle, h("p", null, help.vpnConfHelp), h("label", { htmlFor: "vpn-conf" }, text.file), " ", file, found,
    h("div", { className: "actions" }, said, apply));

  function say(sentence, bad) {
    said.textContent = sentence;
    said.className = bad ? "error" : "";
  }
  // What the file gives: the server and the addresses tell whether it is the right
  // one, the rest, the keys among it, by the names only.
  function summary({ values, ignored }) {
    const empty = (key) => values[key] === "" || (["keepalive", "mtu"].includes(key) && !values[key]);
    const keys = Object.keys(values);
    const plain = [["server", values.server + ":" + values.port], ["vpn_address", values.vpn_address], ["allowed_ips", values.allowed_ips]];
    const names = [[text.vpnSaved, keys.filter((key) => !empty(key)).map(labelOf)], [text.vpnEmpty, keys.filter(empty).map(labelOf)], [text.vpnIgnored, ignored]]
      .filter(([, list]) => list.length).map(([title, list]) => [title, list.join(", ")]);
    return h("dl", null, [...plain.map(([key, value]) => [labelOf(key), value]), ...names].map(([title, words]) => [h("dt", null, title), h("dd", null, words)]));
  }
  async function choose() {
    // The values of the file before this one do not stay in the fields.
    if (picked) await form.reload();
    picked = undefined;
    apply.disabled = true;
    found.replaceChildren();
    say("");
    const [source] = file.files;
    if (!source) return;
    let got;
    try {
      got = parseWireguard(await source.text());
    } catch (e) {
      return say(help.confUnread, true);
    }
    if (file.files[0] !== source) return;
    if (got.refused) {
      const { line, key, fault } = got.refused;
      return say([line && text.line + " " + line, key, help.confFaults[fault]].filter(Boolean).join(": "), true);
    }
    picked = got.values;
    found.replaceChildren(summary(got));
    await form.fill(picked);
    fold.open = true;
    say(help.vpnFilled);
    apply.disabled = false;
  }
  async function saveAndRestart() {
    if (!picked || apply.disabled || !confirm(help.vpnImportQuestion + "\n\n" + reachHelp)) return;
    apply.disabled = file.disabled = true;
    say(text.saving);
    try {
      const { tag } = await get("settings/vpn");
      // As the fields have them now: the user may have changed one.
      const values = Object.fromEntries(Object.keys(picked).map((key) => [key, form.value(key) ?? picked[key]]));
      const answer = await api("PATCH", "settings/vpn", { values }, tag);
      // A refused value leaves all the old ones.
      if (answer.error) say([words(answer), ...answer.fields.filter((f) => f.issue).map((f) => labelOf(f.key) + ": " + help.issues[f.issue])].join(" "), true);
      // In use but not stored: a restart would lose it.
      else if (answer.saved !== true) say(help.notSaved, true);
      else {
        picked = undefined;
        await restart();
      }
    } catch (e) {
      say(e.message, true);
    }
    file.disabled = false;
    apply.disabled = !picked;
  }
  async function restart() {
    try {
      await api("POST", "device/restart");
    } catch (e) {
      return say(help.vpnNoRestart + " " + e.message, true);
    }
    say(text.restarting);
    await waitForStart((sentence) => say(sentence));
    found.replaceChildren();
    file.value = "";
    await form.reload();
  }

  // The free service.
  const result = h("span", { role: "status" });
  async function register() {
    result.textContent = text.vpnAsking;
    try {
      const { id } = await get("device/id");
      const response = await fetch(service, { method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ name: id }), signal: AbortSignal.timeout(20000) });
      const got = await response.json();
      // The service spells it this way.
      const [server, port] = got.Enpoint.split(":");
      await form.fill({ enable: true, server, port: Number(port), vpn_address: got.Address, netmask: "255.255.255.0", gateway: got.Gateway,
        public_key: got.PublicKey, private_key: got.PrivateKey, preshared_key: "", keepalive: 0, allowed_ips: "", mtu: 0 });
      fold.open = true;
      result.textContent = help.vpnFilled;
    } catch (e) {
      result.textContent = help.vpnFailed;
    }
  }
  const freeCard = card(text.vpnFree, h("p", null, help.vpnFreeHelp), links,
    h("div", { className: "actions" }, result, h("button", { type: "button", onclick: register }, text.vpnRegister)));

  function show(way) {
    setup.value = way;
    confCard.hidden = way !== "conf";
    freeCard.hidden = way !== "service";
    // What is stored shows in the fields, except for the free service that fills them itself.
    fold.open = way === "manual" || (way === "conf" && hasPeer);
  }
  show("conf");
  form = whole.add("vpn", {
    warn: () => help.vpnWarning,
    onCurrent: (value) => {
      hasPeer = Boolean(value("public_key"));
      if (!chosen) show(setupOf(value));
      loadKey(); // The private key in use may be another one now.
    },
    onDraw: (value) => {
      drawKey();
      links.replaceChildren(...publicLinks(value("vpn_address") || ""));
      // A refused value must not hide in the closed part.
      if (manual.some((key) => form.refused(key))) fold.open = true;
    },
  });
  page.append(whole.node, confCard, freeCard);
  poll(page, "state", 5, drawState);
}
