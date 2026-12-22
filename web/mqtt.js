// The MQTT broker and what goes to it.
import { h, card, pill, poll } from "./core.js";
import { text } from "./text.js";
import { settingsForm } from "./form.js";

export default function mqtt(page) {
  const state = h("span");
  poll(page, "state", 5, (now) => pill(state, now.mqtt, now.mqtt ? text.connected : text.notConnected));
  page.append(card(text.mqtt, h("p", null, state)), settingsForm("mqtt", text.broker).node, settingsForm("mqtt_topics", text.topics).node);
}
