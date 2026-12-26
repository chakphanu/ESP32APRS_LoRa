// The part of a page that the modules in web/ use, for tests in node. Properties
// and events only: what a browser really shows is not covered.
class Element extends EventTarget {
  #value = "";
  parent = null;
  nodes = [];
  attributes = new Map();
  dataset = {};
  style = {};
  className = "";
  hidden = false;
  disabled = false;
  checked = false;
  open = false;
  type = "";
  id = "";
  htmlFor = "";
  noValidate = false;
  maxLength = -1;
  placeholder = "";
  autocomplete = "";
  min = "";
  max = "";
  step = "";
  href = "";
  title = "";
  constructor(tag) { super(); this.tagName = tag.toUpperCase(); }
  get value() {
    if (this.tagName === "SELECT") return (this.options.find((o) => o.value === this.#value) || this.options[0])?.value ?? "";
    return this.#value;
  }
  set value(now) {
    this.#value = this.type === "number" && (now === "" || isNaN(now)) ? "" : String(now);
  }
  get options() { return this.children; }
  get hash() { return this.href.includes("#") ? this.href.slice(this.href.indexOf("#")) : ""; }
  get children() { return this.nodes.filter((n) => n instanceof Element); }
  get childElementCount() { return this.children.length; }
  get firstChild() { return this.nodes[0] ?? null; }
  get lastChild() { return this.nodes.at(-1) ?? null; }
  get isConnected() { return this === document.body || Boolean(this.parent?.isConnected); }
  get textContent() { return this.nodes.map((n) => (n instanceof Element ? n.textContent : n)).join(""); }
  set textContent(words) { this.replaceChildren(String(words)); }
  get classList() {
    const names = () => new Set(this.className.split(" ").filter(Boolean)), keep = (set) => { this.className = [...set].join(" "); };
    return {
      contains: (name) => names().has(name),
      add: (name) => keep(names().add(name)),
      remove: (name) => { const set = names(); set.delete(name); keep(set); },
      toggle: (name, on = !names().has(name)) => { const set = names(); on ? set.add(name) : set.delete(name); keep(set); return on; },
    };
  }
  setAttribute(name, value) { this.attributes.set(name, String(value)); }
  getAttribute(name) { return this.attributes.get(name) ?? null; }
  removeAttribute(name) { this.attributes.delete(name); }
  #adopt(nodes) {
    return nodes.map((n) => {
      if (!(n instanceof Element)) return String(n);
      n.remove();
      n.parent = this;
      return n;
    });
  }
  append(...nodes) { this.nodes.push(...this.#adopt(nodes)); }
  prepend(...nodes) { this.nodes.unshift(...this.#adopt(nodes)); }
  replaceChildren(...nodes) {
    for (const n of this.children) n.parent = null;
    this.nodes = [];
    this.append(...nodes);
  }
  before(...nodes) { const up = this.parent, added = up.#adopt(nodes); up.nodes.splice(up.nodes.indexOf(this), 0, ...added); }
  after(...nodes) { const up = this.parent, added = up.#adopt(nodes); up.nodes.splice(up.nodes.indexOf(this) + 1, 0, ...added); }
  replaceWith(...nodes) { if (!this.parent) return; this.before(...nodes); this.remove(); }
  remove() {
    if (this.parent) this.parent.nodes.splice(this.parent.nodes.indexOf(this), 1);
    this.parent = null;
    if (document.activeElement === this) document.activeElement = document.body;
  }
  focus() {
    const last = document.activeElement;
    if (last === this) return;
    document.activeElement = this;
    last.dispatchEvent(new Event("blur"));
  }
  click() {
    if (this.disabled) return;
    this.focus();
    this.dispatchEvent(new Event("click"));
  }
  scrollIntoView() {}
  * all() { for (const n of this.children) { yield n; yield* n.all(); } }
}

globalThis.sessionStorage = {};
export const document = globalThis.document = {
  createElement: (tag) => new Element(tag), createElementNS: (space, tag) => Object.assign(new Element(tag), { namespaceURI: space }), hidden: false, title: "", documentElement: new Element("html"),
};
document.body = document.activeElement = new Element("body");
export const byId = (id) => [...document.body.all()].find((n) => n.id === id);
export const button = (words) => [...document.body.all()].find((n) => n.tagName === "BUTTON" && n.textContent === words);

// What a user does. A browser fires "change" when an edited control loses the focus.
export function type(node, words) {
  node.focus();
  node.value = words;
  node.dispatchEvent(new Event("input"));
}
export function commit(node) { node.dispatchEvent(new Event("change")); }
export function leave(node) {
  commit(node);
  document.body.focus();
}
export function pick(node, value) {
  node.focus();
  if (node.type === "checkbox") node.checked = value;
  else node.value = String(value);
  node.dispatchEvent(new Event("input"));
  commit(node);
}
export const submit = (node) => {
  while (node.tagName !== "FORM") node = node.parent;
  node.dispatchEvent(new Event("submit", { cancelable: true }));
};

// Let everything that is ready run, and timers without a delay.
export async function settle() {
  for (let i = 0; i < 5; i++) await new Promise((done) => setTimeout(done, 1));
}
