// DOM helper, API client and live streams.
export function h(tag, props, ...children) {
  const node = document.createElement(tag);
  for (const name in props || {}) {
    const value = props[name];
    if (name.startsWith("on")) node.addEventListener(name.slice(2), value);
    else if (name in node) node[name] = value;
    else node.setAttribute(name, value);
  }
  // Text always becomes a text node, so data from the air cannot add markup.
  node.append(...children.flat(9).filter((c) => c != null));
  return node;
}

// One request at a time: the device has little memory for connections.
let queue = Promise.resolve();
export function get(path) {
  const run = async () => {
    const response = await fetch("/api/v1/" + path, { signal: AbortSignal.timeout(10000) });
    if (!response.ok) throw new Error("HTTP " + response.status);
    return response.json();
  };
  const result = queue.then(run, run);
  queue = result.catch(() => {});
  return result;
}

// Ask again while the page is shown and visible. The next request starts after
// the answer to the last one, so a slow device never gets a backlog.
export function poll(page, path, seconds, draw) {
  const step = async () => {
    if (!page.isConnected) return;
    if (!document.hidden)
      try {
        const data = await get(path);
        if (page.isConnected) draw(data);
        document.body.classList.remove("offline");
      } catch (e) {
        document.body.classList.add("offline");
      }
    setTimeout(step, seconds * 1000);
  };
  setTimeout(step);
}

// Listen to a live stream until the page is left, and connect again after a
// break. The device serves the streams on their own port.
export function stream(page, name, onData, onState) {
  const open = () => {
    if (!page.isConnected) return;
    const socket = new WebSocket("ws://" + location.hostname + ":81/" + name);
    const close = () => socket.close();
    page.addEventListener("leave", close);
    socket.onopen = () => onState(true);
    socket.onmessage = (e) => { if (page.isConnected) onData(e.data); };
    socket.onclose = () => {
      page.removeEventListener("leave", close);
      onState(false);
      setTimeout(open, 3000);
    };
  };
  setTimeout(open);
}

export const card = (title, ...children) => h("section", { className: "card" }, h("h2", null, title), children);

// A card with names and values. set() shows "-" for a value that is not known.
export function facts(title, names) {
  const values = names.map(() => h("dd", null, "-"));
  const node = card(title, h("dl", null, names.map((name, i) => [h("dt", null, name), values[i]])));
  node.set = (...now) => now.forEach((value, i) => values[i].replaceChildren(value ?? "-"));
  return node;
}

export function pill(node, on, text) {
  node.className = "pill " + (on ? "on" : "off");
  node.textContent = text;
  return node;
}
