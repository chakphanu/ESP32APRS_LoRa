// The networks that the device joins, its own network, and Bluetooth.
import { h, card, get, fill } from "./core.js";
import { text } from "./text.js";
import { sheet } from "./form.js";
import { ownAddress, reachHelp } from "./reach.js";

export default async function wifi(page) {
  const throughOwn = location.hostname === ownAddress;
  // Every change reaches the network at once, so each form says what it does to this browser.
  const joinWarning = () => (throughOwn ? "" : text.joinWarning);
  const ownWarning = (value) => (!throughOwn ? "" : value("enable") ? fill(text.ownWarning, { network: value("network"), address: "http://" + ownAddress }) : text.ownOffWarning);
  const section = (title, group, keys, warn) => {
    const part = sheet(title, keys.map((key) => group + "." + key));
    part.add(group, { warn });
    return part.node;
  };
  const stations = [1, 2, 3, 4, 5].map((n) => "wifi_station/" + n);
  const join = sheet(text.staTitle, ["wifi.enable", "wifi.wifi_power", h("p", { className: "dim" }, text.networksHelp),
    ...stations.map((path, i) => ({ title: text.station + (i + 1), items: ["enable", "network", "wifi_password"].map((key) => path + "." + key) }))]);
  for (const group of ["wifi", ...stations]) join.add(group, { warn: joinWarning });
  const { bluetooth } = await get("system");
  page.append(section(text.apTitle, "wifi_own", ["enable", "network", "wifi_password"], ownWarning), join.node);
  if (bluetooth) page.append(section(text.bluetooth, "bluetooth", ["enable", "bt_name", "bt_pin", "bt_service", "bt_receive", "bt_send", "bt_mode"], () => text.afterRestart));
  page.append(card(text.reach, h("p", null, fill(throughOwn ? text.reachOwn : text.reachJoined, { address: location.hostname })),
    h("p", { className: "dim" }, reachHelp)));
}
