// web/help.js: which language the explanations have, and what stays English.
import assert from "node:assert/strict";
import { cpSync, mkdirSync, rmSync, writeFileSync } from "node:fs";

const folder = process.env.WEB + "/language";
mkdirSync(folder);
cpSync(process.env.WEB + "/help.js", folder + "/help.js");
writeFileSync(folder + "/help.en.js", 'export default { a: "one", b: "two", table: { c: "three", d: "four" }, more: { e: "five" } };');
writeFileSync(folder + "/help.th.js", 'export default { a: "ONE", table: { d: "FOUR", f: "SIX" } };');
let turn = 0;
async function open(browser, chosen) {
  Object.defineProperty(globalThis, "navigator", { value: { language: browser }, configurable: true });
  globalThis.localStorage = chosen ? { lang: chosen } : {};
  return import(folder + "/help.js?" + ++turn);
}
const english = { a: "one", b: "two", table: { c: "three", d: "four" }, more: { e: "five" } };
const mixed = { a: "ONE", b: "two", table: { c: "three", d: "FOUR", f: "SIX" }, more: { e: "five" } };
for (const [browser, chosen, language, words] of [["en-US", "", "en", english], ["th-TH", "", "th", mixed], ["th", "", "th", mixed],
  ["th-TH", "en", "en", english], ["de", "th", "th", mixed], ["TH", "", "th", mixed],
  ["th-TH", "xx", "th", mixed], ["de", "constructor", "en", english]]) {
  const now = await open(browser, chosen);
  assert.deepEqual([now.language, now.help], [language, words], browser + " " + chosen);
}
{
  const { languageFor, languages } = await open("th-TH", "en");
  assert.deepEqual(["en", "th", "", undefined].map(languageFor), ["en", "th", "th", "th"], "the choice of the device before that of the browser");
  assert.deepEqual(Object.keys(languages), ["en", "th"]);
}
// The file did not arrive: the page works in English.
cpSync(folder, folder + "2", { recursive: true });
rmSync(folder + "2/help.th.js");
assert.deepEqual((await import(folder + "2/help.js")).help, english);
console.log("Language choice passed");
