// The WireGuard VPN, and the free service that gives a device its keys.
import { h, card, get, pieces } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";

const service = "http://hs1.hs5tqa.ampr.org:81/wg/create";
const link = (address) => h("a", { target: "_blank", rel: "noreferrer", href: address }, address);

// The service gives each address 10.44.a.b two names that work from anywhere.
function publicLinks(address) {
  const [, , a, b] = /^10\.44\.\d+\.\d+$/.test(address) ? address.split(".").map(Number) : [];
  if (b === undefined) return [];
  const port = a * 10000 + 8000 + b;
  return pieces(text.vpnPublic, { first: link(`http://hs${a}.hs5tqa.ampr.org:${port}`), second: link(`http://vpn.nakhonthai.net:${port}`) });
}

export default function vpn(page) {
  const links = h("p"), result = h("span", { role: "status" });
  const form = settingsForm("vpn", text.vpnTitle, { warn: () => text.vpnWarning, onDraw: (value) => links.replaceChildren(...publicLinks(value("vpn_address") || "")) });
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
        public_key: got.PublicKey, private_key: got.PrivateKey });
      result.textContent = text.vpnFilled;
    } catch (e) {
      result.textContent = text.vpnFailed;
    }
  }
  page.append(form.node, card(text.vpnFree, h("p", null, text.vpnFreeHelp), links,
    h("div", { className: "actions" }, result, h("button", { type: "button", onclick: register }, text.vpnRegister))));
}
