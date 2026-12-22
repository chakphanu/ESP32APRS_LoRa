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
};

// The short labels of the state at the top of the menu.
export const states = {
  igate: "IGATE", digi: "DIGI", wx: "WX", tracker: "TRACKER", aprs_is: "APRS-IS", aprs_is_rx: "APRS-IS (RX only)",
  vpn: "VPN", ppp: "PPPoS", mqtt: "MQTT",
};
