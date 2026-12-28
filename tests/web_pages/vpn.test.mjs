// web/vpn.js: the state of the tunnel, and its setup from a .conf file, by the
// free service or by hand.
import assert from "node:assert/strict";
import { document, byId, button, submit, settle, pick, commit } from "./dom.mjs";

let asked = [], works = true, refuse = "", stored = true, questions = [], agree = true;
const key = (c) => c.repeat(43) + "=";
const fresh = { enable: false, server: "", port: 51820, vpn_address: "192.168.1.2", netmask: "255.255.255.0", gateway: "192.168.1.1",
  public_key: "", keepalive: 0, allowed_ips: "", mtu: 0 };
let kept = { ...fresh };
let own = "";
let tunnel = { vpn_state: "online", vpn_handshake: 12, vpn_overlap: false };
// The delay until the device is asked again after a restart.
const wait = setTimeout;
globalThis.setTimeout = (run, ms) => wait(run, ms === 3000 ? 0 : ms);
globalThis.confirm = (question) => { questions.push(question); return agree; };

function group(values) {
  const fields = ["enable", "server", "port", "vpn_address", "netmask", "gateway", "public_key", "private_key", "preshared_key", "keepalive", "allowed_ips", "mtu"].map((name) =>
    (name.endsWith("_key") && name !== "public_key" ? { key: name, set: Boolean(values[name]), max: 44 }
      : name === "port" ? { key: name, value: values[name], min: 1, max: 65534 } : ["keepalive", "mtu"].includes(name) ? { key: name, value: values[name], min: 0, max: name === "mtu" ? 1420 : 65535 }
        : { key: name, value: values[name], ...(name === "enable" ? {} : { max: 44 }) }));
  return fields;
}
globalThis.fetch = async (url, { method, body, headers }) => {
  const sent = body && JSON.parse(body), path = url.replace("/api/v1/", "");
  if (path === "state") return new Response(JSON.stringify(tunnel));
  asked.push([method, path, sent, ...(method === "PATCH" ? [headers["If-Match"]] : [])]);
  if (url.startsWith("http")) {
    if (!works) return new Response("busy", { status: 502 });
    return new Response(JSON.stringify({ Enpoint: "vpn.example:51822", Address: "10.44.2.17", Gateway: "10.44.2.1", PublicKey: key("p"), PrivateKey: key("s") }));
  }
  if (path === "device/id") return new Response(JSON.stringify({ id: "0ABC0001FE7F" }));
  if (path === "device/vpn" && method === "GET") return new Response(JSON.stringify({ public_key: own }));
  if (path === "device/vpn" || path === "device/restart") return new Response("{}");
  if (path === "system") return new Response(JSON.stringify({ version: "9.9" }));
  const now = { ...kept, ...sent?.values };
  if (method === "PATCH" && refuse) {
    return new Response(JSON.stringify({ tag: "7", error: "Refused", fields: group(kept).map((f) => (f.key === refuse ? { ...f, issue: "too_long" } : f)) }), { status: 422 });
  }
  if (method === "PATCH" && stored) kept = now;
  return new Response(JSON.stringify({ tag: "7", saved: method === "PATCH" ? stored : undefined, fields: group(now) }));
};

const vpn = (await import(process.env.WEB + "/vpn.js")).default;
async function open() {
  const page = document.createElement("div");
  document.body.replaceChildren(page);
  vpn(page);
  await settle();
  return page;
}
const all = (page) => [...page.all()];
const links = (page) => all(page).filter((n) => n.tagName === "A").map((n) => n.href);
const cardOf = (page, title) => all(page).find((n) => n.tagName === "SECTION" && n.firstChild.textContent === title);
const fold = (page) => all(page).find((n) => n.tagName === "DETAILS" && n.firstChild.textContent === "Manual fields");
const shown = (page) => [byId("vpn-setup").value, cardOf(page, "WireGuard .conf File").hidden, cardOf(page, "Helper: Free VPN Wireguard for Web Service").hidden, fold(page).open];

// A new device: the .conf file is offered, the fields are folded.
let page = await open();
assert.deepEqual(shown(page), ["conf", false, true, false]);
for (const name of ["server", "port", "vpn_address", "netmask", "gateway", "public_key", "private_key", "preshared_key", "keepalive", "allowed_ips", "mtu"]) {
  let node = byId("vpn-" + name);
  while (node && node !== fold(page)) node = node.parent;
  assert.ok(node, name + " is a manual field");
}
assert.equal(byId("vpn-preshared_key").type, "password");
assert.match(page.textContent, /Preshared Key/);

// The own public key is told, not edited. A new device has none.
const ownKey = () => byId("vpn-own-key");
assert.match(page.textContent, /Public Client Key-/);
own = key("o");
page = await open();
assert.equal(ownKey().textContent, own);
assert.equal(ownKey().tagName, "CODE");

// The state of the tunnel.
assert.match(page.textContent, /StateOnline/);
assert.match(page.textContent, /Last Handshake12 s ago/);
const overlap = all(page).find((n) => n.className === "warning" && n.textContent.includes("overlaps"));
assert.equal(overlap.hidden, true);
asked = [];
button("Reconnect").click();
await settle();
assert.deepEqual(asked, [["POST", "device/vpn", undefined]]);
tunnel = { vpn_state: "no_address", vpn_handshake: null, vpn_overlap: true };
page = await open();
assert.match(page.textContent, /StateNo address/);
assert.match(page.textContent, /No address was found/);
assert.match(page.textContent, /Last Handshake-/);
assert.equal(all(page).find((n) => n.className === "warning" && n.textContent.includes("overlaps")).hidden, false);
tunnel = { vpn_state: "off", vpn_handshake: null, vpn_overlap: false };
page = await open();
assert.equal(button("Reconnect").disabled, true);
tunnel = { vpn_state: "online", vpn_handshake: 7300, vpn_overlap: false };
page = await open();
assert.match(page.textContent, /2 h ago/);

// The free service fills in the form, and nothing is saved by itself.
pick(byId("vpn-setup"), "service");
assert.deepEqual(shown(page), ["service", true, false, false]);
assert.deepEqual(links(page), []);
works = false;
button("New Register").click();
await settle();
assert.match(page.textContent, /did not give the values/);
assert.equal(byId("vpn-vpn_address").value, "192.168.1.2");
works = true;
asked = [];
button("New Register").click();
await settle();
assert.deepEqual(asked[1], ["POST", "http://hs1.hs5tqa.ampr.org:81/wg/create", { name: "0ABC0001FE7F" }]);
assert.ok(!asked.some(([method]) => method === "PATCH"), "the user saves");
assert.deepEqual(["server", "port", "vpn_address", "private_key"].map((name) => byId("vpn-" + name).value), ["vpn.example", "51822", "10.44.2.17", key("s")]);
assert.deepEqual(links(page), ["http://hs2.hs5tqa.ampr.org:28017", "http://vpn.nakhonthai.net:28017"]);
assert.match(page.textContent, /uses the change after a restart/);
assert.equal(fold(page).open, true);
assert.equal(byId("vpn-setup").value, "service");
assert.equal(ownKey().textContent, "Shown after saving");
own = key("n");
submit(byId("vpn-server"));
await settle();
assert.equal(ownKey().textContent, own);
const patched = () => asked.findLast(([method]) => method === "PATCH")[2].values;
assert.equal(patched().private_key, key("s"));
// The service has no preshared key, keepalive, network or MTU: old ones are cleared.
assert.deepEqual(["preshared_key", "keepalive", "allowed_ips", "mtu"].map((name) => patched()[name]), ["", 0, "", 0]);

// The stored values tell which way the device was set up.
page = await open();
assert.deepEqual(shown(page), ["service", true, false, false]);
kept = { ...fresh, server: "vpn.example", public_key: key("p") };
page = await open();
assert.deepEqual(shown(page), ["manual", true, true, true]);
kept = { ...kept, allowed_ips: "10.9.8.1/32", keepalive: 25 };
page = await open();
assert.deepEqual(shown(page), ["conf", false, true, true]);

// A refused value of the form is not left in the closed fold.
refuse = "server";
const field = byId("vpn-server");
pick(field, "other");
submit(field);
await settle();
assert.equal(fold(page).open, true);
refuse = "";

// A .conf file: a summary without its keys, then one question, save and restart.
kept = { ...fresh };
page = await open();
const secrets = [key("a"), key("b"), key("c")];
const conf = ["[Interface]", "PrivateKey = " + secrets[0], "Address = 10.9.8.7/32", "DNS = 10.9.8.53", "[Peer]", "PublicKey = " + secrets[1],
  "PresharedKey = " + secrets[2], "AllowedIPs = 10.9.8.1/32", "Endpoint = hub.example.net:4500"].join("\n");
const none = (words) => {
  for (const value of [...secrets, "10.9.8.53"]) assert.ok(!words.includes(value), "a key or an unused value is shown: " + value);
};
const choose = async (source) => {
  byId("vpn-conf").files = source === undefined ? [] : [{ name: "peer.conf", text: async () => source }];
  commit(byId("vpn-conf"));
  await settle();
};
assert.equal(button("Save and restart").disabled, true);
await choose(conf.replace(secrets[1], "wrong"));
assert.match(page.textContent, /Line 6: PublicKey: This is not a key/);
assert.equal(button("Save and restart").disabled, true);
none(page.textContent);
await choose(conf);
assert.equal(button("Save and restart").disabled, false);
assert.doesNotMatch(page.textContent, /This is not a key\. It has 44/);
assert.match(page.textContent, /Will be savedEnable, Server Address, Server Port, Local Address, Netmask, Gateway, Public Server Key, Private Client Key, Preshared Key, Allowed IPs/);
assert.match(page.textContent, /Left emptyKeepalive/);
// The server and the addresses tell whether it is the right file.
for (const value of ["hub.example.net:4500", "10.9.8.7", "10.9.8.1/32"]) assert.ok(page.textContent.includes(value), value);
assert.match(page.textContent, /Not usedDNS/);
none(page.textContent);
// The key shown belongs to the stored private key, not to the one in the field.
assert.equal(ownKey().textContent, "Shown after saving");
const inFields = (...names) => names.map((name) => byId("vpn-" + name).value);
assert.equal(fold(page).open, true);
assert.deepEqual(inFields("server", "port", "vpn_address", "netmask", "gateway", "public_key", "private_key", "preshared_key"),
  ["hub.example.net", "4500", "10.9.8.7", "255.255.255.0", "10.9.8.1", secrets[1], secrets[0], secrets[2]]);
// A file without a preshared key empties that field, and the old one is removed.
await choose(conf.replace("PresharedKey = " + secrets[2] + "\n", ""));
assert.deepEqual(inFields("preshared_key"), [""]);
assert.match(page.textContent, /Left emptyPreshared Key, Keepalive/);
asked = [];
stored = false;
button("Save and restart").click();
await settle();
assert.equal(asked.find(([method]) => method === "PATCH")[2].values.preshared_key, "");
stored = true;
// A refused file takes the values of the last one out of the fields again.
await choose(conf.replace(secrets[1], "wrong"));
assert.deepEqual(inFields("server", "private_key"), [fresh.server, ""]);
// A value that the user changes in a field is the one that is saved.
await choose(conf);
pick(byId("vpn-port"), "4501");
await settle();

asked = [];
agree = false;
button("Save and restart").click();
await settle();
assert.match(questions.at(-1), /this page is lost/);
none(questions.at(-1));
assert.deepEqual(asked, []);

// The device refuses a value: nothing changes, no restart, and the field is named.
agree = true;
refuse = "server";
button("Save and restart").click();
await settle();
assert.deepEqual(asked.map(([method, path]) => method + " " + path), ["GET settings/vpn", "PATCH settings/vpn"]);
assert.match(page.textContent, /Server Address: Too long\./);
assert.equal(button("Save and restart").disabled, false);
none(page.textContent);
refuse = "";

// In use but not stored: a restart would lose it.
stored = false;
asked = [];
button("Save and restart").click();
await settle();
assert.ok(!asked.some(([, path]) => path === "device/restart"));
assert.match(page.textContent, /not saved/);
stored = true;

asked = [];
button("Save and restart").click();
await settle();
await settle();
assert.equal(ownKey().textContent, own);
assert.deepEqual(asked.slice(0, 4).map(([method, path]) => method + " " + path), ["GET settings/vpn", "PATCH settings/vpn", "POST device/restart", "GET system"]);
assert.equal(asked[1][3], '"7"');
assert.deepEqual(asked[1][2], { values: {
  enable: true, server: "hub.example.net", port: 4501, vpn_address: "10.9.8.7", netmask: "255.255.255.0", gateway: "10.9.8.1",
  public_key: secrets[1], private_key: secrets[0], preshared_key: secrets[2], keepalive: 0, allowed_ips: "10.9.8.1/32", mtu: 0,
} });
assert.match(page.textContent, /The device is back\. V9\.9/);
assert.equal(button("Save and restart").disabled, true);
// The form shows what the device has now.
assert.equal(byId("vpn-server").value, "hub.example.net");
console.log("VPN page passed");
process.exit(0);
