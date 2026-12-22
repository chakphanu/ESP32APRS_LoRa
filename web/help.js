// The explanations in the language of the user: the one chosen here before, else that of the
// browser. What the other language does not have stays English.
import english from "./help.en.js";

export const language = (globalThis.localStorage?.lang || navigator.language).startsWith("th") ? "th" : "en";

const { default: own = {} } = language === "th" ? await import("./help.th.js").catch(() => ({})) : {};
export const help = { ...english, ...own };
for (const [key, words] of Object.entries(english)) if (typeof words === "object") help[key] = { ...words, ...own[key] };
