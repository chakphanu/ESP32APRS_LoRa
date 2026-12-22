// The ports, the buses and the pins, and what is connected to them.
import { h, get, later } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";
import { ownAddress } from "./reach.js";

const warn = () => text.hardwareWarning + " http://" + ownAddress;
const nameOf = (option) => option || text.neverUsed;
const form = (group) => settingsForm(group, null, { warn, nameOf }).node;
const pins = (...parts) => h("div", null, h("p", { className: "dim" }, text.pinsHelp), parts);
// The API counts from 1. The chip counts its ports from 0.
const ports = (group, name, count) => Array.from({ length: count }, (_, i) => later(name + " " + i, () => form(group + "/" + (i + 1))));

export default async function mod(page) {
  const system = await get("system");
  page.append(settingsForm("gnss", text.gnssPort).node,
    later(text.uarts, () => pins(ports("uart", "UART", system.uarts))),
    later(text.i2cBuses, () => pins(ports("i2c", "I2C", system.i2c_buses))),
    later(text.radioPins, () => pins(form("radio_pins"))));
  if (system.radio2) page.append(later(text.radio2Pins, () => pins(form("radio2_pins"))));
  for (const [group, title] of [["commands", text.commandPorts], ["tnc", text.tnc], ["modbus", text.modbus]]) page.append(later(title, () => form(group)));
  if (system.modem) page.append(later(text.modem, () => pins(form("modem"))));
}
