// The explanations in the language of the device: the one that is set, or without one that of
// the browser. What the other language does not have stays English.
import english from "./help.en.js";

// To add a language, name it here and give it a file of its own beside that of Thai.
export const languages = { en: "English", th: "\u0e44\u0e17\u0e22" };
const known = (wanted) => Object.keys(languages).find((code) => code === wanted?.toLowerCase().split("-")[0]);
export const languageFor = (chosen) => known(chosen) || known(navigator.language) || "en";
// The browser remembers what the device has said last, so that a page need not wait for it.
export const language = languageFor(globalThis.localStorage?.lang);

const { default: own = {} } = language === "en" ? {} : await import("./help." + language + ".js").catch(() => ({}));
export const help = { ...english, ...own };
for (const [key, words] of Object.entries(english)) if (typeof words === "object") help[key] = { ...words, ...own[key] };
