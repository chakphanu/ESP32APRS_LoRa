// The networks that the device joins, its own network, and Bluetooth.
import { h, card, get } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { rowsCard } from "./station.js";
import { ownAddress } from "./reach.js";

export default async function wifi(page) {
  const throughOwn = location.hostname === ownAddress;
  // Every change reaches the network at once, so each form says what it does to this browser.
  const joinWarning = () => (throughOwn ? "" : text.joinWarning);
  const ownWarning = (value) => (!throughOwn ? "" : value("enable") ? text.ownWarning + " " + value("network") + ", http://" + ownAddress : text.ownOffWarning);
  page.append(card(text.reach, h("p", null, (throughOwn ? text.reachOwn : text.reachJoined) + " " + location.hostname),
    h("p", { className: "dim" }, text.reachHelp + " http://" + ownAddress)),
    settingsForm("wifi", text.joinNetworks, { warn: joinWarning }).node,
    rowsCard(text.networks, text.networksHelp, 5, (row) => settingsForm("wifi_station/" + row, null, { warn: joinWarning }).node, text.network),
    settingsForm("wifi_own", text.ownNetwork, { warn: ownWarning }).node);
  if ((await get("system")).bluetooth) page.append(settingsForm("bluetooth", text.bluetooth, { warn: () => text.afterRestart }).node);
}
