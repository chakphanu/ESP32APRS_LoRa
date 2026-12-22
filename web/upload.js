// Sends one file as a form does. fetch() does not tell how much has left.
export function upload(path, field, file, onProgress) {
  return new Promise((done, failed) => {
    const request = new XMLHttpRequest(), data = new FormData();
    data.append(field, file);
    request.upload.addEventListener("progress", ({ loaded, total }) => onProgress(Math.round(100 * loaded / total)));
    request.addEventListener("load", () => (request.status === 200 ? done(request.responseText) : failed(new Error(request.responseText || "HTTP " + request.status))));
    request.addEventListener("error", () => failed(new Error("")));
    request.open("POST", path);
    request.send(data);
  });
}
