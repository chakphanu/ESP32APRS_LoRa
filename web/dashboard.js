// The state of the device and the stations that it heard, arranged like the old page.
import { h, about, card, deviceTime, facts, get, pill, poll, shortTime, usage } from "./core.js";
import { text, labels, choices, heardColumns, radioModes, wifiModes } from "./text.js";
import { help } from "./help.js";
import { lampCards } from "./lamps.js";
import { showStation, stationName, symbolIcon } from "./heard.js";

const two = (n) => String(Math.floor(n)).padStart(2, "0");
const upTime = (s) => `${Math.floor(s / 86400)}D ${two(s % 86400 / 3600)}:${two(s % 3600 / 60)}:${two(s % 60)}`;
const signed = (n) => (n < 0 ? "" : "+") + n;
const known = (value, unit = "") => (value == null ? text.unknown : value + unit);

function watts(dbm) {
  const mw = 10 ** (dbm / 10);
  return `${signed(dbm)}dBm(${mw >= 1000 ? (mw / 1000).toFixed(2) + "W" : Math.round(mw) + "mW"})`;
}

// The received airtime, also as the part of an hour that it is.
const busy = (ms) => (ms == null ? text.unknown : `${(ms / 1000).toFixed(1)} s (${(ms / 36000).toFixed(2)}%)`);

function radioFacts(radio, first) {
  // Watts only of what comes out toward the antenna.
  const lora = radio.mode === 1, behind = radio.pa === "fitted" || radio.output_estimate;
  const node = facts(first ? text.radioInfo : text.radio2Info,
    [text.frequency, text.modem, "BW", lora ? "SF/CR" : labels.bitrate, labels.power, ...(behind ? [text.output] : []), text.rxGain,
      text.rxAirtime, text.crcErrors]);
  const air = h("span"), errors = h("span");
  node.set(radio.frequency.toFixed(3) + " MHz", radioModes[radio.mode] || radio.mode, radio.bandwidth + " kHz",
    lora ? radio.sf + "/" + radio.cr : radio.bitrate + " kbps", behind || radio.output == null ? signed(radio.power) + "dBm" : watts(radio.power),
    ...(behind ? [radio.output == null ? text.notKnown : about(radio.output)] : []), radio.gain + " dB", air, errors);
  // These two come with the statistics, which are asked for more often.
  node.load = (now) => {
    air.textContent = busy(now?.rx_airtime);
    errors.textContent = now?.crc_errors ?? text.unknown;
  };
  return node;
}

// What the device is called in the air is public. The name of the network it is in is not.
function wifiCard() {
  const node = facts("WiFi", [labels.bt_mode, "SSID", text.rssi]);
  const ssid = h("span"), show = h("button", { type: "button", onclick: async () => {
    show.disabled = true;
    try { ssid.textContent = (await get("device/network")).ssid || text.unknown; show.remove(); } catch (e) { show.disabled = false; }
  } }, text.show);
  let mode, rssi;
  ssid.append(show);
  node.draw = (now) => {
    mode = now.wifi ?? mode;
    rssi = "wifi_rssi" in now ? now.wifi_rssi : rssi;
    node.set(wifiModes[mode], ssid, known(rssi, " dBm"));
  };
  return node;
}

const columns = [
  ["time", (s) => s.time], ["icon"], ["station", stationName], ["path"], ["dx", (s) => s.distance], ["packet", (s) => s.count],
  ["rssi", (s) => s.rssi], ["snr", (s) => s.snr], ["freqErr", (s) => s.freq_error], ["airtime", (s) => s.airtime],
];

function heardTable(page) {
  let list = [], zone = 0, by = 0, down = true, seen;
  const body = h("tbody");
  const none = h("p", { className: "dim" }, help.noPackets);
  const heads = columns.map(([name, value], i) => h("th", { className: name },
    value ? h("button", { type: "button", onclick: () => { down = by === i ? !down : i === 0; by = i; draw(); } }, heardColumns[i]) : heardColumns[i]));
  const whole = (time) => deviceTime(time, zone).slice(0, 19).replace("T", " ");
  // A narrow column may break a path after a comma, and a distance before the bearing.
  const breakable = (words) => words.split(/(?<=[,/])/).map((part, i) => [i > 0 && h("wbr"), part].filter(Boolean));
  // A narrow column may break before the bracket, but not inside a call sign.
  const name = (s) => stationName(s).split(/(?=\()/).map((part, i) => [i > 0 && h("wbr"), h("span", null, part)].filter(Boolean));
  const cell = (name, ...value) => h("td", { className: name }, value);
  // "--" is what a radio did not tell. A packet from the Internet has no signal at all.
  const measured = (s, value) => value ?? (s.radio ? text.unknown : "-");

  // The last way of the packet. The name of a radio is its number.
  const way = ({ radio, path }) => {
    const from = radio ? "RF" + radio : "INET";
    if (!path) return from + ": DIRECT";
    if (/qA|TCPIP/.test(path)) return "INET:" + path.slice(path.lastIndexOf(",") + 1);
    return (path.includes("*") ? `DIGI(${from})` : from) + ": " + path;
  };
  const distance = (s) => {
    if (!s.position) return "-";
    if (s.distance == null) return text.unknown;
    // Digits that the station left out make the position an area.
    return (s.ambiguity ? "~" : "") + s.distance.toFixed(s.ambiguity > 1 ? 0 : 1) + "km/" + s.bearing + "\u00b0";
  };
  function draw() {
    const value = columns[by][1];
    const rank = (a, b) => {
      const x = value(a), y = value(b);
      // A station without the value is always last.
      if (x == null || y == null) return (x == null) - (y == null);
      return (x < y ? -1 : x > y ? 1 : 0) * (down ? -1 : 1);
    };
    heads.forEach((head, i) => { head.ariaSort = i === by ? (down ? "descending" : "ascending") : null; });
    body.replaceChildren(...[...list].sort(rank).map((s) => h("tr", null,
      cell("time", shortTime(s.time, zone)), cell("icon", symbolIcon(s.symbol)),
      cell("station", h("button", { type: "button", className: s.killed ? "link killed" : "link", title: s.killed ? text.killed : text.details, onclick: () => showStation(page, s, whole) }, name(s))),
      cell("path", breakable(way(s))), cell("dx", breakable(distance(s))), cell("packet", s.count),
      cell("rssi", s.rssi ?? "-"), cell("snr", measured(s, s.snr)), cell("freqErr", s.freq_error ?? "-"), cell("airtime", measured(s, s.airtime == null ? null : (s.airtime / 1000).toFixed(2))))));
    none.hidden = list.length > 0;
  }
  const node = card([text.lastHeard + " ", h("a", { href: "#/packets" }, "[RAW]")], h("table", null, h("thead", null, h("tr", null, heads)), body), none);
  node.className = "card heard";
  node.setZone = (hours) => {
    zone = hours;
    heads[0].firstChild.textContent = `${heardColumns[0]} (${signed(hours)})`;
    draw();
  };
  // The number changes when the device has heard something.
  node.update = async (now) => {
    if (now === seen) return;
    seen = now;
    try {
      list = (await get("stations")).stations;
      draw();
    } catch (e) { seen = null; }
  };
  return node;
}

// The table of the stations takes the room of the cards beside it, on request. The
// browser remembers it. A phone has the cards around the table and no button.
function foldButton(board) {
  const button = h("button", { type: "button", className: "fold", onclick: () => set(!board.classList.contains("folded")) });
  const set = (folded) => {
    board.classList.toggle("folded", folded);
    button.textContent = folded ? "\u00bb" : "\u00ab";
    button.title = button.ariaLabel = folded ? text.showSide : text.hideSide;
    localStorage.side = folded ? "folded" : "";
  };
  set(localStorage.side === "folded");
  return button;
}

export default async function dashboard(page) {
  const has = await get("system");
  const top = h("dl", { className: "tiles" });
  const cards = lampCards(page);
  const lamps = (title, names, keys) => {
    const all = names.map((name) => pill(h("button", { type: "button" }), false, name));
    const node = card(title, h("div", { className: "lamps" }, all));
    node.set = (...on) => on.forEach((value, i) => pill(all[i], value, names[i]));
    node.lamps = all;
    cards.add(node, all, keys);
    return node;
  };
  const network = [["APRS-IS", "aprs_is"], has.vpn && ["VPN", "vpn"], has.modem && ["PPPoS", "ppp"], has.mqtt && ["MQTT", "mqtt"]].filter(Boolean);
  const modes = lamps(text.modesEnabled, [text.igate, text.digi, text.wx, text.tracker], ["igate", "digi", "wx", "tracker"]), links = lamps(text.networkStatus, network.map(([name]) => name), network.map(([, key]) => key));
  const counters = facts(text.statistics, ["RADIO RX", "PACKET RX", "PACKET TX", labels.rf_to_inet, labels.inet_to_rf, text.digi, "DROP/ERR"]);
  const gps = facts([text.gpsInfo + " ", h("a", { href: "#/gnss" }, "[View]")], ["LAT", "LON", "ALT", "SAT"]);
  gps.hidden = true;
  const setup = h("div", { className: "side" }), wifi = wifiCard(), heard = heardTable(page);
  // Of the battery, only on a board that has one, and of the sensors in use.
  const tile = ([name, value, kind]) => h("div", null, h("dt", null, name), h("dd", { className: kind || "" }, value));
  const power = h("dl", { className: "tiles power" }), readings = h("dl", { className: "tiles sensors" });
  const powerCard = has.battery && card(text.powerCard, power);
  const sensorCard = card([text.sensorsCard + " ", h("a", { href: "#/sensor" }, "[View]")], readings);
  if (powerCard) powerCard.hidden = true;
  sensorCard.hidden = true;
  const main = h("div", { className: "main" }, [powerCard, sensorCard, heard].filter(Boolean));
  const side = h("div", { className: "side" }, modes, links, counters, gps, setup), board = h("div", { className: "board" }, side, main);
  heard.firstChild.after(foldButton(board));
  page.append(top, board);
  let radios = [], loads = [], sensors = [], device, weather;
  const drawLoads = () => radios.forEach((node, i) => node.load(loads[i]));
  // Of a board with a battery. A row bound on the page Weather wins over what the board measures.
  const battery = () => {
    if (!has.battery) return [];
    const row = (key, name, digits, own) => {
      if (!weather || !(key in weather)) return own != null && [name, own.toFixed(digits)];
      const old = weather.old.includes(key), value = weather[key];
      return [name, value == null ? text.unknown : value.toFixed(digits) + (old ? ", " + text.old : ""), old ? "old" : ""];
    };
    return [row("battery_volt", "VBat(V)", 2, device.battery), row("battery_current", "IBat(A)", 3),
      device.battery_percent != null && ["Batt(%)", device.battery_percent], row("solar_volt", "VSolar(V)", 2)];
  };
  const drawTiles = () => {
    if (!device) return;
    const memory = (used, size) => [usage(used, size), h("small", null, text.memoryParts)];
    // The device gives the free part of the RAM.
    const tiles = [["Up Time", upTime(device.uptime)], ["RAM(KByte)", memory(device.ram_size - device.ram, device.ram_size)],
      device.psram_size && ["PSRAM(KByte)", memory(device.psram_size - device.psram, device.psram_size)],
      ["SPIFFS(KByte)", device.files == null ? "--" : memory(device.files, device.files_size)], device.sd_size && ["SD Card(MByte)", (device.sd_size / 1048576).toFixed(1)],
      ["CPU(Mhz)", device.cpu], ["CPU.Temp(\u00b0C)", known(device.cpu_temperature)]];
    top.replaceChildren(...tiles.filter(Boolean).map(tile));
    if (!powerCard) return;
    const rows = battery().filter(Boolean);
    power.replaceChildren(...rows.map(tile));
    powerCard.hidden = !rows.length;
  };
  const reading = ({ value, digits, unit, old, unlikely }) => (value === null ? text.unknown : value.toFixed(digits) + (unit ? " " + unit : "")) +
    (unlikely ? ", " + text.unlikely : "") + (old ? ", " + text.old : "");
  const drawSensors = () => {
    // A row that the card of the battery shows is not shown a second time.
    const shownAbove = (powerCard && weather?.energy_rows) || [];
    const tiles = sensors.map((sensor, i) => sensor.enabled && !shownAbove.includes(i + 1) &&
      tile([sensor.name || "SENSOR#" + (i + 1), reading(sensor), sensor.old ? "old" : ""])).filter(Boolean);
    readings.replaceChildren(...tiles);
    sensorCard.hidden = !tiles.length;
  };

  poll(page, "dashboard", 60, (now) => {
    device = now;
    drawTiles();
    radios = now.radios.map((radio, i) => radioFacts(radio, !i));
    drawLoads();
    const setups = [...radios];
    if ("fan" in now) setups[0].append(h("dl", null, h("dt", null, text.fan), h("dd", null, `${known(now.fan_temperature, "\u00b0C")}/${now.fan}%`)));
    if (now.server != null) {
      const server = facts("APRS-IS SERVER", ["HOST", "PORT"]);
      server.set(now.server, now.port);
      setups.push(server);
    }
    setups.push(wifi);
    if ("bluetooth" in now) {
      const bluetooth = facts(text.bluetoothInfo, ["Master", labels.bt_name, labels.bt_mode]);
      bluetooth.set(pill(h("span"), now.bluetooth, now.bluetooth ? text.enabled : text.disabled), now.bluetooth_name, choices.bt_mode[now.bluetooth_mode]);
      setups.push(bluetooth);
    }
    setup.replaceChildren(...setups);
    wifi.draw(now);
    heard.setZone(now.time_zone);
    cards.update("dashboard", now);
  });
  poll(page, "state", 5, (now) => {
    modes.set(now.igate, now.digi, now.wx, now.tracker);
    links.set(...network.map(([, key]) => now[key]));
    const part = (key, words) => {
      const lamp = links.lamps[network.findIndex(([, name]) => name === key)];
      lamp.className = "pill part";
      lamp.textContent = words;
    };
    if (now.aprs_is_rx) part("aprs_is", "APRS-IS (RX only)");
    if (now.vpn_waits) part("vpn", "VPN (connecting)");
    cards.update("state", now);
  });
  poll(page, "statistics", 3, (now) => {
    counters.set(now.radio_rx, now.packet_rx, now.packet_tx, now.rf2inet, now.inet2rf, now.digi, now.drop + "/" + now.error);
    loads = now.radios || [];
    drawLoads();
    wifi.draw(now);
    heard.update(now.heard);
    cards.update("statistics", now);
  });
  poll(page, "sensors", 10, (now) => {
    sensors = now.sensors;
    drawSensors();
  });
  if (has.battery)
    poll(page, "weather", 10, (now) => {
      weather = now;
      drawTiles();
      drawSensors();
    });
  poll(page, "gnss", 10, (now) => {
    gps.hidden = !now.enabled;
    gps.set(known(now.lat), known(now.lon), known(now.alt, " m"), known(now.satellites));
  });
}
