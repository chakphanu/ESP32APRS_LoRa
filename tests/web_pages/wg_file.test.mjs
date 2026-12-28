// web/wg_file.js: reads a wg-quick .conf file, and names what is wrong with it
// without repeating any value of the file.
import assert from "node:assert/strict";

const { parseWireguard } = await import(process.env.WEB + "/wg_file.js");

// Made-up keys, 44 characters each.
const key = (c) => c.repeat(43) + "=";
const secret = key("s"), shared = key("h"), peer = key("p");
const lines = {
  head: "[Interface]", own: "PrivateKey = " + secret, address: "Address = 10.9.8.7/32",
  peer: "[Peer]", server: "PublicKey = " + peer, psk: "PresharedKey = " + shared,
  allowed: "AllowedIPs = 10.9.8.1/32", end: "Endpoint = vpn.example.net:51820", alive: "PersistentKeepalive = 25",
};
const file = (changes = {}, extra = []) => Object.values({ ...lines, ...changes }).filter((line) => line !== "").concat(extra).join("\n");
const full = {
  enable: true, server: "vpn.example.net", port: 51820, vpn_address: "10.9.8.7", netmask: "255.255.255.0", gateway: "10.9.8.1",
  public_key: peer, private_key: secret, preshared_key: shared, keepalive: 25, allowed_ips: "10.9.8.1/32", mtu: 0,
};

// A /32 address: the device needs a subnet, so it gets the /24 around it.
let got = parseWireguard(file());
assert.deepEqual(got, { values: full, ignored: [] });
assert.deepEqual(Object.keys(got.values), Object.keys(full), "the order of the group");

// Without a preshared key and a keepalive.
got = parseWireguard(file({ psk: "", alive: "" }));
assert.deepEqual(got.values, { ...full, preshared_key: "", keepalive: 0 });
assert.equal(parseWireguard(file({ alive: "PersistentKeepalive = off" })).values.keepalive, 0);

// Comments, CR LF, a byte order mark, other letter case, IPv6 entries, lines that are not used.
got = parseWireguard("\ufeff# home\r\n" + [
  "[interface]", "privatekey=" + secret, "Address = fd00::7/128, 10.9.8.7/24", "Address = fd00::8/128", "DNS = 10.9.8.1",
  "mtu = 1280", "ListenPort = 51000", "PostUp = echo # never run", "postup = echo", "", "[PEER]  # the server",
  "PublicKey = " + peer, "AllowedIPs = ::/0", "AllowedIPs = 10.9.8.9/24", "Endpoint = 203.0.113.5:443",
].join("\r\n"));
assert.deepEqual(got.values, { ...full, server: "203.0.113.5", port: 443, gateway: "10.9.8.1", preshared_key: "", keepalive: 0, allowed_ips: "10.9.8.0/24", mtu: 1280 });
assert.deepEqual(got.ignored, ["DNS", "ListenPort", "PostUp"]);

// The size of a packet in the tunnel. The device goes no higher than 1420.
const mtu = (value) => parseWireguard(file({ address: lines.address + "\nMTU = " + value }));
assert.deepEqual([576, 1280, 1420, 1500, 9000].map((size) => mtu(size).values.mtu), [576, 1280, 1420, 1420, 1420]);
for (const wrong of ["0", "575", "65536", "-1", "1280.5", "big"]) assert.deepEqual(mtu(wrong), { refused: { fault: "bad_number", line: 4, key: "MTU" } }, wrong);

// Netmask and gateway.
const net = (address, allowed) => {
  const { values, refused } = parseWireguard(file({ address: "Address = " + address, allowed: "AllowedIPs = " + allowed }));
  return refused || [values.vpn_address, values.netmask, values.gateway, values.allowed_ips];
};
assert.deepEqual(net("10.9.8.7", "10.9.8.1"), ["10.9.8.7", "255.255.255.0", "10.9.8.1", "10.9.8.1/32"]);
assert.deepEqual(net("10.9.8.7/32", "0.0.0.0/0"), ["10.9.8.7", "255.255.255.0", "10.9.8.1", "0.0.0.0/0"]);
assert.deepEqual(net("10.9.8.7/16", "10.9.200.1/32"), ["10.9.8.7", "255.255.0.0", "10.9.200.1", "10.9.200.1/32"]);
assert.deepEqual(net("10.9.8.130/25", "192.168.0.0/16"), ["10.9.8.130", "255.255.255.128", "10.9.8.129", "192.168.0.0/16"]);
assert.deepEqual(net("10.9.8.7/32", "10.9.7.1/32"), { fault: "outside", line: 7, key: "AllowedIPs" });

// What is refused, with the line and the name. Nothing of the file comes back.
const refused = (source, fault, line, name) => {
  const result = parseWireguard(source);
  assert.deepEqual(result, { refused: { fault, ...(line ? { line } : {}), ...(name ? { key: name } : {}) } }, fault + " " + name);
};
refused(file({ own: "PrivateKey = " + secret.slice(1) }), "bad_key", 2, "PrivateKey");
refused(file({ server: "PublicKey = hello" }), "bad_key", 5, "PublicKey");
refused(file({ psk: "PresharedKey = " + shared + "x" }), "bad_key", 6, "PresharedKey");
refused(file({ psk: "PresharedKey =" }), "empty", 6, "PresharedKey");
for (const [name, at] of [["own", "PrivateKey"], ["address", "Address"], ["server", "PublicKey"], ["allowed", "AllowedIPs"], ["end", "Endpoint"]])
  refused(file({ [name]: "" }), "missing", 0, at);
refused(file({}, ["[Peer]", "PublicKey = " + peer]), "second_peer", 10);
refused(file({}, ["[Extra]"]), "section", 10);
refused(file({}, ["Endpoint = vpn.example.net:51820"]), "twice", 10, "Endpoint");
refused(file({ allowed: "AllowedIPs = 10.9.8.1/32, 192.168.5.0/24" }), "many", 7, "AllowedIPs");
refused(file({}, ["AllowedIPs = 192.168.5.0/24"]), "many", 10, "AllowedIPs");
refused(file({ address: "Address = 10.9.8.7/32, 10.9.9.7/32" }), "many", 3, "Address");
refused(file({ allowed: "AllowedIPs = ::/0" }), "no_ipv4", 7, "AllowedIPs");
refused(file({ address: "Address = fd00::1/64" }), "no_ipv4", 3, "Address");
for (const wrong of ["10.9.8.256/32", "10.9.8.7/33", "10.9.8.7/0", "10.9.08.7", "name"])
  refused(file({ address: "Address = " + wrong }), "bad_address", 3, "Address");
refused(file({ allowed: "AllowedIPs = 10.9.8.1/x" }), "bad_address", 7, "AllowedIPs");
for (const wrong of ["vpn.example.net", "[fd00::1]:51820", "fd00::1:51820", "vpn example:1", ":51820"])
  refused(file({ end: "Endpoint = " + wrong }), "bad_endpoint", 8, "Endpoint");
assert.equal(parseWireguard(file({ end: "Endpoint = " + "n".repeat(31) + ":1" })).values.server.length, 31);
refused(file({ end: "Endpoint = " + "n".repeat(32) + ":1" }), "long_name", 8, "Endpoint");
for (const port of [0, 65535, 70000]) refused(file({ end: "Endpoint = vpn.example.net:" + port }), "bad_port", 8, "Endpoint");
for (const wrong of ["65536", "-1", "often"]) refused(file({ alive: "PersistentKeepalive = " + wrong }), "bad_number", 9, "PersistentKeepalive");

// A line that is not understood may be a key by mistake, so only its number is told.
refused(file({}, [secret]), "unknown", 10);
refused(file({}, ["PresharedKy = " + shared]), "unknown", 10);
refused(file({}, ["PrivateKey = " + secret]), "unknown", 10);
refused(secret + "\n" + file(), "unknown", 1);
refused("", "missing", 0, "PrivateKey");

console.log("WireGuard file parser passed");
