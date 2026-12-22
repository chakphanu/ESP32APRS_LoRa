// The readings of the sensors, and the settings of each.
import { h, card, get, later, poll } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";

// The usual name and unit by the number of the type. The device stores both.
const dust = "\u00b5g/m\u00b3", degrees = "\u00b0C";
const usual = [null, ["Co2", "ppm"], ["CH2O", dust], ["TVOC", dust], ["PM2.5", dust], ["PM10.0", dust], ["Temperature", degrees],
  ["Humidity", "%RH"], ["Pressure", "hPa"], ["WindSpeed", "km/h"], ["WindCourse", "\u00b0"], ["Rain", "mm"],
  ["Luminosity", "W/m\u00b2"], ["SoilTemp", degrees], ["SoilMoisture", "%VWC"], ["WaterTemp", degrees], ["WaterTDS", "ppm"],
  ["WaterLevel", "mm"], ["WaterFlow", "L/min"], ["Voltage", "V"], ["Current", "A"], ["Power", "W"], ["Energy", "Wh"],
  ["Frequency", "Hz"], ["PF", ""], ["Satellite", ""], ["HDOP", ""], ["Battery", "V"], ["BattLevel", "%"]];
// The usual address by the number of the input: CCS811, PZEM and Modbus.
const addresses = { 16: 90, 17: 90, 23: 1, 24: 1000, 25: 1000 };

const reading = (value, { digits, unit }) => (value === null ? text.unknown : value.toFixed(digits) + " " + unit);
const ago = ({ age: s, old }) => (s === null ? text.unknown : (s < 120 ? s + " s" : Math.round(s / 60) + " min") + (old ? ", " + text.old : ""));

export default async function sensors(page) {
  const rows = h("tbody"), none = h("p", { className: "dim", hidden: true }, text.noSensors);
  const table = h("table", null, h("thead", null, h("tr", null,
    [text.oneSensor, text.now, text.averageColumn, text.age].map((name) => h("th", null, name)))), rows);
  page.append(card(text.sensorsNow, table, none, h("p", { className: "dim" }, text.oldHelp)));
  const first = await get("sensors");
  const onEdit = (key, now) => {
    if (key === "type" && usual[now]) return { name: usual[now][0], unit: usual[now][1] };
    if (key === "input") return { address: now >= 10 && now <= 13 ? first.bme_address : addresses[now] || 0 };
  };
  const parts = first.sensors.map((sensor, i) => later("", () =>
    h("div", null, settingsForm("sensor/" + (i + 1), null, { onEdit }).node, h("p", { className: "dim" }, text.sensorHelp))));
  page.append(...parts);

  poll(page, "sensors", 5, (now) => {
    const title = (sensor, i) => i + 1 + " " + sensor.name;
    const shown = now.sensors.map((sensor, i) => sensor.enabled && h("tr", { className: sensor.old ? "old" : "" },
      [title(sensor, i), reading(sensor.value, sensor), reading(sensor.average, sensor), ago(sensor)]
        .map((words) => h("td", null, words)))).filter(Boolean);
    rows.replaceChildren(...shown);
    table.hidden = !(none.hidden = shown.length > 0);
    now.sensors.forEach((sensor, i) => {
      parts[i].firstChild.textContent = text.oneSensor + " " + title(sensor, i) + (sensor.enabled ? "" : " (" + text.off + ")");
    });
  });
}
