// DOM helper, API client and live streams.
import { text } from "./text.js";
import { help } from "./help.js";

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

// A sentence with values in it, such as "Delete the file {name}?". Another language may
// have them in another order. pieces() gives a list for h(), so that a value can be a link.
export const pieces = (words, values) => words.split(/\{(\w+)\}/).map((piece, i) => (i % 2 ? values[piece] : piece));
export const fill = (words, values) => pieces(words, values).join("");

// The words for an answer with a code, a refusal or the good end of an upload. A device
// that is newer than the words sends its own text.
export function words(answer) {
  const known = Object.hasOwn(help.problems, answer.code || "") ? help.problems[answer.code] : answer.error || answer.failed || answer.done;
  return known && (answer.line ? text.line + " " + answer.line + ": " : "") + fill(known, answer);
}

// The parts of the present page with changes that are not saved: leaving loses them.
const unsaved = new Set();
export const keep = (node, changed) => { changed ? unsaved.add(node) : unsaved.delete(node); };
export function hasChanges() {
  // A page that was left has lost its own.
  for (const node of unsaved) if (!node.isConnected) unsaved.delete(node);
  return unsaved.size > 0;
}

// One request at a time: the device has little memory for connections. An answer
// that explains a refusal by its fields is not an error; it has "error" set.
let queue = Promise.resolve();
const needsLogin = /^(settings|commands|device|messages|files|log|memory)/;
// Whether the browser has the password, as far as this tab knows.
export const loggedIn = () => Boolean(sessionStorage.login);
export function api(method, path, body, tag) {
  const run = async () => {
    for (let tries = 1; ; tries++) {
      let response;
      try {
        response = await fetch("/api/v1/" + path, {
          method, headers: tag ? { "If-Match": '"' + tag + '"' } : {}, body: body && JSON.stringify(body),
          // The user may have to log in first.
          signal: AbortSignal.timeout(needsLogin.test(path) ? 120000 : 10000),
        });
      } catch (e) {
        throw Object.assign(new Error(help.notReached), { lost: true });
      } finally {
        // Any answer shows that the device is there, a refusal too.
        document.body.classList.toggle("offline", !response);
      }
      if (response.status === 503 && tries < 4) {
        await new Promise((done) => setTimeout(done, 1000));
        continue;
      }
      if (response.status === 401) delete sessionStorage.login;
      else if (response.ok && needsLogin.test(path)) sessionStorage.login = 1;
      const answer = await response.json().catch(() => ({}));
      if (!response.ok && !answer.fields) throw new Error(words(answer) || (response.status === 401 ? help.notLoggedIn : "HTTP " + response.status));
      return answer;
    }
  };
  const result = queue.then(run, run);
  queue = result.catch(() => {});
  return result;
}
export const get = (path) => api("GET", path);

// Work that takes the device longer than an answer: start it, and ask until it has ended.
// The good end of one that restarts the device is that it no longer answers.
export async function job(path, body, restarts) {
  const { job: mine } = await api("POST", path, body);
  for (;;) {
    await new Promise((done) => setTimeout(done, 2000));
    let now;
    try { now = await get("device/job"); } catch (e) {
      if (restarts && e.lost) return;
      throw e;
    }
    if (now.job !== mine) {
      if (restarts) return;
      throw new Error(help.jobLost);
    }
    if (now.failed) throw new Error(words(now));
    if (!now.running) return now.result;
  }
}

// "2026-12-22T21:04:00.000Z", but on the clock of a device with this time zone.
export const deviceTime = (seconds, zone) => new Date((seconds + zone * 3600) * 1000).toISOString();
// For a table: "21:04:00" today, and "21d 21:04" on another day.
export function shortTime(seconds, zone) {
  const at = deviceTime(seconds, zone), today = deviceTime(Date.now() / 1000, zone);
  return at.slice(0, 10) === today.slice(0, 10) ? at.slice(11, 19) : at.slice(8, 10) + "d " + at.slice(11, 16);
}

// Ask again while the page is shown and visible. The next request starts after
// the answer to the last one, so a slow device never gets a backlog. The path may
// be a function. A draw() that returns "again" has not got all, and is not made to wait.
export function poll(page, path, seconds, draw) {
  const step = async () => {
    if (!page.isConnected) return;
    let wait = seconds;
    if (!document.hidden)
      try {
        const data = await get(path.call ? path() : path);
        if (page.isConnected && draw(data) === "again") wait = 0;
      } catch (e) { /* The next answer may be better. */ }
    setTimeout(step, wait * 1000);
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
    socket.onclose = ({ code }) => {
      page.removeEventListener("leave", close);
      // The device has a few places for each stream.
      const full = code === 1013;
      onState(false, full);
      setTimeout(open, full ? 15000 : 3000);
    };
  };
  setTimeout(open);
}

// A memory as "used/free/total" in units of 1024 bytes, as the size of a chip is given.
export const usage = (used, size) => [used, size - used, size].map((bytes) => (bytes / 1024).toFixed(1)).join("/");

// The power behind a PA is never more than an estimate, so it has no decimals.
export function about(dBm) {
  const whole = Math.round(dBm), mW = 10 ** (whole / 10), two = (n) => Number(n.toPrecision(2));
  return `${text.nearly} ${whole} dBm (${mW < 1000 ? two(mW) + " mW" : two(mW / 1000) + " W"})`;
}

export const card = (title, ...children) => h("section", { className: "card" }, h("h2", null, title), children);

// A card with names and values. set() shows "-" for a value that is not known.
export function facts(title, names) {
  const values = names.map(() => h("dd", null, "-"));
  const node = card(title, h("dl", null, names.map((name, i) => [h("dt", null, name), values[i]])));
  node.set = (...now) => now.forEach((value, i) => values[i].replaceChildren(value ?? "-"));
  return node;
}

// A closed part that builds its content when it is opened first. Settings need a
// login, so a page that anyone may read asks for them only then.
export function later(title, build) {
  const node = h("details", { className: "card", ontoggle: () => {
    if (node.open && node.children.length === 1) node.append(build());
  } }, h("summary", null, title));
  return node;
}

export function pill(node, on, text) {
  node.className = "pill " + (on ? "on" : "off");
  node.textContent = text;
  return node;
}
