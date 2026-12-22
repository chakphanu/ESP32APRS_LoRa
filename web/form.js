// Draws a group of settings from the description that the device sends, and
// saves the changed values. The rules live in the device: this file only shows
// its limits and asks it again when a value changes them.
import { h, api } from "./core.js";
import { text, labels, helps, issues, choices, usualSymbols } from "./text.js";

// 0x12 and 18 are the same number. Anything else goes to the device as it is,
// and comes back refused.
const toHex = (value) => (typeof value === "number" ? "0x" + value.toString(16).toUpperCase().padStart(2, "0") : value);
const fromHex = (words) => (/^(0x[\da-f]+|\d+)$/i.test(words.trim()) ? Number(words) : words);
const decimal = (value) => (typeof value === "number" ? "= " + value : "");

// A number that stands for something has its words in choices or on the page.
const optionsOf = (field) => field.options || choices[field.key]?.map((name, i) => [i, name]).slice(0, field.max + 1);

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
function put(node, field, value, nameOf) {
  if (node.type === "checkbox") {
    node.checked = value;
    return;
  }
  const options = optionsOf(field);
  if (options) {
    const all = options.map(([option, name]) => [option, name || choices[field.key]?.[option] || nameOf(option)]);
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
  if (node.tagName === "SELECT" || node.type === "number") return node.value === "" ? null : Number(node.value);
  return field.hex ? fromHex(node.value) : node.value;
}

// onDraw(value) runs after each change; value(key) gives what the form shows.
// onEdit(key, now) may give other values that fit to the one the user entered. They
// do not replace what the user has entered too.
// nameOf(option) gives the words for an option that has none in choices. Without a title there is no card.
// warn(value) gives what the user must know before saving the present changes.
// note(key, words) replaces the words for a refused value that is stored.
export function settingsForm(group, title, { onDraw = () => {}, onEdit = () => {}, nameOf = String, warn = () => "" } = {}) {
  const path = "settings/" + group;
  const rows = new Map(), edits = new Map(), entered = new Set();
  let tag, busy = false;
  const save = h("button", { className: "primary", disabled: true }, text.save);
  const undo = h("button", { type: "button", disabled: true, onclick: () => { edits.clear(); entered.clear(); load(); } }, text.undo);
  const message = h("span", { role: "status" });
  const warning = h("p", { className: "warning", role: "alert", hidden: true });
  const list = h("div", null, text.loading), more = h("div");
  const advanced = h("details", { hidden: true }, h("summary", null, text.advanced), more);
  // The device checks the values. The browser would refuse to send any change
  // while the form shows a stored value that is out of range.
  const form = h("form", { noValidate: true, onsubmit: submit }, list, advanced, warning, h("div", { className: "actions" }, message, undo, save));
  const node = h("section", { className: title ? "card" : "" }, title && h("h2", null, title), form);

  const value = (key) => (edits.has(key) ? edits.get(key) : rows.get(key)?.field.value);
  const values = () => ({ values: Object.fromEntries(edits) });

  // The tag is known again when the answer to a save is here.
  const buttons = () => {
    save.disabled = undo.disabled = busy || !edits.size;
    const words = edits.size ? warn(value) : "";
    if (warning.textContent !== words) warning.textContent = words;
    warning.hidden = !words;
  };

  function say(words, bad) {
    message.textContent = words;
    message.className = bad ? "error" : "dim";
  }

  // What the device says of a field. The control itself is not touched while the
  // user is in it or has typed something that is not a change yet: the answer to
  // an earlier change may come between two keys.
  function show(row) {
    const { field } = row, now = value(field.key);
    row.error.textContent = field.issue ? issues[field.issue] : "";
    row.line.classList.toggle("refused", Boolean(field.issue));
    row.node.ariaInvalid = field.issue ? "true" : null;
    row.late = row.typing || row.node === document.activeElement;
    if (row.late) return;
    const kind = kindOf(field);
    if (row.kind !== kind) {
      const old = row.node;
      row.node = control(kind, row.id, field);
      row.kind = kind;
      row.node.addEventListener("input", () => { row.typing = true; });
      row.node.addEventListener("change", () => { row.typing = false; change(field.key); });
      row.node.addEventListener("blur", () => {
        row.typing = false;
        // After the change event, and when the focus is on the next control.
        setTimeout(() => { if (row.late) show(row); });
      });
      old.replaceWith(row.node);
    }
    put(row.node, field, now, nameOf);
    row.node.ariaInvalid = field.issue ? "true" : null;
    row.node.setAttribute("aria-describedby", (helps[field.key] ? row.id + "-help " : "") + row.id + "-error");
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
    const node = h("select", { className: "usual", ariaLabel: text.usualSymbols + ", " + labels[key], onchange: () => {
      if (node.value) fill({ [key]: node.value });
      node.value = "";
    } }, h("option", { value: "" }, text.usualSymbols), usual.map(([value, name]) => h("option", { value }, value + "  " + name)));
    return node;
  }

  function add(field) {
    const id = group.replace("/", "-") + "-" + field.key;
    const row = { id, node: h("span"), unit: h("span", { className: "unit" }), error: h("small", { id: id + "-error", className: "error" }) };
    row.remove = "set" in field && !field.needed && removeButton(field.key);
    row.line = h("div", { className: "field" }, h("label", { htmlFor: id }, labels[field.key]),
      h("div", null, row.node, row.unit, row.remove || null, symbolList(field.key), helps[field.key] && h("small", { id: id + "-help" }, helps[field.key]), row.error));
    (field.advanced ? more : list).append(row.line);
    if (field.advanced) advanced.hidden = false;
    rows.set(field.key, row);
    return row;
  }

  // The answer belongs to the values that were sent with the request. What it
  // says of a value that the user has changed again meanwhile is out of date.
  function draw(answer, sent = edits) {
    if (!rows.size) {
      list.replaceChildren();
      more.replaceChildren();
    }
    tag = answer.tag;
    for (const field of answer.fields) {
      const row = rows.get(field.key) || add(field);
      row.field = field;
      if (edits.get(field.key) !== sent.get(field.key)) field.issue = undefined;
      show(row);
      if (field.advanced && field.issue) advanced.open = true;
    }
    buttons();
    onDraw(value);
  }

  // Asks for the limits that belong to the values in the form. Nothing is stored.
  async function check() {
    const sent = new Map(edits);
    try {
      draw(await api("POST", path + "/check", values()), sent);
    } catch (e) {
      say(e.message, true);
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
    row.field.issue = undefined;
    row.node.ariaInvalid = null;
    row.error.textContent = "";
    row.line.classList.remove("refused");
    say("");
    buttons();
    onDraw(value);
    const more = Object.entries(onEdit(key, now) || {}).filter(([other]) => !entered.has(other));
    if (more.length) await fill(Object.fromEntries(more));
    else if (row.field.drives) await check();
  }

  // Fills in several values for the user to look at and save. A width that the
  // chip does not have becomes the nearest one.
  async function fill(wanted) {
    say("");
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

  async function submit(event) {
    event.preventDefault();
    if (busy) return;
    busy = true;
    buttons();
    say(text.saving);
    const sent = new Map(edits);
    try {
      const answer = await api("PATCH", path, values(), tag);
      busy = false;
      // What the user changed during the save is still to be saved.
      if (!answer.error) for (const [key, now] of sent) if (edits.get(key) === now) {
        edits.delete(key);
        entered.delete(key);
      }
      draw(answer, sent);
      if (answer.error) say(answer.error, true);
      else if (!answer.saved) say(text.notSaved, true);
      else say(edits.size ? text.savedPart : text.saved);
    } catch (e) {
      busy = false;
      buttons();
      say(e.message, true);
    }
  }

  async function load() {
    say("");
    try {
      draw(await api("GET", path));
    } catch (e) {
      list.replaceChildren(h("p", { className: "error" }, e.message), h("button", { type: "button", onclick: load }, text.again));
      rows.clear();
      advanced.hidden = true;
    }
  }
  load();
  const stored = (key) => (edits.has(key) ? undefined : rows.get(key)?.field);
  const note = (key, words) => { rows.get(key).error.textContent = words; };
  return { node, form, fill, value, stored, note };
}
