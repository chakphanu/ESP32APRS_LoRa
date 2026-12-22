// The MQTT broker and what goes to it.
import { h, pill, poll } from "./core.js";
import { text } from "./text.js";
import { help } from "./help.js";
import { sheet } from "./form.js";

export default function mqtt(page) {
  const state = pill(h("span"), false, "-");
  poll(page, "state", 5, (now) => pill(state, now.mqtt, now.mqtt ? text.connected : text.notConnected));
  const main = sheet(text.mqttTitle, [h("p", { className: "state" }, state),
    ...["enable", "server", "port", "user", "password"].map((key) => "mqtt." + key),
    "mqtt_topics.topic", { label: text.topicFlag, cells: ["mqtt_topics.mqtt_packets", "mqtt_topics.mqtt_weather"], help: help.topicFlagHelp }, "mqtt_topics.subscribe"]);
  main.add("mqtt");
  main.add("mqtt_topics");
  page.append(main.node);
}
