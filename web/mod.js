// The ports, the buses and the pins, and what is connected to them.
import { h, get, fill } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { settingsForm, sheet } from "./form.js";
import { ownAddress } from "./reach.js";

const warn = () => fill(help.hardwareWarning, { address: "http://" + ownAddress });
const nameOf = (option) => option || text.neverUsed;
const pins = ["rx_switch_pin", "tx_switch_pin", "reset_pin", "cs_pin", "irq_pin", "busy_pin", "sclk_pin", "miso_pin", "mosi_pin"];
const bus = ["enable", "sda_pin", "scl_pin", "clock"];

function section(title, group, keys, ...after) {
  const part = sheet(title, [...keys.map((key) => group + "." + key), ...after]);
  part.add(group, { warn, nameOf });
  return part.node;
}

function parts(system) {
  // The API counts from 1. The chip counts its ports from 0.
  const uarts = Array.from({ length: system.uarts }, (_, i) => section("UART" + i + " Modify", "uart/" + (i + 1), ["enable", "rx_pin", "tx_pin", "baud_rate"]));
  const signed = h("p", { className: "dim" }, text.byMessage + " ", h("a", { href: "#/commands" }, text.commands));
  return h("div", { className: "columns" }, uarts,
    section("RF GPIO Modify", "radio_pins", pins), system.radio2 && section("RF2 GPIO Modify", "radio2_pins", pins) || null,
    section("I2C_0(OLED) Modify", "i2c/1", bus), system.i2c_buses > 1 ? section("I2C_1 Modify", "i2c/2", bus) : null,
    section("GNSS Modify", "gnss", ["enable", "gnss_port", "gnss_command", "server", "port"]),
    section("MODBUS Modify", "modbus", ["enable", "uart", "modbus_address", "de_pin"]),
    section("External TNC Modify", "tnc", ["enable", "uart_or_usb", "protocol"]),
    section("AT-COMMAND CHANNEL", "commands", ["by_mqtt", "by_bluetooth", "uart_or_usb"], signed),
    system.modem ? section("PPP Over Serial (GSM/4G-LTE)", "modem",
      ["enable", "modem_gnss", "share", "apn", "sim_pin", "rx_pin", "tx_pin", "reset_pin", "reset_high", "reset_time", "modem_uart", "baud_rate"]) : null);
}

export default async function mod(page) {
  const system = await get("system");
  let ports = parts(system), custom;
  page.append(h("p", { className: "dim" }, help.pinsHelp + (system.free_pins?.length ? " " + fill(help.freePins, { pins: system.free_pins.join(", ") }) : "")));
  if (system.wired_pins) {
    const wiring = settingsForm("wiring", text.wiring, { warn, onDraw: () => {
      const now = wiring.stored("custom_wiring")?.value;
      if (now === undefined) return;
      // Once this is saved, the pins of the other parts may be others.
      if (custom !== undefined && now !== custom) {
        const old = ports;
        old.replaceWith(ports = parts(system));
      }
      custom = now;
    } });
    page.append(wiring.node);
  }
  page.append(ports);
}
