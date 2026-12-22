// The bar of the old pages in src/web/insecure_bar.h: it follows the mode of the device.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const source = readFileSync(new URL("../../src/web/insecure_bar.h", import.meta.url), "utf8");
const [start, rest] = [...source.matchAll(/R"\(([^]*?)\)"/g)].map((m) => m[1]);
const page = start + rest;
assert.match(page, /^<div id="insecure" style=[^>]+>\s*Any station can change and restart this device.*<a href="\/app#\/commands"/);
assert.ok(!/button|onclick/.test(page)); // Nothing closes it.

const bar = { hidden: true };
let answer = async () => ({ commands_insecure: true }), next, asked = 0;
globalThis.document = { getElementById: (id) => (assert.equal(id, "insecure"), bar) };
globalThis.fetch = async (path) => { asked++; assert.equal(path, "/api/v1/state"); return { json: answer }; };
globalThis.setTimeout = (run, ms) => { assert.equal(ms, 10000); next = run; };
const settle = async () => { for (let i = 0; i < 20; i++) await null; };
(0, eval)(page.match(/<script>([^]*)<\/script>/)[1]);
await settle();
assert.equal(bar.hidden, false);
// The device does not answer: the bar stays as it is, and the page asks again.
answer = async () => { throw new Error("offline"); };
next();
await settle();
assert.equal(bar.hidden, false);
answer = async () => ({ commands_insecure: false });
next();
await settle();
assert.ok(bar.hidden && asked === 3);
console.log("Bar of the old pages passed");
