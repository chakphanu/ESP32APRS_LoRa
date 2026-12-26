// The settings of the messages, and the chat.
import { h, api, card, fill, poll, shortTime } from "./core.js";
import { text, chatColumns, chatStates } from "./text.js";
import { help } from "./help.js";
import { settingsForm, sheet } from "./form.js";
import { own, txChannel } from "./station.js";

// The longest text that every radio shows (APRS101 page 71).
const longest = 67;

// The bytes of a text in the air. AES fills up blocks of 16, and base64 makes 4 of 3.
export function sentBytes(words, encrypted) {
  const bytes = new TextEncoder().encode(words).length;
  return encrypted ? Math.ceil((bytes - (bytes % 16) + 16) / 3) * 4 : bytes;
}

export default function messages(page) {
  let seen = "", encrypted = false;
  const factoryKey = h("p", { className: "warning", role: "alert", hidden: true }, help.factoryKey);
  const setup = sheet(text.messageTitle, [...own("message", "enable", "message_call"), txChannel("message"),
    ...own("message", "encrypt", "aes_key"), factoryKey, ...own("message", "retries", "ack_timeout", "path")]);
  const settings = setup.add("message", {
    // The chat sends with the active setting, even while the form shows a draft.
    onCurrent: (value) => {
      encrypted = value("encrypt");
      hint();
    },
    onDraw: (value) => {
      // Gone as soon as another key is typed in.
      factoryKey.hidden = !value("encrypt") || !settings.stored("aes_key")?.factory;
    },
  });

  const body = h("tbody"), head = h("th", null, chatColumns[0]);
  const table = h("table", { className: "chat" }, h("thead", null, h("tr", null, head, chatColumns.slice(1).map((name) => h("th", null, name)))), body);
  poll(page, () => "messages?seen=" + seen, 2, (now) => {
    seen = now.version;
    if (!now.messages) return;
    head.textContent = `${chatColumns[0]} (${now.time_zone < 0 ? "" : "+"}${now.time_zone})`;
    body.replaceChildren(...now.messages.map((m) => {
      const [word, meaning] = chatStates[m.state];
      return h("tr", { className: m.state }, h("td", null, shortTime(m.time, now.time_zone)),
        h("td", null, m.call), h("td", null, m.text), h("td", { title: meaning }, m.state === "waiting" ? m.left + "/" + (m.retries ?? now.retries) : word), h("td", null, m.number));
    }));
  });

  const to = h("input", { id: "chat-to", maxLength: 9, size: 10, autocomplete: "off", oninput: () => { to.value = to.value.toUpperCase(); } });
  const words = h("input", { id: "chat-text", maxLength: 255, autocomplete: "off", oninput: () => hint() });
  const send = h("button", { className: "primary" }, text.send), note = h("p", { className: "dim", role: "status" });
  function hint() {
    const bytes = sentBytes(words.value, encrypted);
    note.className = "dim";
    note.textContent = words.value && bytes > longest ? fill(help.mayBeCut, { bytes, limit: longest }) : "";
  }
  const form = h("form", { className: "chatbar talk", noValidate: true, onsubmit: async (event) => {
    event.preventDefault();
    if (send.disabled) return;
    send.disabled = true;
    const message = { to: to.value.trim(), text: words.value };
    try {
      await api("POST", "messages", message);
      if (to.value.trim() === message.to && words.value === message.text) words.value = "";
      hint();
    } catch (e) {
      note.className = "error";
      note.textContent = e.message;
    }
    send.disabled = false;
  } }, h("label", { htmlFor: "chat-to" }, text.chatTo), to, h("label", { htmlFor: "chat-text" }, text.chatText), words, send);
  page.append(card(text.chatTitle, table, h("p", { className: "dim" }, Object.values(chatStates).map(([word, meaning]) => word + " " + meaning).join(", ")), form, note), setup.node);
}
