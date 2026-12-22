// Draws a group of settings from the description that the device sends, and
// saves the changed values. The rules live in the device: this file only shows
// its limits and asks it again when a value changes them.
import { h, api } from "./core.js";
import { text, labels, helps, issues, choices } from "./text.js";

// 0x12 and 18 are the same number. Anything else goes to the device as it is,
// and comes back refused.
const toHex = (value) => (typeof value === "number" ? "0x" + value.toString(16).toUpperCase().padStart(2, "0") : value);
const fromHex = (words) => (/^(0x[\da-f]+|\d+)$/i.test(words.trim()) ? Number(words) : words);
const decimal = (value) => (typeof value === "number" ? "= " + value : "");

// A number that stands for something has its words in choices or on the page.
const optionsOf = (field) => field.options || choices[field.key]?.map((name, i) => [i, name]).slice(0, field.max + 1);

function input(field, value, id, onchange, nameOf) {
  const common = { id, onchange }, options = optionsOf(field);
  if (options)
    return h("select", common,
      // A refused value stays visible instead of changing to another one.
      options.some(([option]) => option === value) ? null : h("option", { value, selected: true }, value + " (!)"),
      options.map(([option, name]) => h("option", { value: option, selected: option === value }, name || nameOf(option))));
  if (typeof value === "boolean") return h("input", { ...common, type: "checkbox", className: "switch", checked: value });
  if (field.hex) return h("input", { ...common, type: "text", autocomplete: "off", value: toHex(value) });
  if ("min" in field) return h("input", { ...common, type: "number", min: field.min, max: field.max, step: field.step || "any", value });
  if ("set" in field)
    return h("input", { ...common, type: "password", autocomplete: "new-password", maxLength: field.max, value: value || "", placeholder: field.set ? text.unchanged : "" });
  return h("input", { ...common, type: "text", autocomplete: "off", maxLength: field.max, value });
}

function read(node, field) {
  if (node.type === "checkbox") return node.checked;
  if (node.tagName === "SELECT" || node.type === "number") return node.value === "" ? null : Number(node.value);
  return field.hex ? fromHex(node.value) : node.value;
}

// onDraw(value) runs after each change; value(key) gives what the form shows.
// onEdit(key, now) may give other values that fit to the one the user entered.
// nameOf(option) gives the words for an option. Without a title there is no card.
// note(key, words) replaces the words for a refused value that is stored.
export function settingsForm(group, title, { onDraw = () => {}, onEdit = () => {}, nameOf = String } = {}) {
  const path = "settings/" + group;
  const rows = new Map(), edits = new Map();
  let tag;
  const save = h("button", { className: "primary", disabled: true }, text.save);
  const undo = h("button", { type: "button", disabled: true, onclick: () => { edits.clear(); load(); } }, text.undo);
  const message = h("span", { role: "status" });
  const list = h("div", null, text.loading), more = h("div");
  const advanced = h("details", { hidden: true }, h("summary", null, text.advanced), more);
  // The device checks the values. The browser would refuse to send any change
  // while the form shows a stored value that is out of range.
  const form = h("form", { noValidate: true, onsubmit: submit }, list, advanced, h("div", { className: "actions" }, message, undo, save));
  const node = h("section", { className: title ? "card" : "" }, title && h("h2", null, title), form);

  const value = (key) => (edits.has(key) ? edits.get(key) : rows.get(key)?.field.value);
  const values = () => ({ values: Object.fromEntries(edits) });

  function say(words, bad) {
    message.textContent = words;
    message.className = bad ? "error" : "dim";
  }

  function draw(answer) {
    if (!rows.size) {
      list.replaceChildren();
      more.replaceChildren();
    }
    tag = answer.tag;
    for (const field of answer.fields) {
      const old = rows.get(field.key);
      const shown = JSON.stringify([field, edits.get(field.key)]);
      if (old && old.shown === shown) continue;
      const id = group.replace("/", "-") + "-" + field.key;
      const row = { field, shown };
      const now = edits.has(field.key) ? edits.get(field.key) : field.value;
      row.node = input(field, now, id, () => change(field.key), nameOf);
      row.unit = h("span", { className: "unit" }, field.hex ? decimal(now) : field.unit);
      row.error = h("small", { className: "error" }, field.issue && issues[field.issue]);
      row.line = h("div", { className: field.issue ? "field refused" : "field", hidden: field.active === false },
        h("label", { htmlFor: id }, labels[field.key]),
        h("div", null, row.node, row.unit,
          helps[field.key] && h("small", null, helps[field.key]), row.error));
      const focused = old && old.node === document.activeElement;
      if (old) old.line.replaceWith(row.line);
      else (field.advanced ? more : list).append(row.line);
      if (field.advanced) advanced.hidden = false;
      if (field.advanced && field.issue) advanced.open = true;
      if (focused) row.node.focus();
      rows.set(field.key, row);
    }
    save.disabled = undo.disabled = !edits.size;
    onDraw(value);
  }

  // Asks for the limits that belong to the values in the form. Nothing is stored.
  async function check() {
    try {
      draw(await api("POST", path + "/check", values()));
    } catch (e) {
      say(e.message, true);
    }
  }

  async function change(key) {
    const row = rows.get(key);
    const now = read(row.node, row.field);
    edits.set(key, now);
    row.shown = ""; // so an undo draws it again
    if (row.field.hex) {
      row.node.value = toHex(now);
      row.unit.textContent = decimal(now);
    }
    row.error.textContent = "";
    row.line.classList.remove("refused");
    say("");
    save.disabled = undo.disabled = false;
    onDraw(value);
    const more = onEdit(key, now);
    if (more) await fill(more);
    else if (row.field.drives) await check();
  }

  // Fills in several values for the user to look at and save. A width that the
  // chip does not have becomes the nearest one.
  async function fill(wanted) {
    say("");
    for (const key in wanted) edits.set(key, wanted[key]);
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
    save.disabled = undo.disabled = true;
    say(text.saving);
    try {
      const answer = await api("PATCH", path, values(), tag);
      if (!answer.error) edits.clear();
      draw(answer);
      if (answer.error) say(answer.error, true);
      else if (!answer.saved) say(text.notSaved, true);
      else say(answer.applied ? text.saved : text.notApplied, !answer.applied);
    } catch (e) {
      save.disabled = undo.disabled = false;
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
