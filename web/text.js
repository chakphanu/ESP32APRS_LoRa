// The names on the pages: settings, headings, buttons, options, units and states. They are
// English in every language, as in the old pages. The explanations are in help.en.js.
export const text = {
  menu: "Pages", logout: "[LOG OUT]", theme: "Theme", language: "Language", auto: "Auto", memoryParts: "used/free/total", loading: "Loading...",

  // The names of the tabs.
  dashboard: "DashBoard", messages: "MSG", radio: "Radio", igate: "IGATE", digi: "DIGI", tracker: "TRACKER", wx: "WX", tlm: "TLM",
  sensor: "SENSOR", vpn: "VPN", mqtt: "MQTT", wifi: "WiFi", mod: "MOD", system: "System", logging: "Logging", memory: "Memory", files: "File", about: "About",
  packets: "Packets", gnss: "GNSS",

  chipRam: "Chip RAM (byte)", heapTitle: "Heap (KByte)", memoryUsers: "Who uses it (byte)", stacksTitle: "Stacks (byte)",
  heapUsage: "Heap used/free/total:", heapLeast: "Lowest free since the start:", heapBlock: "Largest free block:",
  heapRestart: "Restart when free is below:", psramUsage: "PSRAM used/free/total:", taskStacks: "Task stacks",
  unknownData: "Unknown fixed data", unknownHeap: "Unknown heap", unknownPsram: "Unknown PSRAM", stackLow: "(low)",

  connected: "Connected", notConnected: "Not connected", disconnected: "Not connected, trying again", pause: "Pause", resume: "Resume", clear: "Clear",

  signal: "Signal", rssi: "RSSI", snr: "SNR", freqError: "Frequency error", source: "Received by",
  livePackets: "Live packets",

  hasFix: "Fix", noFix: "No fix",
  position: "Position", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude", geoid: "Geoid height",
  map: "Map", openMap: "Open", motion: "Motion", speed: "Speed", course: "Course",
  quality: "Quality", fix: "Fix type", satellites: "Satellites used", inView: "Satellites in view", error: "Position error",
  lastFix: "Age of the last fix", time: "Time", utc: "UTC", date: "Date", deviceClock: "Device clock, local time",
  usedByDevice: "Used by the device", sentences: "NMEA sentences", checksum: "Checksum good / bad", talker: "Talker", note: "Receiver text",
  signals: "Satellite signals, dB-Hz", strongest: "Strongest", terminal: "NMEA terminal",
  // By the quality number of the GGA sentence.
  qualities: ["No fix", "GPS", "DGPS", "PPS", "RTK fixed", "RTK float", "Estimated", "Manual", "Simulation"],

  save: "Apply Change", undo: "Undo", again: "Try again", saving: "Saving...", saved: "Saved", unchanged: "(unchanged)", notSet: "(none)", removed: "(removed)", remove: "Remove", advanced: "Advanced",
  wiring: "Board Wiring", radio1: "Radio Module", radio2: "Radio Module 2", loraPart: "LoRa Modem Configuration", fskPart: "GFSK Modem Configuration", presets: "Fill in:", output: "Output after external PA", nearly: "about", notKnown: "not known",
  stored: "Stored", chipSends: "the chip sends",
  starting: "Starting", rxOnly: "Receiving only",
  off: "Off", none: "NONE", average: "average", now: "Now", averageColumn: "Average", age: "Age",
  weatherNow: "Weather now",
  wxTitle: "[WX] Weather Station", sources: "SENSOR: Selection",
  old: "old", unlikely: "out of range", otherQuantity: "other quantity", noteSeen: "Checked",
  sensorsNow: "Readings", powerCard: "Power", sensorsCard: "Sensors", oneSensor: "Sensor", unknown: "--",

  sentOnRf: "Sent", notHeard: "Not heard", ownCall: "Own call", repeated: "Repeated",
  igateTitle: "[IGATE] Internet Gateway Mode", igateFilter: "[IGATE] Filter", positionPart: "POSITION", txChannel: "TX Channel", factorsHelp: "a * v * v + b * v + c", showUnused: "Show unused", telemetryPart: "Telemetry (v=0->8280)",
  phg: "PHG", usualSymbols: "Usual symbols",
  phgParts: ["Radio TX Power", "Height", "Antenna Gain", "Antenna/Direction"],
  toInet: "Filter RF to Internet", toRf: "Filter Internet to RF",
  numbers: "Channel A1 to A5",
  bits: "Channel B1 to B8",
  channel: "Channel",

  aisServer: "Server for AIS",
  presentServer: "Present server:", useAisServer: "Use",

  reach: "How to reach the device",
  bluetooth: "Bluetooth Master (BLE)",
  vpnOwnKey: "Public Client Key", vpnFree: "Helper: Free VPN Wireguard for Web Service", vpnRegister: "New Register",
  vpnAsking: "Asking...",
  vpnSetup: "Setup", vpnConfFile: ".conf file", vpnService: "Free service", vpnManual: "Manual", vpnFields: "Manual fields",
  vpnConfTitle: "WireGuard .conf File", vpnSaveRestart: "Save and restart", vpnSaved: "Will be saved", vpnEmpty: "Left empty", vpnIgnored: "Not used",
  vpnState: "State", vpnHandshake: "Last Handshake", ago: "ago", vpnReconnect: "Reconnect",

  commands: "Signed commands", thisDevice: "This device", deviceId: "Device ID", key: "Key", signatures: "Signatures used", nextBatch: "Next batch",
  noKey: "None yet",
  runCommands: "Commands by APRS message",
  newKey: "New public key", storeKey: "Store the key",
  batch: "Batch", line: "Line",
  sendBatch: "Send a batch to another device",
  batchText: "Batch",
  batchTo: "To",
  pace: "Time between messages", paces: ["10 s, for SF12", "5 s", "2 s, for SF9 and faster"],
  send: "Send", stop: "Stop", messagesSent: "messages sent", partsAsked: "requests for missing parts", lastAnswer: "Last answer:",
  confirmTrial: "Keep the new settings",
  heardDevice: "I have heard the device",
  confirmLine: "Confirmation",
  restart: "REBOOT", reload: "Load Default", factory: "Factory Reset",
  asked: "Asking...", done: "Done.", restarting: "Restarting...",
  login: "Web Authentication", display: "Display Setting", shown: "Filter popup display", power: "Power Save Mode", log: "Log File",
  ownPaths: "PATH USER Define",
  neverUsed: "Not set",
  digiTitle: "[DIGI] Digital Repeater Mode", digiFilter: "Filter repeater", trackerTitle: "[TRACKER] Tracker Position Mode",
  option: "Option",
  smartPart: "Smart beacon configuration", tlmTitle: "System Telemetry", sensorTitle: "Sensor Config", sampling: "Sample",
  vpnTitle: "Wireguard Configuration", mqttTitle: "MQTT Configuration", syslogTitle: "Syslog", logTitle: "Debug Log", search: "Search",
  topicFlag: "Topic Flag",
  apTitle: "WiFi Access Point", staTitle: "WiFi Multi Station", station: "WiFi Station #", byMessage: "Commands by an APRS message:",
  systemTitle: "System Setting", dateTime: "LOCAL DATE/TIME",
  timeUpdate: "Time Update", control: "SYSTEM CONTROL",
  events: "Event Activate (For Mode C)",
  activate: "Activate",
  rxChannel: "RX Channel", modesEnabled: "Modes Enabled", networkStatus: "Network Status", statistics: "STATISTICS", gpsInfo: "GPS Info",
  radioInfo: "Radio Info", radio2Info: "Radio#2 Info", bluetoothInfo: "Bluetooth", lastHeard: "LAST HEARD", frequency: "Frequency",
  modem: "Modem", rxGain: "RX Gain", fan: "Fan", enabled: "Enabled", disabled: "Disabled",
  show: "Show", hideSide: "Hide side panel", showSide: "Show side panel", details: "Show the last packet", killed: "no longer in use", packetType: "Type", packetSource: "Source",
  destination: "Destination", packetPath: "Path", symbol: "Symbol", distance: "Distance", comment: "Comment", messageTo: "To",
  telemetry: "Telemetry", sentAs: "sent as", packetLength: "Length", bytes: "bytes", unparsed: "Not readable", approximate: "(approximate)",
  close: "Close",
  airtime: "Airtime", rxAirtime: "RX airtime (60 min)", crcErrors: "CRC error", signalStats: "Signal statistics",
  frames: "Direct / digipeated", rssiRange: "RSSI min / avg / max", snrRange: "SNR min / avg / max", totalAirtime: "Total airtime",
  messageTitle: "Message Configuration", chatTitle: "CHAT MESSAGE", chatTo: "TO:", chatText: "MSG:",

  totalSpace: "Total space:", usedSpace: "Used space:", download: "DOWNLOAD", view: "VIEW",
  deleteFile: "Delete the file",
  ramLog: "RAM LOG", clearLog: "CLEAR RAM LOG",
  sdCard: "SD Card", noCard: "Not detected / Not mounted",
  uploadTitle: "UPLOAD FILE", upload: "UPLOAD", file: "File:",
  systemInfo: "System Information", developer: "Developer/Support Information", wifiStatus: "WiFi Status", modemStatus: "PPPoS Status", status: "Status:", nextTry: "next try in",
  manualUpdate: "Manual Firmware Update", supportFirmware: "Support Firmware:", firmwareUpload: "Firmware UpLoad",
  onlineUpdate: "OTA Online Firmware Update", firmwareFile: "Firmware File:", currentVersion: "Current Version:",
  checkVersion: "Check New Version", firmwareUpdate: "Firmware Update", checking: "Checking...",
  newVersion: "New version available:", sending: "Sending the file...",
};

// The columns of the heard stations. The first one gets the time zone.
export const heardColumns = ["Time", "ICON", "Callsign", "VIA LAST PATH", "DX", "PACKET", "RSSI (dBm)", "SNR (dB)", "FreqErr (Hz)", "Airtime (s)"];
// By the number of the setting.
export const radioModes = ["NONE", "LoRa", "GFSK_G3RUH", "AIS", "(G)FSK"];
export const wifiModes = ["OFF", "AP", "STA", "AP+STA"];
export const packetTypes = { position: "Position", object: "Object", item: "Item", message: "Message", status: "Status", weather: "Weather", telemetry: "Telemetry", query: "Query", thirdparty: "Third party" };

export const chatColumns = ["Time", "Callsign", "Message", "ACK", "msgID"];
// What the ACK column shows for a state, and what it means.
export const chatStates = { waiting: ["2/3", "tries left"], received: ["RX", "received"], sent: ["TX", "sent"], failed: ["TF", "failed"] };

// The page Memory: the parts of the chip, and the columns of its tables.
export const memoryParts = { code: "Code in RAM", data: "Fixed data", used: "Heap used", free: "Heap free", system: "Cache and system", sram: "SRAM of the chip" };
export const memoryKinds = { fixed: "Fixed", heap: "Heap", psram: "PSRAM" };
export const userColumns = ["Owner", "Byte", "Share", "Kind"];
export const stackColumns = ["Task", "Used at most", "Size", "Free"];

export const aboutRows = {
  system: ["Hardware Version:", "Firmware Version:", "RF Module:", "ESP32 Model:", "Revision:", "Chip ID:", "Flash:", "PSRAM in Chip (eFuse):", "PSRAM used/free/total:", "FILE SYSTEM used/free/total:", "Last Restart:", "Last Crash:"],
  wifi: ["Mode:", "MAC:", "Channel:", "TX Power:", "SSID:", "Local IP:", "Gateway IP:", "DNS:"],
  modem: ["Manufacturer:", "Model:", "IMEI:", "IMSI:", "Operator:", "RSSI:", "IP:", "Gateway:"],
};
export const author = [["Author:", "Mr.Somkiat Nakhonthai"], ["Callsign:", "HS5TQA,Atten,Nakhonthai"], ["Country:", "Bangkok,Thailand"],
  ["Github:", "https://github.com/nakhonthai", "https://github.com/nakhonthai"], ["Youtube:", "https://www.youtube.com/@HS5TQA", "https://www.youtube.com/@HS5TQA"],
  ["Facebook:", "https://www.facebook.com/atten", "https://www.facebook.com/atten"], ["Chat:", "Telegram: @HS5TQA", "https://t.me/HS5TQA"], ["", "WeChat: HS5TQA"],
  ["Sponsors:", "https://github.com/sponsors/nakhonthai", "https://github.com/sponsors/nakhonthai"], ["Donate:", "https://www.paypal.me/0hs5tqa0", "https://www.paypal.me/0hs5tqa0"]];

export const fileColumns = ["FILE NAME", "SIZE(Byte)", "DATE TIME", "DELETE", "DOWNLOAD"];
export const logColumns = ["RAM LOG", "ROWS", "OLDEST", "NEWEST", "VIEW", "DOWNLOAD"];

export const commandModes = { off: "Off", signed: "Require signed", insecure: "Insecure (no identity check)" };

export const radioStates = {
  off: "Off", listening: "Receiving", paused: "Changing over", transmitting: "Transmitting", failed: "Failed", held: "Waiting",
};

export const presets = { uhf: "UHF", vhf: "VHF", cb: "AS923", g3ruh: "G3RUH", ais: "AIS" };

// By the key of a setting.
// The groups of settings that name a pin.
export const pinUsers = { radio_pins: "RF", radio2_pins: "RF2", uart: "UART", i2c: "I2C_", modbus: "MODBUS", modem: "PPP", power: "PWR GPIO" };

export const labels = {
  log_page: "Logging page", enable: "Enable", chip: "Chip Type", mode: "Modem", freq: "Frequency", freq_offset: "Offset Freq", power: "TX Power (internal PA)",
  pa_gain: "PA", max_power: "Max Power", lna_gain: "LNA", rx_boost: "RX Boost",
  bandwidth: "BW", preamble: "Preamble Length", sf: "Spread Factor", cr: "Coding Rate", sync: "Sync Word",
  ax25: "AX.25 Protocol", truncate: "Truncate Long Frames", cad: "CAD", bitrate: "Baud Rate", shaping: "Shaping", encoding: "Encoding",
  callsign: "Station Callsign", ssid: "Station SSID", object: "Item/Obj Name", comment: "Text Comment", path: "PATH", interval: "Interval",
  timestamp: "Time Stamp", via_rf: "RF1", via_rf2: "RF2", via_inet: "Internet",
  use_gnss: "Location", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude",
  type: "Type", name: "Name", unit: "Unit", input: "PORT", address: "Addr/Reg/GPIO", sample_time: "Read every",
  average_time: "Average", factor_a: "a", factor_b: "b", factor_c: "c",
  wind_dir: "Wind Course", wind_speed: "Wind Speed", wind_gust: "Wind Gust", temperature: "Temperature", rain: "Rain 1hr",
  rain_24h: "Rain 24hr", rain_midnight: "Rain Midnight", humidity: "Humidity", pressure: "Barometric",
  luminosity: "Luminosity", snow: "Snow", soil_temp: "Soil Temperature", soil_moisture: "Soil Humidity",
  water_temp: "Water Temperature", water_tds: "Water TDS", water_level: "Water Level", pm25: "PM 2.5",
  pm10: "PM 10", co2: "Co2", ch2o: "CH2O", tvoc: "TVOC", uv: "UV", sound: "SOUND", battery_volt: "VBAT",
  battery_current: "IBAT", solar_volt: "VSOLAR",
  rf_to_inet: "RF2INET", inet_to_rf: "INET2RF", server_filter: "Server Filter",
  names_interval: "Info Interval", counter: "Sensor Type", state: "Type", active_high: "Active",
  compress: "Compress", mice_type: "Mic-E Type", send_altitude: "Altitude", ask_rssi: "RSSI Request",
  ask_snr: "SNR Request", ask_freq_error: "Frequency Error Request",
  smart: "Smart Beacon", symbol_moving: "Move Symbol", symbol_standing: "Stop Symbol", slow_speed: "Low Speed",
  fast_speed: "High Speed", standing_interval: "Slow Interval", moving_interval: "Max Interval",
  turn_interval: "Min Interval", turn_angle: "Min Angle",
  backup: "Auto Enable", repeat_delay: "Repeat Delay",
  beacon: "Beacon", symbol: "Station Symbol", phg: "PHG Text", status: "Text Status", status_interval: "Text Status Interval",
  telemetry_every: "Interval", pass_message: "Message", pass_position: "Position", pass_object: "Object", pass_item: "Item",
  pass_weather: "Weather", pass_telemetry: "Telemetry", pass_status: "Status", pass_query: "Query", pass_buoy: "Buoy", pass_mice: "Mic-E", pass_thirdparty: "Third party", pass_all: "ALL",
  sensor: "Sensor", precision: "Precision", factor: "Factor", offset: "Offset",
  vpn_address: "Local Address", netmask: "Netmask", gateway: "Gateway", public_key: "Public Server Key", private_key: "Private Client Key",
  preshared_key: "Preshared Key", keepalive: "Keepalive", allowed_ips: "Allowed IPs", mtu: "MTU",
  user: "User", password: "Password", topic: "Topic", subscribe: "Subscription", mqtt_packets: "TNC", mqtt_weather: "Weather",
  wifi_power: "WiFi RF Power", network: "WiFi SSID", wifi_password: "WiFi PASSWORD",
  bt_mode: "MODE", bt_name: "NAME", bt_pin: "PIN", bt_power: "RF Power", bt_service: "UUID", bt_receive: "UUID RX", bt_send: "UUID TX",
  baud_rate: "Baudrate", rx_pin: "RX GPIO", tx_pin: "TX GPIO", sda_pin: "SDA GPIO", scl_pin: "SCL GPIO", clock: "Frequency",
  uart: "PORT", modbus_address: "Address", de_pin: "DE", uart_or_usb: "PORT", protocol: "MODE", by_mqtt: "MQTT", by_bluetooth: "BLUETOOTH",
  gnss_port: "PORT", gnss_command: "AT Command", cs_pin: "NSS/CS GPIO", reset_pin: "RESET GPIO", irq_pin: "IRQ/DIO1 GPIO", busy_pin: "BUSY/DIO0 GPIO",
  rx_switch_pin: "RX ANTENNA", tx_switch_pin: "TX ANTENNA", sclk_pin: "SCLK GPIO", miso_pin: "MISO GPIO", mosi_pin: "MOSI GPIO",
  apn: "APN", sim_pin: "PIN", modem_uart: "PORT", reset_high: "Active", reset_time: "RESET DELAY",
  modem_gnss: "GNSS", share: "NAPT",
  host_name: "Host Name", restart_every: "Auto REBOOT", web_user: "Web USER", web_password: "Web PASSWORD", language: "Language", time_zone: "Time Zone", ntp_server: "NTP Host",
  own_path: "PATH_1 to PATH_4", power_mode: "Power Mode", sleep_time: "Sleep Interval", standby_delay: "StandBy Delay", custom_wiring: "Custom wiring", power_pin: "PWR GPIO", power_high: "Output Active",
  wait_tracker: "Tracker", wait_igate: "IGate", wait_digi: "Digi", wait_weather: "Weather", wait_telemetry: "Telemetry", wait_wifi: "WiFi",
  log_tracker: "Tracker", log_igate: "IGate", log_digi: "DIGI", log_weather: "Weather", log_flash: "Save to flash",
  flip: "Flip Rotate", brightness: "TFT Brightness", off_after: "OLED/TFT Sleep", popup_time: "Popup Delay", popup_distance: "Filter DX", show_sent: "TX Display", show_heard: "RX Display",
  show_radio: "RF", show_inet: "Internet", head_up: "Head Up",
  message_call: "My Callsign", encrypt: "Encryption", aes_key: "AES Key", retries: "Send Retry", ack_timeout: "Send Timeout",
  tx_timeslot: "TX Time Slot", server: "Server Host", port: "Server Port", level: "Level",
};
// Where the old page has another word for a setting that several groups have.
export const ownLabels = {
  "weather.object": "Object Name", "radio2.mode": "Modem Mode", "radio2.bandwidth": "Band Width", "tracker_position.symbol": "Symbol Icon",
  "telemetry.interval": "Data Interval", "telemetry_number.name": "Parameter", "telemetry_bit.name": "Parameter",
  "vpn.server": "Server Address", "mqtt.server": "Server Address", "syslog.server": "Server Address", "wifi.enable": "WiFi STA Enable", "wifi_own.network": "WiFi AP SSID",
  "wifi_own.wifi_password": "WiFi AP PASSWORD", "commands.uart_or_usb": "UART PORT", "gnss.server": "TCP Host", "gnss.port": "TCP Port",
  "display.enable": "OLED/TFT Enable",
};

// By the phase of the modem link in the answer of the device (ppp_state).
export const pppStates = { off: "Off", starting: "Starting", online: "Online", stopping: "Stopping", waiting: "Waiting" };

// By the state of the tunnel in the answer of the device (vpn_state).
export const vpnStates = { off: "Off", waiting: "Waiting", connecting: "Connecting", online: "Online", offline: "Offline", no_address: "No address", bad_key: "Bad key" };

// By the number of the option. LOW and HIGH, Fix and GPS are those of a switch.
export const choices = {
  counter: ["None", "Packets heard", "Packets to the Internet", "Packets to the radio", "Packets repeated", "Packets dropped", "Free memory",
    "Battery voltage", "CPU temperature", "WiFi signal", "Modem signal"],
  state: ["None", "IGate on", "Digipeater on", "Weather station on", "Not used", "Connected to APRS-IS", "VPN connected", "Modem connected", "MQTT connected"],
  bt_mode: ["None", "TNC2", "KISS", "AT"],
  level: ["Error", "Warning", "Info", "Debug"],
  power_mode: ["A=PWR Off", "B=Light Sleep(WiFi/PWR Off)", "C=Deep Sleep(All Off)"],
  use_gnss: ["Fix", "GPS"],
  active_high: ["LOW", "HIGH"],
  power_high: ["LOW", "HIGH"],
  reset_high: ["LOW", "HIGH"],
  uart: ["None", "UART 0", "UART 1", "UART 2"],
  uart_or_usb: ["None", "UART 0", "UART 1", "UART 2", "USB"],
  gnss_port: ["None", "UART 0", "UART 1", "UART 2", "Server"],
  modem_uart: ["UART 0", "UART 1", "UART 2"],
  protocol: ["None", "KISS", "TNC2", "Yaesu"],
  mice_type: ["Emergency", "Priority", "Special", "Committed", "Returning", "In service", "En route", "Off duty", "Off, no Mic-E"],
  path: ["Off", "DST-TRACE 1", "DST-TRACE 2", "DST-TRACE 3", "DST-TRACE 4", "TRACE1-1", "TRACE2-2", "TRACE3-3", "WIDE1-1",
    "RFONLY", "RELAY", "GATE", "ECHO", "User defined 1", "User defined 2", "User defined 3", "User defined 4"],
  type: ["None", "CO2", "Formaldehyde", "TVOC", "PM 2.5", "PM 10", "Temperature", "Humidity", "Pressure", "Wind speed",
    "Wind direction", "Rain", "Solar radiation", "Soil temperature", "Soil moisture", "Water temperature",
    "Dissolved solids in water", "Water level", "Water flow", "Voltage", "Current", "Power", "Energy", "Frequency",
    "Power factor", "Satellites", "HDOP", "Battery voltage", "Battery level", "UV index", "Sound level", "Snow", "Other"],
  input: ["UART 0, CSV", "UART 1, CSV", "Analog pin", "I2C 0", "I2C 1", "Counter 0", "Counter 1", "Digital pin", "M701, Modbus",
    "M702, Modbus", "BME280, I2C 0", "BME280, I2C 1", "BMP280, I2C 0", "BMP280, I2C 1", "Si7021, I2C 0", "Si7021, I2C 1",
    "CCS811, I2C 0", "CCS811, I2C 1", "GNSS satellites", "GNSS HDOP", "SHTxx, I2C 0", "SHTxx, I2C 1", "Battery of the device",
    "PZEM", "Modbus, 16 bit", "Modbus, 32 bit", "DS18x20, 1-Wire", "INA219, I2C 0", "INA219, I2C 1", "MCP342x, I2C 0",
    "CPU temperature", "ADS1115, I2C 0", "ADS1115, I2C 1", "AHT20, I2C 0", "AHT20, I2C 1"],
};

const symbols = [
  ["/-", "House"], ["/r", "Antenna"], ["/_", "Weather station"], ["/#", "Digipeater"], ["/&", "Gateway"], ["Lz", "LoRa IGate"], ["L&", "LoRa gateway"], ["L#", "LoRa digipeater"],
  ["/>", "Car"], ["/[", "Person"], ["/b", "Bicycle"], ["/<", "Motorcycle"], ["/v", "Van"], ["/k", "Truck"], ["/u", "Large truck"], ["/j", "Jeep"],
  ["/f", "Fire engine"], ["/a", "Ambulance"], ["/;", "Camp"], ["/s", "Ship"], ["/Y", "Sailing boat"], ["/'", "Small aircraft"], ["/X", "Helicopter"], ["/O", "Balloon"],
  ["\\>", "Car, standing"],
];
// The setting of a new device comes first.
const factory = { igate_beacon: "Lz", digi_beacon: "L#", symbol: "/[", symbol_moving: "/>", symbol_standing: "\\>" };
export const usualSymbols = (group, key) => {
  const first = factory[group] || factory[key];
  return first && key.startsWith("symbol") ? [...symbols].sort((a, b) => (b[0] === first) - (a[0] === first)) : [];
};

// By the first digit from the end of a PHG text.
export const directions = ["Omni", "NE", "E", "SE", "S", "SW", "W", "NW", "N"];

// By the key of a weather field.
export const weatherUnits = {
  wind_dir: "\u00b0", wind_speed: "km/h", wind_gust: "km/h", temperature: "\u00b0C", rain: "mm", rain_24h: "mm",
  rain_midnight: "mm", humidity: "%", pressure: "hPa", luminosity: "W/m\u00b2", snow: "mm", soil_temp: "\u00b0C",
  soil_moisture: "%", water_temp: "\u00b0C", water_tds: "ppm", water_level: "mm", pm25: "\u00b5g/m\u00b3",
  pm10: "\u00b5g/m\u00b3", co2: "ppm", ch2o: "\u00b5g/m\u00b3", tvoc: "\u00b5g/m\u00b3", uv: "", sound: "dB",
  battery_volt: "V", battery_current: "A", solar_volt: "V",
};

// What becomes of a signed batch that was sent.
export const sendStates = {
  sending: "Sending", waiting: "Waiting for the answer", answered: "Answered", refused: "Refused", no_answer: "No answer",
  cancelled: "Stopped", confirming: "Sending the confirmation",
};
