// Every text the new pages show. A translation needs to change only this file.
export const text = {
  menu: "Pages", logout: "[LOG OUT]", theme: "Theme", loading: "Loading...", offline: "The device does not answer. The page shows the last values.",
  pageFailed: "The page could not be loaded.",
  notReached: "The device does not answer. Check that this browser is still in its network, then try again.",
  notLoggedIn: "You are not logged in, or the user or password is wrong. Try again and enter those of the page System.",
  leaveQuestion: "The changes on this page are not saved. Leave it all the same?",
  jobLost: "The device has started something else meanwhile. Try again.",

  // The names of the tabs.
  dashboard: "DashBoard", messages: "MSG", radio: "Radio", igate: "IGATE", digi: "DIGI", tracker: "TRACKER", wx: "WX", tlm: "TLM",
  sensor: "SENSOR", vpn: "VPN", mqtt: "MQTT", wifi: "WiFi", mod: "MOD", system: "System", files: "File", about: "About",
  packets: "Packets", gnss: "GNSS",

  connected: "Connected", notConnected: "Not connected", disconnected: "Not connected, trying again", streamFull: "Too many browsers watch this, trying again", pause: "Pause", resume: "Resume", clear: "Clear",

  signal: "Signal", rssi: "RSSI", snr: "SNR", freqError: "Frequency error", source: "Received by",
  livePackets: "Live packets", noPackets: "Waiting for packets. They appear here when the radio receives them.",

  gnssOff: "The GNSS receiver is off. Turn it on under {link}.", hasFix: "Fix", noFix: "No fix",
  position: "Position", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude", geoid: "Geoid height",
  map: "Map", openMap: "Open", motion: "Motion", speed: "Speed", course: "Course",
  quality: "Quality", fix: "Fix type", satellites: "Satellites used", inView: "Satellites in view", error: "Position error",
  lastFix: "Age of the last fix", time: "Time", utc: "UTC", date: "Date", deviceClock: "Device clock, local time",
  usedByDevice: "Used by the device", sentences: "NMEA sentences", checksum: "Checksum good / bad", talker: "Talker", note: "Receiver text",
  signals: "Satellite signals, dB-Hz", noSignals: "Waiting for GSV sentences.", strongest: "Strongest", terminal: "NMEA terminal",
  // By the quality number of the GGA sentence.
  qualities: ["No fix", "GPS", "DGPS", "PPS", "RTK fixed", "RTK float", "Estimated", "Manual", "Simulation"],

  save: "Apply Change", undo: "Undo", again: "Try again", saving: "Saving...", saved: "Saved", unchanged: "(unchanged)", notSet: "(none)", removed: "(removed)", remove: "Remove", advanced: "Advanced",
  notSaved: "In use now, but not saved: it is lost after a restart. Save again.",
  savedPart: "Saved, except what you changed meanwhile.", savedRest: "The other changes are saved.",
  radio1: "Radio Module", radio2: "Radio Module 2", loraPart: "LoRa Modem Configuration", fskPart: "GFSK Modem Configuration", presets: "Fill in:", output: "Output with the amplifier:",
  stored: "Stored", chipSends: "the chip sends",
  starting: "Starting", rxOnly: "Receiving only", rxOnlyReason: "Nothing is transmitted.", radioError: "The radio reported an error.",
  off: "Off", none: "NONE", average: "average", now: "Now", averageColumn: "Average", age: "Age",
  weatherNow: "Weather now", weatherOff: "The weather report is off. The values are shown all the same.",
  noFields: "No field has a sensor yet. Choose them above.", wxTitle: "[WX] Weather Station", sources: "SENSOR: Selection",
  old: "old", oldHelp: "Old means that the sensor should have given a newer value by now. Reports leave it out.",
  weatherHelp: "The values as the next report sends them. It leaves out the old ones. The gust is the highest of the last five reports.",
  sourcesHelp: "Each field takes the newest value of a sensor or its average.",
  sensorsNow: "Readings", oneSensor: "Sensor", noSensors: "No sensor is on yet. Turn one on above.", notServed: "This input has no reading for this sensor.", unknown: "--",

  igateTitle: "[IGATE] Internet Gateway Mode", igateFilter: "[IGATE] Filter", positionPart: "POSITION", txChannel: "TX Channel", factorsHelp: "a * v * v + b * v + c", showUnused: "Show unused", telemetryPart: "Telemetry (v=0->8280)",
  phg: "PHG", usualSymbols: "Usual symbols",
  phgParts: ["Radio TX Power", "Height", "Antenna Gain", "Antenna/Direction"],
  toInet: "Filter RF to Internet", toRf: "Filter Internet to RF",
  numbers: "Channel A1 to A5", numbersHelp: "The device sends a whole number v from 0 to 255. A receiver shows a * v * v + b * v + c.",
  bits: "Channel B1 to B8", bitsHelp: "A receiver shows the unit for a bit that is active.",
  filterHelp: "A packet passes when one of its kinds is on.",
  channel: "Channel",
  channelsHelp: "The station sends (reading * factor + offset) * 10 ^ precision as a whole number v from 0 to 8280. A receiver shows a * v * v + b * v + c.",

  aisServer: "Server for AIS", aisHelp: "Ships are sent to an APRS-IS server of their own. It replaces the server of the IGate.",
  presentServer: "Present server:", useAisServer: "Use",

  reach: "How to reach the device", reachOwn: "This browser is in the network of the device itself, at {address}",
  reachJoined: "This browser reaches the device at {address}",
  reachHelp: "If you lose the device, press its reset button or switch it off and on. Its own network is then on for at least a minute, also when it is off. Join it and open {address}",
  bluetooth: "Bluetooth Master (BLE)",
  networksHelp: "The device joins one of the networks that are on.",
  joinWarning: "Used at once. The device may leave the present network, and then this page no longer answers. It gets another address in another network: the display or the router shows it. See below for the case that no network works.",
  ownWarning: "Used at once. You are in this network and lose the connection. Join it again and open the page: {network}, {address}",
  ownOffWarning: "Used at once. You are in this network and lose the connection. The device can then only be reached in a network that it has joined.",
  vpnWarning: "The VPN uses the change after a restart. If this browser reaches the device through the VPN and a value is wrong, the device can then only be reached in its WiFi network.",
  vpnFree: "Helper: Free VPN Wireguard for Web Service", vpnRegister: "New Register",
  vpnFreeHelp: "The service at hs5tqa.ampr.org gives the device a VPN address. It gets the hardware address of the device as its name and knows the private key. The browser needs the Internet for it. Check the values above, save them and restart the device.",
  vpnAsking: "Asking...", vpnFilled: "The values are filled in above. They are not saved yet.", vpnFailed: "The service did not give the values.",
  vpnPublic: "This address can be reached from everywhere at {first} {second}",
  afterRestart: "Bluetooth uses the change after a restart.",

  insecure: "Any station can change and restart this device by APRS message.",
  commands: "Signed commands", thisDevice: "This device", deviceId: "Device ID", key: "Key", signatures: "Signatures used", nextBatch: "Next batch",
  noKey: "None yet", keyFailed: "The memory cannot be read. Do not store a key now.",
  factoryPassword: "Set a web password of your own first, on the page System. With the factory password anybody in the network could store a key.",
  commandsHelp: "This device can run AT commands from APRS messages. Everybody can read a command that is signed with your key, but nobody can change it. This page takes the place of the old MESSAGE switch under AT-COMMAND CHANNEL. Make the key and sign with tools/signed_at.py. The private key never belongs on a web page.",
  runCommands: "Commands by APRS message",
  runCommandsHelp: "Off: every message is only text. Require signed: only commands with your signature run. Insecure: commands of every station run.",
  insecureQuestion: "Let every station command this device?\n\nAny station, by RF or through APRS-IS, can then change and restart this device, and read the settings that it can change. Nobody checks who sends a command, and call signs can be faked.",
  leftInsecure: "Saved, with all settings that are in use now. Other stations may have changed some of them: look through the pages, or load a settings file that you trust.",
  privateKey: "This is a private key. It was not sent. Keep it off every web page. If you have ever sent it, make a new key and store the new public key in every device.",
  newKey: "New public key", newKeyHelp: "The line that signed_at.py export prints. It replaces the present key.", storeKey: "Store the key", keyStored: "The key is stored.",
  batch: "Batch", line: "Line", oldReturn: "The old settings return by themselves in about {minutes} min.",
  sendBatch: "Send a batch to another device", sendHelp: "This device sends the messages one by one and repeats what the other device asks for. It needs no key.",
  batchText: "Batch", batchHelp: "Everything that signed_at.py sign --tnc2 prints, signed for the message call sign of this device.",
  batchTo: "To", batchToHelp: "Only needed for a batch that was signed without --tnc2.",
  pace: "Time between messages", paces: ["10 s, for SF12", "5 s", "2 s, for SF9 and faster"], paceHelp: "A digipeater repeats every message and needs the time.",
  send: "Send", stop: "Stop", messagesSent: "messages sent", partsAsked: "requests for missing parts", lastAnswer: "Last answer:",
  confirmTrial: "Keep the new settings",
  plainTrial: "A command without a signature tries new settings. Choose Off, or save anything, and the old ones come back at once.",
  confirmWarning: "Anybody can fake the answer above. Keep the new settings only after you have heard the device itself with them. If you do not hear it, do nothing: the old settings return 10 minutes after the change.",
  heardDevice: "I have heard the device", heardHelp: "For example its beacon, with the new settings.",
  confirmLine: "Confirmation", confirmLineHelp: "The line that signed_at.py confirm prints for this batch.",
  hardwareWarning: "Restart the device under System after the save. Until then it may use only a part of the change. If you cannot reach it afterwards, press its reset button or switch it off and on. Its own network is then on for at least a minute. Join it and open {address}",
  restart: "REBOOT", reload: "Load Default", factory: "Factory Reset",
  asked: "Asking...", done: "Done.", restarting: "Restarting...", isBack: "The device is back. V{version}", notBack: "The device does not answer.",
  reloaded: "Done. Restart the device, so that every part of it uses the settings.",
  restartQuestion: "Restart the device now?",
  factoryQuestion: "Replace all settings by those of a new device and restart? The WiFi networks, the login and the VPN are lost too. Download the settings on the page File first if you may want them back.",
  factoryDone: "Restarting with the factory settings. The device leaves the present network: join its own one, which has the name and the password of a new device.",
  login: "Web Authentication", display: "Display Setting", shown: "Filter popup display", power: "Power Save Mode", log: "Log File",
  loginWarning: "The browser asks for the new user and password after the save. Write them down first.",
  displayWarning: "On, off and the turned picture need a restart.",
  powerHelp: "Mode A only switches the other parts off, so WiFi stays on. Mode B sleeps without WiFi until the radio hears something, the time is over or the button is pressed. Mode C sleeps deeply for the whole time and then starts again; the log in the memory is lost.",
  powerWarning: "In mode B and C the device cannot be reached while it sleeps. It stays awake only for the StandBy Delay, so this must be long enough to log in and change the settings.",
  ownPaths: "PATH USER Define", ownPathsHelp: "For the choice of the path of a report. Such as WIDE1-1,WIDE2-1.",
  pinsHelp: "-1 stands for no pin. The pins of the flash memory are refused.", neverUsed: "Not set",
  digiTitle: "[DIGI] Digital Repeater Mode", digiFilter: "Filter repeater", trackerTitle: "[TRACKER] Tracker Position Mode",
  option: "Option", optionHelp: "Altitude sends the height. Another station of this kind answers a request with what it measured.",
  smartPart: "Smart beacon configuration", tlmTitle: "System Telemetry", sensorTitle: "Sensor Config", sampling: "Sample",
  samplingHelp: "0 reads as often as possible.", vpnTitle: "Wireguard Configuration", mqttTitle: "MQTT Configuration",
  topicFlag: "Topic Flag", topicFlagHelp: "What goes to the topic: heard packets, and the weather of this station.",
  apTitle: "WiFi Access Point", staTitle: "WiFi Multi Station", station: "WiFi Station #", byMessage: "Commands by an APRS message:",
  systemTitle: "System Setting", dateTime: "LOCAL DATE/TIME", dateTimeHelp: "The button sets the clock to the time of this browser.",
  timeUpdate: "Time Update", control: "SYSTEM CONTROL", controlHelp: "Load Default reads the settings file again, as at a start.",
  events: "Event Activate (For Mode C)",
  eventsHelp: "Mode C sleeps when all of these are done and the StandBy Delay is over. Used after the next start.", activate: "Activate",
  rxChannel: "RX Channel", modesEnabled: "Modes Enabled", networkStatus: "Network Status", statistics: "STATISTICS", gpsInfo: "GPS Info",
  radioInfo: "Radio Info", radio2Info: "Radio#2 Info", bluetoothInfo: "Bluetooth", lastHeard: "LAST HEARD", frequency: "Frequency",
  modem: "Modem", rxGain: "RX Gain", fan: "Fan", enabled: "Enabled", disabled: "Disabled",
  show: "Show", details: "Show the last packet", killed: "no longer in use", packetType: "Type", packetSource: "Source",
  destination: "Destination", packetPath: "Path", symbol: "Symbol", distance: "Distance", comment: "Comment", messageTo: "To",
  telemetry: "Telemetry", sentAs: "sent as", packetLength: "Length", bytes: "bytes", unparsed: "Not readable", approximate: "(approximate)",
  close: "Close",
  factoryKey: "This is the factory key. It is public, so anybody can read these messages. Set a key of your own on both stations.",
  messageTitle: "Message Configuration", chatTitle: "CHAT MESSAGE", chatTo: "TO:", chatText: "MSG:", mayBeCut: "Other radios may cut this text ({bytes}/{limit})",

  totalSpace: "Total space:", usedSpace: "Used space:", download: "DOWNLOAD", view: "VIEW",
  deleteFile: "Delete the file", deleteQuestion: "Delete the file {name}?", deleteSettings: "It holds the settings. The device saves them again with the next change, but has the factory settings if it restarts before that.",
  ramLog: "RAM LOG", ramLogHelp: "{used} of {total} used. Its rows are lost on reboot, deep sleep or power loss.", clearLog: "CLEAR RAM LOG",
  sdCard: "SD Card", noCard: "Not detected / Not mounted",
  uploadTitle: "UPLOAD FILE", upload: "UPLOAD", file: "File:", uploadFailed: "The connection was lost during the upload.",
  systemInfo: "System Information", developer: "Developer/Support Information", wifiStatus: "WiFi Status", modemStatus: "PPPoS Status",
  manualUpdate: "Manual Firmware Update", supportFirmware: "Support Firmware:", firmwareUpload: "Firmware UpLoad",
  onlineUpdate: "OTA Online Firmware Update", firmwareFile: "Firmware File:", currentVersion: "Current Version:",
  checkVersion: "Check New Version", firmwareUpdate: "Firmware Update", checking: "Checking...", isLatest: "You are using the latest version.",
  newVersion: "New version available:", downloading: "Downloading... Please wait ~30 sec", sending: "Sending the file...",
  installQuestion: "Install this firmware and restart the device?", installHelp: "Choose a file for exactly this board. Keep the power on until the device is back.",
  uploadHelp: "The settings are in default.cfg. After an upload of this file, press Load Default on the page System.",
};

// Why the IGate has no connection, or only half of one.
export const linkStates = {
  bad_call: "The call sign and its SSID cannot be used on APRS-IS.", connecting: "Connecting.",
  no_server: "The server cannot be reached. Check its name, the port and the network. The next try follows by itself.",
  no_answer: "The server does not answer the login. Check the port.", lost: "The connection was lost. The next try follows by itself.",
  read_only: "The server does not take packets from this call sign.",
};

// The columns of the heard stations. The first one gets the time zone.
export const heardColumns = ["Time", "ICON", "Callsign", "VIA LAST PATH", "DX", "PACKET", "RSSI (dBm)", "FreqErr (Hz)"];
// By the number of the setting.
export const radioModes = ["NONE", "LoRa", "GFSK_G3RUH", "AIS", "(G)FSK"];
export const wifiModes = ["OFF", "AP", "STA", "AP+STA"];
export const packetTypes = { position: "Position", object: "Object", item: "Item", message: "Message", status: "Status", weather: "Weather", telemetry: "Telemetry", query: "Query", thirdparty: "Third party" };

export const chatColumns = ["Time", "Callsign", "Message", "ACK", "msgID"];
// What the ACK column shows for a state, and what it means.
export const chatStates = { waiting: ["2/3", "tries left"], received: ["RX", "received"], sent: ["TX", "sent"], failed: ["TF", "failed"] };

export const aboutRows = {
  system: ["Hardware Version:", "Firmware Version:", "RF Module:", "ESP32 Model:", "Revision:", "Chip ID:", "Flash:", "PSRAM:", "FILE SYSTEM:"],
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
  off: "Off", listening: "Receiving", paused: "Changing over", transmitting: "Transmitting", failed: "Failed",
};

// By the RadioLib code. The device tries a failed radio again every 30 s.
export const radioReasons = {
  "-2": "The chip does not answer. Check the chip type, the pins and the power supply.",
  "-3": "Not enough memory.", "-8": "The chip refused the bandwidth.", "-9": "The chip refused the spreading factor.",
  "-10": "The chip refused the coding rate.", "-12": "The chip refused the frequency.",
  "-13": "The chip refused the transmit power.", "-16": "The chip does not keep its settings.",
  "-18": "The chip refused the preamble length.", "-101": "The chip refused the bit rate.",
  "-102": "The chip refused the deviation, a quarter of the bit rate.", "-104": "The chip refused the receiver bandwidth.",
  "-703": "The chip refused the TCXO voltage.", "-705": "The chip stays busy.", "-706": "The chip refused a command.",
  "-707": "The chip could not carry out a command.",
};

// By the number of the modem.
export const modeHints = {
  1: "Usual frequencies: 144.410 MHz on VHF, 433.775 MHz on UHF.",
  2: "Works with the Yaesu VX-8DR, FTM-350 and FTM-400. Set their TX delay to 100 ms.",
  3: "161.975 MHz is channel 87B, 162.025 MHz is channel 88B. Receiving only.",
  4: "For your own (G)FSK links.",
};

export const presets = { uhf: "UHF", vhf: "VHF", cb: "AS923", g3ruh: "G3RUH", ais: "AIS" };

// Labels and helps by the key of a setting, issues by the name the device gives.
export const labels = {
  enable: "Enable", chip: "Chip Type", mode: "Modem", freq: "Frequency", freq_offset: "Offset Freq", power: "TX Power",
  pa_gain: "PA", max_power: "Max Power", lna_gain: "LNA", rx_boost: "RX Boost",
  bandwidth: "BW", preamble: "Preamble Length", sf: "Spread Factor", cr: "Coding Rate", sync: "Sync Word",
  ax25: "AX.25 Protocol", cad: "CAD", bitrate: "Baud Rate", shaping: "Shaping", encoding: "Encoding",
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
  user: "User", password: "Password", topic: "Topic", subscribe: "Subscription", mqtt_packets: "TNC", mqtt_weather: "Weather",
  wifi_power: "WiFi RF Power", network: "WiFi SSID", wifi_password: "WiFi PASSWORD",
  bt_mode: "MODE", bt_name: "NAME", bt_pin: "PIN", bt_service: "UUID", bt_receive: "UUID RX", bt_send: "UUID TX",
  baud_rate: "Baudrate", rx_pin: "RX GPIO", tx_pin: "TX GPIO", sda_pin: "SDA GPIO", scl_pin: "SCL GPIO", clock: "Frequency",
  uart: "PORT", modbus_address: "Address", de_pin: "DE", uart_or_usb: "PORT", protocol: "MODE", by_mqtt: "MQTT",
  gnss_port: "PORT", gnss_command: "AT Command", cs_pin: "NSS/CS GPIO", reset_pin: "RESET GPIO", irq_pin: "IRQ/DIO1 GPIO", busy_pin: "BUSY/DIO0 GPIO",
  rx_switch_pin: "RX ANTENNA", tx_switch_pin: "TX ANTENNA", sclk_pin: "SCLK GPIO", miso_pin: "MISO GPIO", mosi_pin: "MOSI GPIO",
  apn: "APN", sim_pin: "PIN", modem_uart: "PORT", reset_high: "Active", reset_time: "RESET DELAY",
  modem_gnss: "GNSS", share: "NAPT",
  host_name: "Host Name", restart_every: "Auto REBOOT", web_user: "Web USER", web_password: "Web PASSWORD", time_zone: "Time Zone", ntp_server: "NTP Host",
  own_path: "PATH_1 to PATH_4", power_mode: "Power Mode", sleep_time: "Sleep Interval", standby_delay: "StandBy Delay", power_pin: "PWR GPIO", power_high: "Output Active",
  wait_tracker: "Tracker", wait_igate: "IGate", wait_digi: "Digi", wait_weather: "Weather", wait_telemetry: "Telemetry", wait_wifi: "WiFi",
  log_tracker: "Tracker", log_igate: "IGate", log_digi: "DIGI", log_weather: "Weather", log_flash: "Save to flash",
  flip: "Flip Rotate", brightness: "TFT Brightness", off_after: "OLED/TFT Sleep", popup_time: "Popup Delay", popup_distance: "Filter DX", show_sent: "TX Display", show_heard: "RX Display",
  show_radio: "RF", show_inet: "Internet", head_up: "Head Up",
  message_call: "My Callsign", encrypt: "Encryption", aes_key: "AES Key", retries: "Send Retry", ack_timeout: "Send Timeout",
  tx_timeslot: "TX Time Slot", server: "Server Host", port: "Server Port",
};
// Where the old page has another word for a setting that several groups have.
export const ownLabels = {
  "weather.object": "Object Name", "radio2.mode": "Modem Mode", "radio2.bandwidth": "Band Width", "tracker_position.symbol": "Symbol Icon",
  "telemetry.interval": "Data Interval", "telemetry_number.name": "Parameter", "telemetry_bit.name": "Parameter",
  "vpn.server": "Server Address", "mqtt.server": "Server Address", "wifi.enable": "WiFi STA Enable", "wifi_own.network": "WiFi AP SSID",
  "wifi_own.wifi_password": "WiFi AP PASSWORD", "commands.uart_or_usb": "UART PORT", "gnss.server": "TCP Host", "gnss.port": "TCP Port",
  "display.enable": "OLED/TFT Enable",
};
export const helps = {
  freq_offset: "Corrects the crystal. The radio uses the sum of both.",
  power: "Of the radio chip, without the amplifier (PA).",
  pa_gain: "Gain of the RF power amplifier, only for the shown power. 0 without one.",
  max_power: "Maximum PA output, only for the shown power. Must be above PA.",
  lna_gain: "Gain of an external receive amplifier. It is taken off the shown RSSI.",
  rx_boost: "About 2 dB more sensitivity for a little more current.",
  bandwidth: "Bandwidth. With GFSK that of the receiver.",
  preamble: "Symbols with LoRa. Bits with FSK, and at least 32 are sent.",
  cr: "5 means 4/5 and 8 means 4/8.", sync: "0x12 for LoRa APRS. 18 is the same number and works too.",
  ax25: "On for the FSK modems. Off for the LoRa_APRS projects of CA2RXU (richonguzman).",
  cad: "Channel activity detection: waits while another LoRa station is on the channel.",
  bitrate: "9.6 for G3RUH and AIS.",
  ssid: "Call sign and SSID have at most 9 characters together, such as HS5TQA-15.",
  object: "3 to 9 characters. Empty to report as the station itself.", interval: "Between two reports.",
  latitude: "Positive for north, negative for south.", longitude: "Positive for east, negative for west.",
  altitude: "Above sea level. The weather station also turns its pressure into that at sea level.",
  type: "Fills in the usual name and unit.", input: "Fills in the usual address.",
  address: "An INA219 needs 0x40 and a shunt of 0.1 ohm, a PZEM an address from 1 to 247.",
  server_filter: "What the server sends besides the messages, such as m/10 for 10 km around the station.",
  counter: "Fills in the usual name, unit and factor. The packets are counted since the last report.",
  names_interval: "The names, units and factors of the values below.",
  mice_type: "The shortest report. Needs Compress, and no object name or time stamp.",
  smart: "Sends more often at speed and at a turn.", turn_angle: "A larger change of the course sends at once.",
  backup: "Repeats also when it is off, as long as APRS-IS is not connected.",
  repeat_delay: "A random wait before a packet is repeated. 0 waits up to 100 ms.",
  symbol: "The table / or \\ or an overlay letter, then the code.",
  phg: "Such as PHG5130. Empty sends none.", status_interval: "10 or less sends none.",
  telemetry_every: "In reports of the position: 0 sends none, 1 with every report, 5 with every fifth.", precision: "Digits after the point.",
  factor: "Multiplies the reading, such as 1000 to send A as mA.", offset: "Added after that, so that it is not below zero.",
  pass_mice: "Short reports of trackers. They also pass with Position.", pass_thirdparty: "Packets that a gateway has packed into its own.",
  wifi_password: "8 to 62 characters. An empty one means a network without a password.",
  user: "Empty when the broker asks for none.",
  subscribe: "A topic. The radio sends what arrives there. A text that starts with AT is a command, and runs only when MQTT is on under AT-COMMAND CHANNEL on the page MOD. Empty listens to nothing.",
  bt_pin: "6 digits. Without one everybody can connect.",
  de_pin: "Switches the RS-485 driver to sending. -1 without one.", modem_uart: "The modem has it for itself, whatever is set for the port.",
  sim_pin: "Of the SIM card, 4 to 7 digits. Empty for a card without one.", gnss_command: "Sent to the receiver when the device starts.",
  rx_switch_pin: "On while receiving, for the antenna switch or a receive amplifier.", tx_switch_pin: "On while transmitting, for the antenna switch or a transmit amplifier.",
  host_name: "The name in the network, used after a restart.", restart_every: "0 never restarts by itself.", time_zone: "Difference to UTC, such as 7 or 5.5.",
  standby_delay: "How long it stays awake after a start, a packet or the use of a page.",
  battery_current: "The reading must be in A. The report has mA.",
  rain_24h: "Only for the log. A report does not carry it.", rain_midnight: "Only for the log. A report does not carry it.",
  callsign: "Call sign without the SSID.", beacon: "Sends the position by itself.", use_gnss: "GPS is the position of the GNSS receiver, Fix the one below.", rf_to_inet: "Switch RF to Internet gateway.", inet_to_rf: "Switch Internet to RF gateway.",
  tx_timeslot: "Delay between consecutive RF transmissions, for all radios.", timestamp: "Sends the time with the position.",
  compress: "Sends the position in fewer characters.", slow_speed: "Up to this speed the station stands.",
  fast_speed: "Higher than Low Speed. From this speed on a report goes out every Max Interval.",
  standing_interval: "Between two reports of a station that stands.", moving_interval: "The longest time between two reports while moving.",
  turn_interval: "The shortest time between two reports, used at a turn.", bt_service: "Of the service. Any UUID with 36 characters.",
  network: "The name of the network.", share: "WiFi NAT: shares the connection of the modem by WiFi.",
  modem_gnss: "Uses the GNSS receiver of the modem.", by_mqtt: "Runs AT commands that arrive by MQTT.",
  reset_time: "How long the reset lasts.", ntp_server: "The time server.", power_pin: "Switches the power of the other parts.",
  power_high: "The level that switches it on.", sleep_time: "How long mode B and C sleep.",
  log_flash: "Off, the log is lost at a restart. On, it stays, but writing wears the memory and can delay packets.",
  flip: "Turns the picture around.", popup_time: "How long a packet stays on the display.",
  popup_distance: "No popup for a station farther away than this. 0 shows all.",
  off_after: "The display goes dark after this time.", show_sent: "Shows sent packets that pass the filter.",
  show_heard: "Shows heard packets that pass the filter.", head_up: "The compass turns with the direction of movement.",
  wait_wifi: "Waits until nobody is connected by WiFi.",
  message_call: "Callsign with SSID, such as HS5TQA-12.", aes_key: "32 characters 0-9 and A-F (16 bytes). Both stations need the same.",
  retries: "How often a message goes out again without an answer. 0 sends it once and waits for no answer.",
  ack_timeout: "Between two tries.",
};
// What uses a port, a bus or a network that is off.
export const usedBy = {
  modem: "Off here, but the modem uses this port with its own pins and speed.", gnss: "Off here, but the GNSS receiver uses this port with these pins.",
  display: "Off here, but the display uses this bus.", power_chip: "Off here, but the power chip of this board needs this bus.",
  power_on: "Off here, but open since the power came on. It closes after one minute if nobody has joined it.",
  always: "Off here, but always open on this board.",
};
export const issues = {
  wrong_type: "This is not a valid value.", out_of_range: "Outside the possible range.",
  not_an_option: "Not possible with the present settings.", too_long: "Too long.", bad_text: "Contains a character that is not allowed here.", missing: "Must not be empty.", too_short: "Too short.", bad_address: "This is not an address like 192.168.1.2.", bad_key: "This is not a key. It has 44 characters and ends with =.", bad_pin: "The chip has no such pin, or its memory is on it.",
};

// By the number of the option. LOW and HIGH, Fix and GPS are those of a switch.
export const choices = {
  counter: ["None", "Packets heard", "Packets to the Internet", "Packets to the radio", "Packets repeated", "Packets dropped", "Free memory",
    "Battery voltage", "CPU temperature", "WiFi signal", "Modem signal"],
  state: ["None", "IGate on", "Digipeater on", "Weather station on", "Not used", "Connected to APRS-IS", "VPN connected", "Modem connected", "MQTT connected"],
  bt_mode: ["None", "TNC2", "KISS"],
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

// The signed commands: what the device says about a request, a batch and a trial.
export const commandProblems = {
  bad_key: "This is not the line that signed_at.py export prints.", keys_full: "This device has had 16 keys and takes no more.",
  flash_failed: "The memory cannot be read or written. The present key stays in use.", factory_password: "Set a web password of your own first.",
  on_trial: "New settings are on trial. Confirm them, or restart the device to get the old ones back.", not_saved: "In use now, but not saved: it is lost after a restart.",
  busy_sending: "A batch is still being sent.", no_memory: "Not enough memory. Try again.", too_long: "Longer than 4096 characters.",
  no_parts: "There is no batch here, or none was sent since the start.", not_a_part: "This is not a line that signed_at.py prints.",
  two_batches: "This belongs to another batch.", two_versions: "This part is there twice, with a difference.",
  missing_part: "A part is missing. Copy everything that signed_at.py prints.", wrong_checksum: "A character was changed. Copy the batch again.",
  wrong_sender: "Signed for another sender than the message call sign of this device.", wrong_target: "Enter the call sign of the other device, as it is in the batch.",
  not_agreed: "Not changed. Insecure needs your agreement on this page.",
  too_early: "The device has not answered with the new settings yet.",
};
export const sendStates = {
  sending: "Sending", waiting: "Waiting for the answer", answered: "Answered", refused: "Refused", no_answer: "No answer",
  cancelled: "Stopped", confirming: "Sending the confirmation",
};
export const trialStates = {
  announced: "New settings follow.", on_trial: "New settings are on trial. Nothing can be saved until you confirm them or restart the device.",
  saving: "Confirmed. The device saves the new settings.", restarting: "The device restarts with the old settings.",
};
