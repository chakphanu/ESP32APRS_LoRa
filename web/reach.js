// How the browser finds the device, and finds it again.
import { fill, get } from "./core.js";
import { text } from "./text.js";

// Where the device is found in its own WiFi network.
export const ownAddress = "192.168.4.1";
export const reachHelp = fill(text.reachHelp, { address: "http://" + ownAddress });

export const wait = (ms) => new Promise((done) => setTimeout(done, ms));

// The device answers again when it has started. Another address needs the user.
export async function waitForStart(say) {
  for (let tries = 0; tries < 20; tries++) {
    await wait(3000);
    try {
      const { version } = await get("system");
      return say(fill(text.isBack, { version }));
    } catch (e) { /* not yet */ }
  }
  say(text.notBack + " " + reachHelp);
}
