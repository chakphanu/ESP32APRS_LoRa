// Every text the new pages show. A translation needs to change only this file.
export const text = {
  menu: "Menu", theme: "Theme", oldPage: "Opens the present settings page", loading: "Loading...",
  pageFailed: "The page could not be loaded. Reload to try again.",

  dashboard: "Dashboard", messages: "Messages", packets: "Packets", gnss: "GNSS", radio: "Radio", igate: "IGate",
  digi: "Digipeater", tracker: "Tracker", wx: "Weather", tlm: "Telemetry", sensor: "Sensors", vpn: "VPN",
  mqtt: "MQTT", wifi: "WiFi", mod: "Hardware", system: "System", files: "Files", about: "About",

  connected: "Connected", disconnected: "Not connected, trying again", pause: "Pause", resume: "Resume", clear: "Clear",

  signal: "Signal", rssi: "RSSI", snr: "SNR", freqError: "Frequency error", source: "Received by",
  livePackets: "Live packets", noPackets: "Waiting for packets. They appear here when the radio receives them.",

  gnssOff: "The GNSS receiver is off. Turn it on under", hasFix: "Fix", noFix: "No fix",
  position: "Position", latitude: "Latitude", longitude: "Longitude", altitude: "Altitude", geoid: "Geoid height",
  map: "Map", openMap: "Open", motion: "Motion", speed: "Speed", course: "Course",
  quality: "Quality", fix: "Fix type", satellites: "Satellites used", inView: "Satellites in view", error: "Position error",
  lastFix: "Age of the last fix", time: "Time", utc: "UTC", date: "Date", deviceClock: "Device clock, local time",
  usedByDevice: "Used by the device", sentences: "NMEA sentences", checksum: "Checksum good / bad", talker: "Talker", note: "Receiver text",
  signals: "Satellite signals, dB-Hz", noSignals: "Waiting for GSV sentences.", terminal: "NMEA terminal",
  // By the quality number of the GGA sentence.
  qualities: ["No fix", "GPS", "DGPS", "PPS", "RTK fixed", "RTK float", "Estimated", "Manual", "Simulation"],

  save: "Save", undo: "Undo", again: "Try again", saving: "Saving...", saved: "Saved", unchanged: "(unchanged)", advanced: "Advanced",
  notSaved: "In use now, but not saved: it is lost after a restart. Save again.",
  notApplied: "Saved, but the radio did not start with it. Its state above tells why.",
  radio1: "Radio 1", radio2: "Radio 2", transmit: "Transmission", presets: "Fill in:", output: "Output with the amplifier:",
  stored: "Stored", chipSends: "the chip sends",
  starting: "Starting", rxOnly: "Receiving only", rxOnlyReason: "Nothing is transmitted.", radioError: "The radio reported an error.",
  aisServer: "Server for AIS", aisHelp: "Ships are sent to an APRS-IS server of their own. It replaces the server of the IGate.",
  presentServer: "Present server:", useAisServer: "Use",
};

// The short labels of the state at the top of the menu.
export const states = {
  igate: "IGATE", digi: "DIGI", wx: "WX", tracker: "TRACKER", aprs_is: "APRS-IS", aprs_is_rx: "APRS-IS (RX only)",
  vpn: "VPN", ppp: "PPPoS", mqtt: "MQTT",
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
  cr: "5 means 4/5 and 8 means 4/8.", sync: "0x12 for LoRa APRS. 18 is the same number and works too.",
  ax25: "On for the FSK modems. Off for the LoRa APRS trackers and IGates of CA2RXU.",
  cad: "Waits while another LoRa station is on the channel.",
  bitrate: "9.6 for G3RUH and AIS.",
};
export const issues = {
  wrong_type: "This is not a valid value.", out_of_range: "Outside the range of this chip or setting.",
  not_an_option: "The chip cannot do this with the present settings.", too_long: "Too long.", bad_text: "Contains a control character.",
};
