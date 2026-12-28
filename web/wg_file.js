// Reads the .conf file of wg-quick into the settings of the group "vpn". No DOM
// and no imports, so node runs it as well. The file holds private keys: a refusal
// tells a line number and a name of this list, never a word of the file.

const sections = {
  interface: ["PrivateKey", "Address", "DNS", "MTU", "ListenPort", "Table", "PreUp", "PostUp", "PreDown", "PostDown", "SaveConfig", "FwMark"],
  peer: ["PublicKey", "PresharedKey", "AllowedIPs", "Endpoint", "PersistentKeepalive"],
};
const used = ["PrivateKey", "Address", "MTU", "PublicKey", "PresharedKey", "AllowedIPs", "Endpoint", "PersistentKeepalive"];
const lists = ["Address", "AllowedIPs"]; // These may stand on several lines.
const required = ["PrivateKey", "Address", "PublicKey", "AllowedIPs", "Endpoint"];
const longestName = 31, largestMtu = 1420;

const refuse = (fault, line, key) => { throw { refused: { fault, ...(line ? { line } : {}), ...(key ? { key } : {}) } }; };

const octet = "(0|[1-9]\\d{0,2})";
const ipv4 = new RegExp(`^${octet}\\.${octet}\\.${octet}\\.${octet}(?:/(\\d{1,2}))?$`);
const dotted = (ip) => [24, 16, 8, 0].map((shift) => (ip >>> shift) & 255).join(".");
const maskOf = (prefix) => (prefix ? (0xffffffff << (32 - prefix)) >>> 0 : 0);
const networkOf = (ip, prefix) => (ip & maskOf(prefix)) >>> 0;

// The one IPv4 entry of a list such as "10.0.0.2/32, fd00::2/128". IPv6 is left out.
function oneNetwork(found, key, smallest) {
  let network;
  for (const { value, line } of found) for (const entry of value.split(",").map((part) => part.trim())) {
    if (!entry || entry.includes(":")) continue;
    const parts = ipv4.exec(entry);
    const bytes = parts?.slice(1, 5).map(Number), prefix = Number(parts?.[5] ?? 32);
    if (!parts || bytes.some((byte) => byte > 255) || prefix > 32 || prefix < smallest) refuse("bad_address", line, key);
    if (network) refuse("many", line, key);
    network = { ip: bytes.reduce((ip, byte) => ip * 256 + byte, 0), prefix, line };
  }
  return network || refuse("no_ipv4", found[0].line, key);
}

function read(source) {
  const found = new Map(), ignored = [];
  let section, peers = 0;
  source.replace(/^\ufeff/, "").split("\n").forEach((raw, i) => {
    const line = i + 1, words = raw.split("#")[0].trim();
    if (!words) return;
    const head = /^\[(.*)\]$/.exec(words);
    if (head) {
      section = head[1].trim().toLowerCase();
      if (!Object.hasOwn(sections, section)) refuse("section", line);
      if (section === "peer" && peers++) refuse("second_peer", line);
      return;
    }
    const at = words.indexOf("="), name = words.slice(0, at).trim().toLowerCase();
    const key = at < 0 ? undefined : sections[section]?.find((known) => known.toLowerCase() === name);
    if (!key) refuse("unknown", line);
    if (!used.includes(key)) {
      if (!ignored.includes(key)) ignored.push(key);
      return;
    }
    const value = words.slice(at + 1).trim();
    if (!value) refuse("empty", line, key);
    if (!found.has(key)) found.set(key, []);
    else if (!lists.includes(key)) refuse("twice", line, key);
    found.get(key).push({ value, line });
  });
  const missing = required.find((key) => !found.has(key));
  if (missing) refuse("missing", 0, missing);

  // 32 bytes in base64.
  const keyOf = (name) => {
    const [entry] = found.get(name) || [];
    if (!entry) return "";
    if (!/^[A-Za-z0-9+/]{43}=$/.test(entry.value)) refuse("bad_key", entry.line, name);
    return entry.value;
  };
  const private_key = keyOf("PrivateKey"), public_key = keyOf("PublicKey"), preshared_key = keyOf("PresharedKey");

  const own = oneNetwork(found.get("Address"), "Address", 1);
  const allowed = oneNetwork(found.get("AllowedIPs"), "AllowedIPs", 0);
  // The ESP32 sends by the subnet of the interface, which a single address does not have.
  const prefix = own.prefix === 32 ? 24 : own.prefix, subnet = networkOf(own.ip, prefix);
  let gateway = subnet + 1;
  if (allowed.prefix === 32) {
    if (networkOf(allowed.ip, prefix) !== subnet) refuse("outside", allowed.line, "AllowedIPs");
    gateway = allowed.ip;
  }

  const [end] = found.get("Endpoint");
  const [, server, portWords] = /^([A-Za-z0-9._-]+):(\d+)$/.exec(end.value) || refuse("bad_endpoint", end.line, "Endpoint");
  if (server.length > longestName) refuse("long_name", end.line, "Endpoint");
  const port = Number(portWords);
  // The own port of the device is one higher.
  if (port < 1 || port > 65534) refuse("bad_port", end.line, "Endpoint");

  const [alive] = found.get("PersistentKeepalive") || [];
  let keepalive = 0;
  if (alive && alive.value !== "off") {
    if (!/^\d+$/.test(alive.value) || Number(alive.value) > 65535) refuse("bad_number", alive.line, "PersistentKeepalive");
    keepalive = Number(alive.value);
  }

  const [size] = found.get("MTU") || [];
  if (size && (!/^\d{3,5}$/.test(size.value) || size.value < 576 || size.value > 65535)) refuse("bad_number", size.line, "MTU");

  return {
    values: {
      enable: true, server, port, vpn_address: dotted(own.ip), netmask: dotted(maskOf(prefix)), gateway: dotted(gateway),
      public_key, private_key, preshared_key, keepalive, allowed_ips: dotted(networkOf(allowed.ip, allowed.prefix)) + "/" + allowed.prefix,
      mtu: size ? Math.min(size.value, largestMtu) : 0,
    },
    ignored,
  };
}

// The answer is { values, ignored } with the body for PATCH and the names of the
// lines that are not used, or { refused: { fault, line, key } }; a missing line
// has no number, and a line that is not understood has no name.
export function parseWireguard(source) {
  try {
    return read(source);
  } catch (e) {
    if (e.refused) return e;
    throw e;
  }
}
