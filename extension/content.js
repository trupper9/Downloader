// Records which keys were held on the click, so the background script decides whether to capture
// (e.g. Alt = let the browser download; Alt+Shift = force Downloader) and whether the right-click
// menu was opened, because "Save as" from there stays with the browser.
const KEY_ALT = 1;
const KEY_CTRL = 2;
const KEY_SHIFT = 4;

function keysOf(event) {
  let keys = 0;

  if (event.altKey) {
    keys |= KEY_ALT;
  }

  if (event.ctrlKey) {
    keys |= KEY_CTRL;
  }

  if (event.shiftKey) {
    keys |= KEY_SHIFT;
  }

  return keys;
}

function report(event) {
  chrome.runtime.sendMessage({ type: "click", keys: keysOf(event), menu: event.type === "contextmenu" }).catch(() => {});
}

document.addEventListener("mousedown", report, true);
document.addEventListener("auxclick", report, true);
document.addEventListener("contextmenu", report, true);
