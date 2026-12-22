// Signed AT commands: the key of this device, and a sender for signed batches.
import { h, api, card, facts, poll, pill } from "./core.js";
import { text, commandModes, commandProblems, sendStates, trialStates } from "./text.js";

const button = (words, onclick, props) => h("button", { type: "button", onclick, ...props }, words);
const field = (label, control, help) => h("div", { className: "field" }, h("label", { htmlFor: control.id }, label), h("div", null, control, help && h("small", null, help)));

// The device names a problem by a word, and the wrong line of a batch after it.
function explain(error) {
  const [word, line] = error.message.split(" ");
  const known = Object.hasOwn(commandProblems, word) && commandProblems[word];
  return known ? (line ? text.line + " " + line + ": " : "") + known : error.message;
}

// The key file of signed_at.py, or the seed out of it. The connection is not encrypted.
const isPrivate = (words) => /"seed"|(^|[^0-9a-f])[0-9a-f]{48}([^0-9a-f]|$)/i.test(words);
const privateKey = "This is a private key. It was not sent. Keep it off every web page. If you have ever sent it, make a new key and store the new public key in every device.";

// Runs one change at a time and says how it ended. The fields are those of the body.
function changer() {
  const result = h("span", { role: "status" });
  const change = async (path, body, done, ...fields) => {
    const wrong = fields.filter((input) => isPrivate(input.value));
    if (wrong.length || (path === "key" && !/^SAT1:\S+$/.test(body.key))) {
      for (const input of wrong) input.value = "";
      result.className = "error";
      result.textContent = wrong.length ? privateKey : commandProblems.bad_key;
      return false;
    }
    result.className = "";
    result.textContent = text.saving;
    try {
      await api("POST", "commands/" + path, body);
      result.textContent = done;
      return true;
    } catch (e) {
      result.className = "error";
      result.textContent = explain(e);
      return false;
    }
  };
  return [result, change];
}

function deviceCard() {
  const values = facts(text.thisDevice, [text.deviceId, text.key, text.signatures, text.nextBatch]);
  const [result, change] = changer();
  const factory = h("p", { className: "warning", hidden: true }, text.factoryPassword);
  const trial = h("p", { className: "warning", role: "status", hidden: true });
  let used = "off"; // The mode of the device.
  const mode = h("select", { id: "commands-mode", onchange: async () => {
    const wanted = mode.value, insecure = wanted === "insecure";
    // The save keeps what strangers have changed, and nothing tells it from the changes of the owner.
    const done = used === "insecure" && !insecure ? text.leftInsecure : text.saved;
    if ((insecure && !confirm(text.insecureQuestion)) || !await change("mode", insecure ? { mode: wanted, agreed: true } : { mode: wanted }, done)) mode.value = used;
    else used = wanted;
  } }, ...Object.entries(commandModes).map(([value, words]) => h("option", { value }, words)));
  const key = h("input", { id: "commands-key", autocomplete: "off", spellcheck: false, placeholder: "SAT1:..." });
  const store = button(text.storeKey, async () => {
    if (await change("key", { key: key.value.trim() }, text.keyStored, key)) key.value = "";
  });
  values.append(factory, trial, h("p", { className: "dim" }, text.commandsHelp),
    field(text.runCommands, mode, text.runCommandsHelp), field(text.newKey, key, text.newKeyHelp), h("div", { className: "actions" }, result, store));
  values.draw = (now) => {
    const ready = now.key === "ready";
    values.set(h("code", null, now.device), ready ? h("code", null, now.key_id) : now.key === "none" ? text.noKey : h("span", { className: "error" }, text.keyFailed),
      ready ? now.used + " / " + now.total : null, ready ? h("code", null, now.next_batch) : null);
    factory.hidden = !now.factory_password;
    store.disabled = now.factory_password;
    // It can always be switched off.
    mode.disabled = now.factory_password && now.mode === "off";
    used = now.mode;
    if (document.activeElement !== mode) mode.value = used;
    trial.hidden = now.trial === "idle";
    const plain = now.trial_batch.startsWith("AT!"); // What confirms it.
    trial.textContent = trial.hidden ? "" : `${plain ? "" : text.batch + " "}${now.trial_batch}: ${plain && now.trial !== "restarting" ? text.plainTrial : trialStates[now.trial]}` +
      (now.seconds_left ? ` ${text.oldReturn} ${Math.ceil(now.seconds_left / 60)} min.` : "");
  };
  return values;
}

function senderCard() {
  const [result, change] = changer();
  const [confirmResult, confirmChange] = changer();
  const batch = h("textarea", { id: "commands-batch", rows: 8, spellcheck: false });
  const to = h("input", { id: "commands-to", maxLength: 9, autocomplete: "off", placeholder: "N0CALL-10" });
  const pace = h("select", { id: "commands-pace" }, ...text.paces.map((words, i) => h("option", { value: [10000, 5000, 2000][i] }, words)));
  const start = button(text.send, () => change("send", { batch: batch.value, to: to.value.trim(), pace: Number(pace.value) }, "", batch, to), { className: "primary" });
  const cancel = button(text.stop, () => change("cancel", {}, ""), { disabled: true });
  const state = h("span"), done = h("i"), answer = h("code"), details = h("p", { className: "dim" });
  const progress = h("div", { className: "below", role: "status", hidden: true }, h("div", { className: "state" }, state), h("div", { className: "meter" }, done), details,
    h("p", null, text.lastAnswer, " ", answer));

  // Only a person can tell whether the device still works, so this never goes out by itself.
  const line = h("input", { id: "commands-confirm", autocomplete: "off", spellcheck: false, placeholder: "#00A!..." });
  const send = button(text.confirmTrial, async () => {
    if (await confirmChange("confirm", { line: line.value.trim() }, "", line)) line.value = "";
    heard.checked = false;
    send.disabled = true;
  }, { disabled: true });
  const heard = h("input", { type: "checkbox", className: "switch", id: "commands-heard", onchange: () => { send.disabled = !heard.checked; } });
  const confirm = h("div", { className: "below", hidden: true }, h("h2", null, text.confirmTrial), h("p", { className: "warning" }, text.confirmWarning),
    field(text.heardDevice, heard, text.heardHelp), field(text.confirmLine, line, text.confirmLineHelp), h("div", { className: "actions" }, confirmResult, send));

  const node = card(text.sendBatch, h("p", { className: "dim" }, text.sendHelp), field(text.batchText, batch, text.batchHelp), field(text.batchTo, to, text.batchToHelp),
    field(text.pace, pace, text.paceHelp), h("div", { className: "actions" }, result, cancel, start), progress, confirm);
  let shown = "";
  node.draw = (now) => {
    const busy = ["sending", "waiting", "confirming"].includes(now.state);
    start.disabled = busy;
    cancel.disabled = !busy;
    progress.hidden = !Object.hasOwn(sendStates, now.state);
    if (progress.hidden) return;
    pill(state, now.state !== "refused" && now.state !== "no_answer", sendStates[now.state]);
    done.style.width = (now.parts ? 100 * (now.parts - now.left) / now.parts : 0) + "%";
    details.textContent = `${text.batch} ${now.batch}, ${now.to}: ${now.sent} ${text.messagesSent}, ${now.requests} ${text.partsAsked}, ${now.seconds} s`;
    answer.textContent = now.answer || "-";
    confirm.hidden = !now.may_confirm && now.state !== "confirming";
    // What was heard about one batch says nothing about the next one.
    if (shown !== now.batch || confirm.hidden) heard.checked = false;
    send.disabled = !heard.checked || !now.may_confirm;
    shown = now.batch;
  };
  return node;
}

export default function commands(page) {
  const device = deviceCard(), sender = senderCard();
  page.append(device, sender);
  poll(device, "commands", 5, device.draw);
  poll(sender, "commands/sending", 3, sender.draw);
}
