// web/vpn.js: the free service fills in the form, and nothing is saved by itself.
import assert from "node:assert/strict";
import { document, byId, button, submit, settle } from "./dom.mjs";

let asked = [], works = true;
const key = (c) => c.repeat(43) + "=";
globalThis.fetch = async (url, { method, body }) => {
  const sent = body && JSON.parse(body);
  asked.push([method, url, sent]);
  if (url.startsWith("http")) {
    if (!works) return new Response("busy", { status: 502 });
    return new Response(JSON.stringify({ Enpoint: "vpn.example:51822", Address: "10.44.2.17", Gateway: "10.44.2.1", PublicKey: key("p"), PrivateKey: key("s") }));
  }
  if (url.endsWith("device/id")) return new Response(JSON.stringify({ id: "0ABC0001FE7F" }));
  const now = { enable: false, server: "", port: 1, vpn_address: "192.168.1.2", netmask: "", gateway: "", public_key: "", ...sent?.values };
  const fields = Object.keys(now).filter((name) => name !== "private_key").map((name) =>
    (name === "port" ? { key: name, value: now[name], min: 1, max: 65534 } : { key: name, value: now[name], ...(name === "enable" ? {} : { max: 44 }) }));
  return new Response(JSON.stringify({ tag: "1", saved: method === "PATCH" || undefined, fields: [...fields, { key: "private_key", set: Boolean(now.private_key), max: 44 }] }));
};
const page = document.createElement("div");
document.body.replaceChildren(page);
(await import(process.env.WEB + "/vpn.js")).default(page);
await settle();
const links = () => [...page.all()].filter((n) => n.tagName === "A").map((n) => n.href);
assert.deepEqual(links(), []);
works = false;
button("Get the values").click();
await settle();
assert.match(page.textContent, /did not give the values/);
assert.equal(byId("vpn-vpn_address").value, "192.168.1.2");
works = true;
asked = [];
button("Get the values").click();
await settle();
assert.deepEqual(asked[1], ["POST", "http://hs1.hs5tqa.ampr.org:81/wg/create", { name: "0ABC0001FE7F" }]);
assert.ok(!asked.some(([method]) => method === "PATCH"), "the user saves");
assert.deepEqual(["server", "port", "vpn_address", "private_key"].map((name) => byId("vpn-" + name).value), ["vpn.example", "51822", "10.44.2.17", key("s")]);
assert.deepEqual(links(), ["http://hs2.hs5tqa.ampr.org:28017", "http://vpn.nakhonthai.net:28017"]);
assert.match(page.textContent, /uses the change after a restart/);
submit(byId("vpn-server"));
await settle();
assert.equal(asked.at(-1)[2].values.private_key, key("s"));
console.log("VPN page passed");
process.exit(0);
