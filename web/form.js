// Draws a group of settings from the description that the device sends, and
// saves the changed values. The rules live in the device: this file only shows
// its limits and asks it again when a value changes them.
import { h, api, fill, keep, words } from "./core.js";
import { text, labels, ownLabels, choices, pinUsers, usualSymbols } from "./text.js";
import { help } from "./help.js";

// 0x12 and 18 are the same number. Anything else goes to the device as it is,
// and comes back refused.
const toHex = (value) => (typeof value === "number" ? "0x" + value.toString(16).toUpperCase().padStart(2, "0") : value);
const fromHex = (words) => (/^(0x[\da-f]+|\d+)$/i.test(words.trim()) ? Number(words) : words);
const decimal = (value) => (typeof value === "number" ? "= " + value : "");

// A number that stands for something has its words in choices or on the page. A
// switch with two words, such as LOW and HIGH, is a choice as well.
const optionsOf = (field) => field.options || choices[field.key]?.map((name, i) => [i, name]).slice(0, (field.max ?? 1) + 1);

// Who else has a pin: "uart/1", where the ports of the chip count from 0, or a part of the board.
function alsoHas(user) {
  const [group, number] = user.split("/"), name = pinUsers[group];
  return name ? fill(help.pinAlso, { name: name + (["uart", "i2c"].includes(group) ? number - 1 : "") }) : help.pinTaken;
}

// The kind of control that a field needs. The limits may change it: a chip has a
// range for its power and another one has a list.
const kindOf = (field) => (optionsOf(field) ? "select" : typeof field.value === "boolean" ? "checkbox"
  : "min" in field && !field.hex ? "number" : "set" in field ? "password" : "text");

function control(kind, id, field) {
  if (kind === "select") return h("select", { id });
  return h("input", { id, type: kind, className: kind === "checkbox" ? "switch" : "",
    autocomplete: kind === "password" ? "new-password" : "off", ...(field.hex || "min" in field ? {} : { maxLength: field.max }) });
}

// Shows a value and the limits in a control that the user does not work with.
function put(node, field, value, nameOf, offers, mark) {
  if (node.type === "checkbox") {
    node.checked = value;
    return;
  }
  const options = optionsOf(field);
  if (options) {
    if (typeof value === "boolean") value = Number(value);
    const all = options.filter(([option]) => option === value || offers(option, field.key))
      .map(([option, name]) => [option, (name || choices[field.key]?.[option] || nameOf(option, field.key)) + mark(option, field.key)]);
    // A refused value stays visible instead of changing to another one.
    if (!options.some(([option]) => option === value)) all.unshift([value, value + " (!)"]);
    const shown = JSON.stringify(all);
    if (node.shown !== shown) node.replaceChildren(...all.map(([option, name]) => h("option", { value: option }, name)));
    node.shown = shown;
  } else if (node.type === "number") Object.assign(node, { min: field.min, max: field.max, step: field.step || "any" });
  if ("set" in field) node.placeholder = value === "" ? text.removed : field.set ? text.unchanged : text.notSet;
  const words = String((field.hex ? toHex(value) : value) ?? "");
  if (node.value !== words) node.value = words;
}

function read(node, field) {
  if (node.type === "checkbox") return node.checked;
  if (typeof field.value === "boolean") return node.value === "1";
  if (node.tagName === "SELECT" || node.type === "number") return node.value === "" ? null : Number(node.value);
  return field.hex ? fromHex(node.value) : node.value;
}

// The buttons, the message and the warning of one or more groups of settings. Each
// of the groups is saved by its own request, one after the other.
function saveBar(title, ...content) {
  const parts = [];
  let busy = false;
  const save = h("button", { className: "primary", disabled: true }, text.save);
  const undo = h("button", { type: "button", disabled: true, onclick: () => parts.forEach((part) => part.undo()) }, text.undo);
  const message = h("span", { role: "status" });
  const warning = h("p", { className: "warning", role: "alert", hidden: true });
  // The device checks the values. The browser would refuse to send any change
  // while the form shows a stored value that is out of range.
  const form = h("form", { noValidate: true, onsubmit: submit }, content, warning, h("div", { className: "actions" }, message, undo, save));
  const node = h("section", { className: title ? "card" : "" }, title && h("h2", null, title), form);

  function say(words, bad) {
    message.textContent = words;
    message.className = bad ? "error" : "dim";
  }

  function update() {
    const changed = parts.filter((part) => part.changed());
    save.disabled = undo.disabled = busy || !changed.length;
    keep(node, changed.length > 0);
    const words = [...new Set(changed.map((part) => part.warning()).filter(Boolean))].join(" ");
    if (warning.textContent !== words) warning.textContent = words;
    warning.hidden = !words;
  }

  async function submit(event) {
    event.preventDefault();
    const changed = parts.filter((part) => part.changed());
    if (busy || !changed.length) return;
    busy = true;
    update();
    say(text.saving);
    const problems = [];
    for (const part of changed) problems.push(await part.send());
    busy = false;
    update();
    const failed = new Set(problems.filter(Boolean));
    if (failed.size) say([...failed, ...(problems.includes("") ? [help.savedRest] : [])].join(" "), true);
    else say(parts.some((part) => part.changed()) ? help.savedPart : text.saved);
  }
  return { node, form, parts, say, update };
}

// One section for several groups, in the order of the list. "group.key" stands for
// a setting, { title, items } for a part with a heading, { label, cells } for several
// settings in one row and a node for itself.
// add() returns the form of a group; what has no place in the list is in its node.
export function sheet(title, items) {
  const slots = new Map(), top = h("div");
  const build = (item) => {
    if (item.cells) return h("div", { className: "field cells", role: "group", ariaLabel: item.label }, h("span", null, item.label),
      h("div", null, item.cells.map(build), item.help && h("small", null, item.help)));
    if (item.items) return h("fieldset", { className: item.className || "" }, h("legend", null, item.title), item.items.map(build));
    if (typeof item !== "string") return item;
    const slot = h("div", { hidden: true });
    slots.set(item, slot);
    return slot;
  };
  const bar = saveBar(title, top, items.map(build));
  const place = (name, line) => {
    slots.get(name)?.replaceWith(line);
    return slots.has(name) && slots.set(name, line);
  };
  const add = (group, options) => {
    const part = settingsForm(group, null, { ...options, bar, place });
    top.append(part.node);
    return part;
  };
  return { node: bar.node, build, add };
}

// onDraw(value) runs after each change; value(key) gives what the form shows.
// onCurrent(value) receives the settings in use, including RAM-only updates.
// onEdit(key, now) may give other values that fit to the one the user entered. They
// do not replace what the user has entered too.
// nameOf(option, key) gives the words for an option that has none in choices. Without a title there is no card.
// mark(option, key) gives what follows the words of an option.
// offers(option, key) is false for an option to leave out. The one in use always stays.
// warn(value) gives what the user must know before saving the present changes.
// note(key, words) replaces the words for a refused value that is stored.
// nameOfRow is the label of the only setting of a group with rows.
// bar and place come from a sheet, which shows every setting where the user looks for it.
export function settingsForm(group, title, { onDraw = () => {}, onCurrent, onEdit = () => {}, nameOf = String, offers = () => true, mark = () => "", warn = () => "", nameOfRow, bar, place } = {}) {
  const path = "settings/" + group;
  const labelOf = (key) => nameOfRow || ownLabels[group.split("/")[0] + "." + key] || labels[key];
  const rows = new Map(), edits = new Map(), entered = new Set();
  let tag;
  const list = h("div", null, text.loading), more = h("div");
  const advanced = h("details", { hidden: true }, h("summary", null, text.advanced), more);
  const inSheet = Boolean(bar);
  bar ||= saveBar(title, list, advanced);
  const node = inSheet ? list : bar.node;

  const value = (key) => (edits.has(key) ? edits.get(key) : rows.get(key)?.field.value);
  const values = () => ({ values: Object.fromEntries(edits) });

  // What the device says of a field. The control itself is not touched while the
  // user is in it or has typed something that is not a change yet: the answer to
  // an earlier change may come between two keys.
  function show(row) {
    const { field } = row, now = value(field.key);
    row.error.textContent = field.issue ? help.issues[field.issue] : "";
    row.line.classList.toggle("refused", Boolean(field.issue));
    row.node.ariaInvalid = field.issue ? "true" : null;
    row.late = row.typing || row.node === document.activeElement;
    if (row.late) return;
    const kind = kindOf(field);
    if (row.kind !== kind) {
      const old = row.node;
      row.node = control(kind, row.id, field);
      row.kind = kind;
      row.line.classList.toggle("flag", kind === "checkbox");
      row.node.addEventListener("input", () => { row.typing = true; });
      row.node.addEventListener("change", () => { row.typing = false; change(field.key); });
      row.node.addEventListener("blur", () => {
        row.typing = false;
        // After the change event, and when the focus is on the next control.
        setTimeout(() => { if (row.late) show(row); });
      });
      old.replaceWith(row.node);
    }
    put(row.node, field, now, nameOf, offers, mark);
    row.node.disabled = Boolean(field.fixed);
    row.node.ariaInvalid = field.issue ? "true" : null;
    row.node.setAttribute("aria-describedby", (help.settings[field.key] ? row.id + "-help " : "") + row.id + "-used " + row.id + "-error");
    tellUse(row, now);
    row.unit.textContent = (field.hex ? decimal(now) : field.unit) || "";
    row.line.hidden = field.active === false;
    if (row.remove) row.remove.hidden = !field.set;
  }

  // An empty input keeps a stored password, so removing it needs a button.
  function removeButton(key) {
    return h("button", { type: "button", className: "remove", hidden: true, onclick: () => fill({ [key]: "" }) }, text.remove);
  }

  // Fills in the symbol for a user who does not know its two characters.
  function symbolList(key) {
    const usual = usualSymbols(group, key);
    if (!usual.length) return null;
    const node = h("select", { className: "usual", ariaLabel: text.usualSymbols + ", " + labelOf(key), onchange: () => {
      if (node.value) fill({ [key]: node.value });
      node.value = "";
    } }, h("option", { value: "" }, text.usualSymbols), usual.map(([value, name]) => h("option", { value }, value + "  " + name)));
    return node;
  }

  function add(field) {
    const id = group.replace("/", "-") + "-" + field.key;
    const row = { id, node: h("span"), unit: h("span", { className: "unit" }), error: h("small", { id: id + "-error", className: "error" }), used: h("small", { id: id + "-used" }) };
    row.remove = "set" in field && !field.needed && removeButton(field.key);
    row.line = h("div", { className: "field" }, h("label", { htmlFor: id }, labelOf(field.key)),
      h("div", null, row.node, row.unit, row.remove || null, symbolList(field.key), help.settings[field.key] && h("small", { id: id + "-help" }, help.settings[field.key]), row.used, row.error));
    if (!place?.(group + "." + field.key, row.line)) (field.advanced && !inSheet ? more : list).append(row.line);
    if (field.advanced) advanced.hidden = false;
    rows.set(field.key, row);
    return row;
  }

  const tellUse = (row, now) => { row.used.textContent = [row.field.fixed && help.fixedPin, row.field.also && alsoHas(row.field.also),
    !now && help.usedBy[row.field.used]].filter(Boolean).join(" "); };

  // The answer belongs to the values that were sent with the request. What it
  // says of a value that the user has changed again meanwhile is out of date.
  function draw(answer, sent = edits, { preview = false } = {}) {
    if (!rows.size) {
      list.replaceChildren();
      more.replaceChildren();
    }
    // A check can include someone else's newer tag under our draft values.
    if (!preview) tag = answer.tag;
    for (const field of answer.fields) {
      const row = rows.get(field.key) || add(field);
      row.field = field;
      if (edits.get(field.key) !== sent.get(field.key)) field.issue = undefined;
      show(row);
      if (field.advanced && field.issue) advanced.open = true;
    }
    bar.update();
    onDraw(value);
  }

  // Asks for the limits that belong to the values in the form. Nothing is stored.
  async function check() {
    const sent = new Map(edits);
    try {
      draw(await api("POST", path + "/check", values()), sent, { preview: true });
    } catch (e) {
      bar.say(e.message, true);
    }
  }

  async function change(key) {
    const row = rows.get(key);
    const now = read(row.node, row.field);
    if ("set" in row.field && !now) edits.delete(key);
    else edits.set(key, now);
    entered.add(key);
    if (row.field.hex) {
      row.node.value = toHex(now);
      row.unit.textContent = decimal(now);
    }
    // The device has not seen the new value yet.
    row.field.also = undefined;
    tellUse(row, now);
    row.field.issue = undefined;
    row.node.ariaInvalid = null;
    row.error.textContent = "";
    row.line.classList.remove("refused");
    bar.say("");
    bar.update();
    onDraw(value);
    const more = Object.entries(onEdit(key, now) || {}).filter(([other]) => !entered.has(other));
    if (more.length) await fill(Object.fromEntries(more));
    else if (row.field.drives) await check();
  }

  // Fills in several values for the user to look at and save. A width that the
  // chip does not have becomes the nearest one.
  async function fill(wanted) {
    bar.say("");
    for (const key in wanted) {
      edits.set(key, wanted[key]);
      entered.delete(key);
    }
    await check();
    if (!rows.size) return;
    let moved = false;
    for (const key in wanted) {
      const { options } = rows.get(key).field;
      if (!options || key === "mode" || options.some(([option]) => option === wanted[key])) continue;
      moved = true;
      edits.set(key, options.reduce((best, [option]) => (Math.abs(option - wanted[key]) < Math.abs(best - wanted[key]) ? option : best), options[0][0]));
    }
    if (moved) await check();
  }

  // The active settings come from a read, an applied change or a conflict.
  const current = (answer) => onCurrent?.((key) => answer.fields.find((field) => field.key === key)?.value);

  // Stores the changes. The answer is what went wrong, or nothing.
  async function send() {
    const sent = new Map(edits);
    try {
      const answer = await api("PATCH", path, values(), tag);
      // What the user changed during the save is still to be saved.
      // A RAM-only update needs another save, even when the device accepted every field.
      if (!answer.error && answer.saved === true) for (const [key, now] of sent) if (edits.get(key) === now) {
        edits.delete(key);
        entered.delete(key);
      }
      if (!answer.error || answer.code === "changed_elsewhere") current(answer);
      draw(answer, sent);
      return words(answer) || (answer.saved ? "" : help.notSaved);
    } catch (e) {
      return e.message;
    }
  }

  async function load() {
    bar.say("");
    try {
      const answer = await api("GET", path);
      current(answer);
      draw(answer);
    } catch (e) {
      list.replaceChildren(h("p", { className: "error" }, e.message), h("button", { type: "button", onclick: load }, text.again));
      for (const row of rows.values()) row.line.hidden = true;
      rows.clear();
      advanced.hidden = true;
    }
  }
  const undo = () => { edits.clear(); entered.clear(); return load(); };
  bar.parts.push({ changed: () => edits.size > 0, warning: () => warn(value), send, undo });
  load();
  const stored = (key) => (edits.has(key) ? undefined : rows.get(key)?.field);
  const note = (key, words) => { rows.get(key).error.textContent = words; };
  const line = (key) => rows.get(key).line, refused = (key) => Boolean(rows.get(key)?.field.issue);
  return { node, form: bar.form, fill, value, stored, refused, note, line, reload: undo };
}
