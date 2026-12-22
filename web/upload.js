import { words } from "./core.js";
import { help } from "./help.js";

function told({ responseText, status }) {
  try { return words(JSON.parse(responseText)); } catch (e) { return status === 401 ? help.notLoggedIn : "HTTP " + status; }
}

// Sends one file as a form does. fetch() does not tell how much has left.
export function upload(path, field, file, onProgress) {
  return new Promise((done, failed) => {
    const request = new XMLHttpRequest(), data = new FormData();
    data.append(field, file);
    request.upload.addEventListener("progress", ({ loaded, total }) => onProgress(Math.round(100 * loaded / total)));
    request.addEventListener("load", () => (request.status === 200 ? done(told(request)) : failed(new Error(told(request)))));
    request.addEventListener("error", () => failed(new Error("")));
    request.open("POST", path);
    request.send(data);
  });
}
