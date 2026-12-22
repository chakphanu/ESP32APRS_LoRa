// Every text the new pages show. A translation needs to change only this file.
export const text = {
  menu: "Menu", theme: "Theme", oldPage: "Opens the present settings page", loading: "Loading...",
  pageFailed: "The page could not be loaded.",

  dashboard: "Dashboard", messages: "Messages", packets: "Packets", gnss: "GNSS", radio: "Radio", igate: "IGate",
  digi: "Digipeater", tracker: "Tracker", wx: "Weather", tlm: "Telemetry", sensor: "Sensors", vpn: "VPN",
  mqtt: "MQTT", wifi: "WiFi", mod: "Hardware", system: "System", files: "Files", about: "About",

  connected: "Connected", notConnected: "Not connected", disconnected: "Not connected, trying again", pause: "Pause", resume: "Resume", clear: "Clear",

  signal: "Signal", rssi: "RSSI", snr: "SNR", freqError: "Frequency error", source: "Received by",
  livePackets: "Live packets", noPackets: "Waiting for packets. They appear here when the radio receives them.",

  gnssOff: "The GNSS receiver is off. Turn it on under", hasFix: "Fix", noFix: "No fix",
  position: "Position", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude", geoid: "Geoid height",
  map: "Map", openMap: "Open", motion: "Motion", speed: "Speed", course: "Course",
  quality: "Quality", fix: "Fix type", satellites: "Satellites used", inView: "Satellites in view", error: "Position error",
  lastFix: "Age of the last fix", time: "Time", utc: "UTC", date: "Date", deviceClock: "Device clock, local time",
  usedByDevice: "Used by the device", sentences: "NMEA sentences", checksum: "Checksum good / bad", talker: "Talker", note: "Receiver text",
  signals: "Satellite signals, dB-Hz", noSignals: "Waiting for GSV sentences.", strongest: "Strongest", terminal: "NMEA terminal",
  // By the quality number of the GGA sentence.
  qualities: ["No fix", "GPS", "DGPS", "PPS", "RTK fixed", "RTK float", "Estimated", "Manual", "Simulation"],

  save: "Save", undo: "Undo", again: "Try again", saving: "Saving...", saved: "Saved", unchanged: "(unchanged)", notSet: "(none)", removed: "(removed)", remove: "Remove", advanced: "Advanced",
  notSaved: "In use now, but not saved: it is lost after a restart. Save again.",
  savedPart: "Saved, except what you changed meanwhile.",
  radio1: "Radio 1", radio2: "Radio 2", transmit: "Transmission", presets: "Fill in:", output: "Output with the amplifier:",
  stored: "Stored", chipSends: "the chip sends",
  starting: "Starting", rxOnly: "Receiving only", rxOnlyReason: "Nothing is transmitted.", radioError: "The radio reported an error.",
  off: "Off", average: "average", now: "Now", averageColumn: "Average", age: "Age",
  weatherNow: "Weather now", weatherOff: "The weather report is off. The values are shown all the same.",
  noFields: "No field has a sensor yet. Choose them below.", station: "Station and report", sources: "Sensors of the fields",
  old: "old", oldHelp: "Old means that the sensor should have given a newer value by now. Reports leave it out.",
  weatherHelp: "The values as the next report sends them. It leaves out the old ones. The gust is the highest of the last five reports.",
  sourcesHelp: "Each field takes the newest value of a sensor or its average.",
  sensorsNow: "Readings", oneSensor: "Sensor", noSensors: "No sensor is on yet. Turn one on below.", unknown: "--",
  sensorHelp: "Each reading v becomes a * v * v + b * v + c.",

  aprsServer: "APRS-IS server", beacon: "Position and status", phg: "Fill in PHG:", use: "Use", usualSymbols: "Usual symbols",
  phgParts: ["Power", "Antenna height above the surroundings", "Antenna gain", "Direction"],
  toInet: "Packets from the radio to the Internet", toRf: "Packets from the Internet to the radio",
  numbers: "Numbers", numbersHelp: "The device sends a whole number v from 0 to 255. A receiver shows a * v * v + b * v + c.",
  bits: "Bits", bitsHelp: "A receiver shows the unit for a bit that is active.",
  whereWhen: "Position and time of the reports",
  repeated: "Packets that are repeated",
  filterHelp: "A packet passes when one of its kinds is on.",
  channels: "Telemetry in the position", channel: "Channel",
  channelsHelp: "The station sends (reading + offset) * 10 ^ precision as a whole number v from 0 to 8280. A receiver shows a * v * v + b * v + c.",

  aisServer: "Server for AIS", aisHelp: "Ships are sent to an APRS-IS server of their own. It replaces the server of the IGate.",
  presentServer: "Present server:", useAisServer: "Use",

  reach: "How to reach the device", reachOwn: "This browser is in the network of the device itself, at",
  reachJoined: "This browser reaches the device at",
  reachHelp: "If you lose the device, press its reset button or switch it off and on. Its own network is then on for at least a minute, also when it is off below. Join it and open",
  joinNetworks: "WiFi", networks: "Networks to join", network: "Network", ownNetwork: "Own network of the device", bluetooth: "Bluetooth",
  networksHelp: "The device joins one of the networks that are on.",
  joinWarning: "Used at once. The device may leave the present network, and then this page no longer answers. It gets another address in another network: the display or the router shows it. See above for the case that no network works.",
  ownWarning: "Used at once. You are in this network and lose the connection. Join it again and open the page:",
  ownOffWarning: "Used at once. You are in this network and lose the connection. The device can then only be reached in a network that it has joined.",
  vpnWarning: "The VPN uses the change after a restart. If this browser reaches the device through the VPN and a value is wrong, the device can then only be reached in its WiFi network.",
  vpnFree: "Free VPN service", vpnRegister: "Get the values",
  vpnFreeHelp: "The service at hs5tqa.ampr.org gives the device a VPN address. It gets the hardware address of the device as its name and knows the private key. The browser needs the Internet for it. Check the values above, save them and restart the device.",
  vpnAsking: "Asking...", vpnFilled: "The values are filled in above. They are not saved yet.", vpnFailed: "The service did not give the values.",
  vpnPublic: "This address can be reached from everywhere at",
  broker: "Broker", topics: "Topics",
  afterRestart: "Bluetooth uses the change after a restart.",

  commands: "Signed commands", thisDevice: "This device", deviceId: "Device ID", key: "Key", signatures: "Signatures used", nextBatch: "Next batch",
  noKey: "None yet", keyFailed: "The memory cannot be read. Do not store a key now.",
  factoryPassword: "Set a web password of your own first, on the page System. With the factory password anybody in the network could store a key.",
  commandsHelp: "This device runs AT commands from APRS messages if they are signed with your key. Everybody can read them, but nobody can change them. Make the key and sign with tools/signed_at.py. The private key never belongs on a web page.",
  runCommands: "Run signed commands", runCommandsHelp: "Off, every message is only text.",
  newKey: "New public key", newKeyHelp: "The line that signed_at.py export prints. It replaces the present key.", storeKey: "Store the key", keyStored: "The key is stored.",
  batch: "Batch", line: "Line", oldReturn: "The old settings return by themselves in about",
  sendBatch: "Send a batch to another device", sendHelp: "This device sends the messages one by one and repeats what the other device asks for. It needs no key.",
  batchText: "Batch", batchHelp: "Everything that signed_at.py sign --tnc2 prints, signed for the message call sign of this device.",
  batchTo: "To", batchToHelp: "Only needed for a batch that was signed without --tnc2.",
  pace: "Time between messages", paces: ["10 s, for SF12", "5 s", "2 s, for SF9 and faster"], paceHelp: "A digipeater repeats every message and needs the time.",
  send: "Send", stop: "Stop", messagesSent: "messages sent", partsAsked: "requests for missing parts", lastAnswer: "Last answer:",
  confirmTrial: "Keep the new settings",
  confirmWarning: "Anybody can fake the answer above. Keep the new settings only after you have heard the device itself with them. If you do not hear it, do nothing: the old settings return 10 minutes after the change.",
  heardDevice: "I have heard the device", heardHelp: "For example its beacon, with the new settings.",
  confirmLine: "Confirmation", confirmLineHelp: "The line that signed_at.py confirm prints for this batch.",
  hardwareWarning: "Restart the device under System after the save. Until then it may use only a part of the change. If you cannot reach it afterwards, press its reset button or switch it off and on. Its own network is then on for at least a minute. Join it and open",
  actions: "Actions", restart: "Restart", browserTime: "Set the clock to the time of this browser", reload: "Read the settings file again", factory: "Factory settings",
  asked: "Asking...", done: "Done.", restarting: "Restarting...", isBack: "The device is back.", notBack: "The device does not answer.",
  reloaded: "Done. Restart the device, so that every part of it uses the settings.",
  restartQuestion: "Restart the device now?",
  factoryQuestion: "Replace all settings by those of a new device and restart? The WiFi networks, the login and the VPN are lost too. Download the settings under Files first if you may want them back.",
  factoryDone: "Restarting with the factory settings. The device leaves the present network: join its own one, which has the name and the password of a new device.",
  device: "Device", clock: "Clock", login: "Web login", display: "Display", shown: "Packets that the display shows", power: "Power saving", log: "Log",
  loginWarning: "The browser asks for the new user and password after the save. Write them down first.",
  displayWarning: "On, off and the turned picture need a restart.",
  powerHelp: "Mode A only switches the other parts off, so WiFi stays on. Mode B sleeps without WiFi until the radio hears something, the time is over or the button is pressed. Mode C sleeps deeply for the whole time and then starts again; the log in the memory is lost.",
  powerWarning: "In mode B and C the device cannot be reached while it sleeps. It stays awake only for the standby delay, so this must be long enough to log in and change the settings.",
  waits: "What mode C waits for", waitsHelp: "The device sleeps when all of these are done and the standby delay is over. Used after the next start.",
  logHelp: "Without the flash memory the log is lost at a restart. Writing to it wears it and can delay packets.",
  ownPaths: "User defined paths", ownPath: "Path", ownPathsHelp: "For the choice of the path of a report. Such as WIDE1-1,WIDE2-1.",
  gnssPort: "GNSS receiver", radioPins: "Pins of the radio", radio2Pins: "Pins of radio 2",
  uarts: "Serial ports", i2cBuses: "I2C buses", commandPorts: "AT commands", tnc: "TNC for another program", modbus: "Modbus", modem: "Mobile modem",
  pinsHelp: "-1 stands for no pin. The pins of the flash memory are refused.", neverUsed: "Not set",
};

// The short labels of the state at the top of the menu.
export const states = {
  igate: "IGATE", digi: "DIGI", wx: "WX", tracker: "TRACKER", aprs_is: "APRS-IS", aprs_is_rx: "APRS-IS (RX only)",
  vpn: "VPN", ppp: "PPPoS", mqtt: "MQTT",
};

// Why the IGate has no connection, or only half of one.
export const linkStates = {
  bad_call: "The call sign and its SSID cannot be used on APRS-IS.", connecting: "Connecting.",
  no_server: "The server cannot be reached. Check its name, the port and the network. The next try follows by itself.",
  no_answer: "The server does not answer the login. Check the port.", lost: "The connection was lost. The next try follows by itself.",
  read_only: "The server does not take packets from this call sign.",
};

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

export const presets = { uhf: "LoRa UHF", vhf: "LoRa VHF", cb: "LoRa 923", g3ruh: "G3RUH", ais: "AIS" };

// Labels and helps by the key of a setting, issues by the name the device gives.
export const labels = {
  enable: "Enable", chip: "Chip", mode: "Modem", freq: "Frequency", freq_offset: "Frequency offset", power: "Transmit power",
  pa_gain: "Amplifier gain", max_power: "Amplifier limit", lna_gain: "Receive amplifier gain", rx_boost: "Receive boost",
  bandwidth: "Bandwidth", preamble: "Preamble", sf: "Spreading factor", cr: "Coding rate", sync: "Sync word",
  ax25: "AX.25 frames", cad: "Listen before transmit", bitrate: "Bit rate", shaping: "Shaping", encoding: "Encoding",
  callsign: "Call sign", ssid: "SSID", object: "Object name", comment: "Comment", path: "Path", interval: "Interval",
  timestamp: "Time stamp", via_rf: "Send by radio 1", via_rf2: "Send by radio 2", via_inet: "Send to the Internet",
  use_gnss: "Position of the GNSS receiver", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude",
  type: "Type", name: "Name", unit: "Unit", input: "Input", address: "Address, register or pin", sample_time: "Read every",
  average_time: "Average over", factor_a: "Factor a", factor_b: "Factor b", factor_c: "Factor c",
  wind_dir: "Wind direction", wind_speed: "Wind speed", wind_gust: "Wind gust", temperature: "Temperature", rain: "Rain",
  rain_24h: "Rain in 24 hours", rain_midnight: "Rain since midnight", humidity: "Humidity", pressure: "Pressure at the station",
  luminosity: "Solar radiation", snow: "Snow", soil_temp: "Soil temperature", soil_moisture: "Soil moisture",
  water_temp: "Water temperature", water_tds: "Dissolved solids in water", water_level: "Water level", pm25: "PM 2.5",
  pm10: "PM 10", co2: "CO2", ch2o: "Formaldehyde", tvoc: "TVOC", uv: "UV index", sound: "Sound", battery_volt: "Battery voltage",
  battery_current: "Battery current", solar_volt: "Solar cell voltage",
  rf_to_inet: "Radio to Internet", inet_to_rf: "Internet to radio", server_filter: "Filter at the server",
  names_interval: "Send the names every", counter: "Number", state: "State", active_high: "Active when on",
  compress: "Compressed position", mice_type: "Mic-E message", send_altitude: "Send the altitude", ask_rssi: "Ask for the RSSI",
  ask_snr: "Ask for the SNR", ask_freq_error: "Ask for the frequency error",
  smart: "SmartBeacon", symbol_moving: "Symbol while moving", symbol_standing: "Symbol while standing", slow_speed: "Standing up to",
  fast_speed: "Full rate from", standing_interval: "Interval while standing", moving_interval: "Longest interval while moving",
  turn_interval: "Shortest interval at a turn", turn_angle: "Turn",
  backup: "On without the Internet", repeat_delay: "Longest delay",
  beacon: "Send the position", symbol: "Symbol", phg: "Power, height, gain", status: "Status text", status_interval: "Status interval",
  telemetry_every: "Send telemetry", pass_message: "Messages", pass_position: "Positions", pass_object: "Objects", pass_item: "Items",
  pass_weather: "Weather", pass_telemetry: "Telemetry", pass_status: "Status", pass_query: "Queries", pass_buoy: "Buoys", pass_mice: "Mic-E positions", pass_thirdparty: "Packets of another network", pass_all: "Everything",
  sensor: "Sensor", precision: "Precision", offset: "Offset",
  vpn_address: "Address in the VPN", netmask: "Netmask", gateway: "Gateway", public_key: "Public key of the server", private_key: "Private key of the device",
  user: "User", password: "Password", topic: "Send to", subscribe: "Listen to", mqtt_packets: "Send heard packets", mqtt_weather: "Send the weather",
  wifi_power: "WiFi power", network: "Name of the network", wifi_password: "Password",
  bt_mode: "Data", bt_name: "Name of the device", bt_pin: "PIN", bt_service: "UUID of the service", bt_receive: "UUID for receiving", bt_send: "UUID for sending",
  baud_rate: "Baud rate", rx_pin: "RX pin", tx_pin: "TX pin", sda_pin: "SDA pin", scl_pin: "SCL pin", clock: "Clock",
  uart: "Serial port", modbus_address: "Address of the sensor", de_pin: "DE pin", uart_or_usb: "Serial port", protocol: "Protocol", by_mqtt: "Commands by MQTT",
  gnss_port: "Connected to", gnss_command: "Command at the start", cs_pin: "CS pin", reset_pin: "Reset pin", irq_pin: "Interrupt pin, DIO1", busy_pin: "BUSY pin, or DIO0",
  rx_switch_pin: "Pin that is on while receiving", tx_switch_pin: "Pin that is on while transmitting", sclk_pin: "SCLK pin", miso_pin: "MISO pin", mosi_pin: "MOSI pin",
  apn: "APN", sim_pin: "PIN of the SIM card", modem_uart: "Serial port", reset_high: "Reset with a high level", reset_time: "Length of the reset",
  modem_gnss: "GNSS receiver of the modem", share: "Share the connection by WiFi",
  host_name: "Name of the device", restart_every: "Restart every", web_user: "User", web_password: "Password", time_zone: "Time zone", ntp_server: "Time server",
  own_path: "Path", power_mode: "Mode", sleep_time: "Sleep for", standby_delay: "Standby delay", power_pin: "Pin that switches the power", power_high: "On with a high level",
  wait_tracker: "Tracker report", wait_igate: "IGate report", wait_digi: "Digipeater report", wait_weather: "Weather report", wait_telemetry: "Telemetry", wait_wifi: "WiFi no longer in use",
  log_tracker: "Tracker", log_igate: "IGate", log_digi: "Digipeater", log_weather: "Weather", log_flash: "Keep in the flash memory",
  flip: "Turn the picture around", brightness: "Brightness", off_after: "Off after", popup_time: "Show a packet for", show_sent: "Show sent packets", show_heard: "Show heard packets",
  show_radio: "From the radio", show_inet: "From the Internet", head_up: "Direction as seen from the course",
  tx_timeslot: "Pause between transmissions", server: "Server", port: "Port",
};
export const helps = {
  freq_offset: "Corrects the crystal. The radio uses the sum of both.",
  power: "Of the radio chip, without the amplifier.",
  pa_gain: "Only for the shown power. 0 without an amplifier.",
  max_power: "Only for the shown power. Must be above the gain.",
  lna_gain: "Of an external amplifier. It is taken off the shown RSSI.",
  rx_boost: "About 2 dB more sensitivity for a little more current.",
  bandwidth: "In the FSK modems the width of the receiver.",
  preamble: "Symbols with LoRa. Bits with FSK, and at least 32 are sent.",
  cr: "5 means 4/5 and 8 means 4/8.", sync: "0x12 for LoRa APRS. 18 is the same number and works too.",
  ax25: "On for the FSK modems. Off for the LoRa APRS trackers and IGates of CA2RXU.",
  cad: "Waits while another LoRa station is on the channel.",
  bitrate: "9.6 for G3RUH and AIS.",
  ssid: "Call sign and SSID have at most 9 characters together, such as HS5TQA-15.",
  object: "3 to 9 characters. Empty to report as the station itself.", interval: "Between two reports.",
  latitude: "Negative in the south.", longitude: "Negative in the west.",
  altitude: "Above sea level. The weather station also turns its pressure into that at sea level.",
  type: "Fills in the usual name and unit.", input: "Fills in the usual address.", sample_time: "0 reads as often as possible.",
  server_filter: "What the server sends besides the messages, such as m/10 for 10 km around the station.",
  counter: "Fills in the usual name, unit and factor. The packets are counted since the last report.",
  names_interval: "The names, units and factors of the values below.",
  mice_type: "The shortest report. Not with an object name or a time stamp.",
  ask_rssi: "Another station of this kind answers with what it measured.",
  smart: "Sends more often at speed and at a turn.", turn_angle: "A larger change of the course sends at once.",
  backup: "Repeats also when it is off, as long as APRS-IS is not connected.",
  repeat_delay: "A random wait before a packet is repeated. 0 waits up to 100 ms.",
  symbol: "The table / or \\ or an overlay letter, then the code.",
  phg: "Such as PHG5130. Empty sends none.", status_interval: "10 or less sends none.",
  telemetry_every: "0 sends none, 1 with every position, 5 with every fifth.", precision: "Digits after the point.",
  offset: "Added to the reading, so that it is not below zero.",
  pass_mice: "Short reports of trackers. They also pass as positions.", pass_thirdparty: "Packets that a gateway has packed into its own.",
  wifi_password: "8 to 62 characters. An empty one means a network without a password.",
  user: "Empty when the broker asks for none.",
  subscribe: "The radio sends what arrives here. A text that starts with AT is a command, and runs only when commands by MQTT are on under Hardware. Empty listens to nothing.",
  bt_pin: "6 digits. Without one everybody can connect.",
  de_pin: "Switches the RS-485 driver to sending. -1 without one.", modem_uart: "The modem has it for itself, whatever is set for the port.",
  sim_pin: "4 to 7 digits. Empty for a card without one.", gnss_command: "Sent to the receiver when the device starts.",
  rx_switch_pin: "For the antenna switch or a receive amplifier.", tx_switch_pin: "For the antenna switch or a transmit amplifier.",
  host_name: "Used in the network after a restart.", restart_every: "0 never restarts by itself.", time_zone: "Difference to UTC, such as 7 or 5.5.",
  standby_delay: "How long it stays awake after a start, a packet or the use of a page.",
  rain_24h: "Only for the log. A report does not carry it.", rain_midnight: "Only for the log. A report does not carry it.",
};
export const issues = {
  wrong_type: "This is not a valid value.", out_of_range: "Outside the possible range.",
  not_an_option: "Not possible with the present settings.", too_long: "Too long.", bad_text: "Contains a character that is not allowed here.", missing: "Must not be empty.", too_short: "Too short.", bad_address: "This is not an address like 192.168.1.2.", bad_key: "This is not a key. It has 44 characters and ends with =.", bad_pin: "The chip has no such pin, or its flash memory is on it.",
};

// By the number of the option.
export const choices = {
  counter: ["None", "Packets heard", "Packets to the Internet", "Packets to the radio", "Packets repeated", "Packets dropped", "Free memory",
    "Battery voltage", "CPU temperature", "WiFi signal", "Modem signal"],
  state: ["None", "IGate on", "Digipeater on", "Weather station on", "Not used", "Connected to APRS-IS", "VPN connected", "Modem connected", "MQTT connected"],
  bt_mode: ["None", "TNC2", "KISS"],
  power_mode: ["A, stays on", "B, light sleep", "C, deep sleep"],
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
    "Power factor", "Satellites", "HDOP", "Battery voltage", "Battery level"],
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
export const directions = ["All directions", "North-east", "East", "South-east", "South", "South-west", "West", "North-west", "North"];

// By the key of a weather field.
export const weatherUnits = {
  wind_dir: "\u00b0", wind_speed: "km/h", wind_gust: "km/h", temperature: "\u00b0C", rain: "mm", rain_24h: "mm",
  rain_midnight: "mm", humidity: "%", pressure: "hPa", luminosity: "W/m\u00b2", snow: "mm", soil_temp: "\u00b0C",
  soil_moisture: "%", water_temp: "\u00b0C", water_tds: "ppm", water_level: "mm", pm25: "\u00b5g/m\u00b3",
  pm10: "\u00b5g/m\u00b3", co2: "ppm", ch2o: "\u00b5g/m\u00b3", tvoc: "\u00b5g/m\u00b3", uv: "", sound: "dB",
  battery_volt: "V", battery_current: "mA", solar_volt: "V",
};

// The signed commands: what the device says about a request, a batch and a trial.
export const commandProblems = {
  bad_key: "This is not the line that signed_at.py export prints.", keys_full: "This device has had 16 keys and takes no more.",
  flash_failed: "The memory cannot be read or written. The present key stays in use.", factory_password: "Set a web password of your own first.",
  on_trial: "New settings are on trial. Wait for the end of it.", not_saved: "In use now, but not saved: it is lost after a restart.",
  busy_sending: "A batch is still being sent.", no_memory: "Not enough memory. Try again.", too_long: "Longer than 4096 characters.",
  no_parts: "There is no batch here, or none was sent since the start.", not_a_part: "This is not a line that signed_at.py prints.",
  two_batches: "This belongs to another batch.", two_versions: "This part is there twice, with a difference.",
  missing_part: "A part is missing. Copy everything that signed_at.py prints.", wrong_checksum: "A character was changed. Copy the batch again.",
  wrong_sender: "Signed for another sender than the message call sign of this device.", wrong_target: "Enter the call sign of the other device, as it is in the batch.",
  too_early: "The device has not answered with the new settings yet.",
};
export const sendStates = {
  sending: "Sending", waiting: "Waiting for the answer", answered: "Answered", refused: "Refused", no_answer: "No answer",
  cancelled: "Stopped", confirming: "Sending the confirmation",
};
export const trialStates = {
  announced: "New settings follow.", on_trial: "New settings are on trial. Nothing can be saved until the trial ends.",
  saving: "Confirmed. The device saves the new settings.", restarting: "The device restarts with the old settings.",
};
