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

// ---------------------------------------------------------------------------------------------------
// "Download video" button: shown just outside a video, above its top-right corner (below it when there is
// no room above), while the mouse is over the video. Only when there is no room outside does it go inside.
// It lives in a closed shadow root, so the page CSS does not reach it, and only the button takes clicks.

const VIDEO_MIN_WIDTH = 240;
const VIDEO_MIN_HEIGHT = 135;
const VIDEO_SCAN_DELAY_MS = 500;
const VIDEO_HIDE_DELAY_MS = 400;
const VIDEO_RESULT_MS = 2000;
const BUTTON_MARGIN = 8;
const BUTTON_GAP = 4;
const SVG_NS = "http://www.w3.org/2000/svg";
const DOWNLOAD_ICON_PATH = "M7.25 1.5h1.5v7.19l2.47-2.47 1.06 1.06L8 11.56 3.72 7.28l1.06-1.06 2.47 2.47zM2.5 13h11v1.5h-11z";
const BUTTON_STYLE = `
  button {
    position: fixed; top: 0; left: 0; pointer-events: auto; display: flex; align-items: center; gap: 6px;
    margin: 0; padding: 5px 10px; border: 1px solid rgba(255, 255, 255, .3); border-radius: 6px;
    background: rgba(24, 24, 24, .88); color: #fff; font: 600 12px/16px "Segoe UI", system-ui, sans-serif;
    cursor: pointer; box-shadow: 0 2px 8px rgba(0, 0, 0, .35); white-space: nowrap;
  }
  button:hover { background: rgba(0, 95, 184, .95); }
  button:disabled { cursor: default; }
`;

const overlay = {
  enabled: false,
  started: false,
  listening: false,
  host: null,
  button: null,
  label: null,
  video: null,
  overButton: false,
  pointer: { x: -1, y: -1 },
  visible: new Set(),
  seen: new WeakSet(),
  intersection: null,
  resize: null,
  scanTimer: 0,
  hideTimer: 0,
  frame: 0,
  jobs: new Set(),
};

function isBigEnough(rect) {
  return rect.width >= VIDEO_MIN_WIDTH && rect.height >= VIDEO_MIN_HEIGHT;
}

function contains(rect, x, y) {
  return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

function videoAt(x, y) {
  for (const video of overlay.visible) {
    if (!video.isConnected) {
      overlay.visible.delete(video);
      continue;
    }

    const rect = video.getBoundingClientRect();

    if (!isBigEnough(rect) || !contains(rect, x, y)) {
      continue;
    }

    const style = getComputedStyle(video);

    if (style.visibility === "hidden" || Number(style.opacity) === 0) {
      continue;
    }

    return video;
  }

  return null;
}

function showResult(ok) {
  let key = "videoButtonFailed";

  if (ok) {
    key = "videoButtonSent";
  }

  overlay.label.textContent = chrome.i18n.getMessage(key);
  setTimeout(() => {
    overlay.label.textContent = chrome.i18n.getMessage("videoButton");
    overlay.button.disabled = false;
  }, VIDEO_RESULT_MS);
}

function sendVideo(event) {
  event.preventDefault();
  event.stopPropagation();

  if (overlay.button.disabled) {
    return;
  }

  overlay.button.disabled = true;
  chrome.runtime
    .sendMessage({ type: "videoButton" })
    .then((response) => showResult(Boolean(response && response.ok)))
    .catch(() => showResult(false));
}

// Built with DOM calls: pages with Trusted Types refuse innerHTML.
function downloadIcon() {
  const svg = document.createElementNS(SVG_NS, "svg");
  const path = document.createElementNS(SVG_NS, "path");
  svg.setAttribute("width", "14");
  svg.setAttribute("height", "14");
  svg.setAttribute("viewBox", "0 0 16 16");
  svg.setAttribute("aria-hidden", "true");
  path.setAttribute("fill", "currentColor");
  path.setAttribute("d", DOWNLOAD_ICON_PATH);
  svg.append(path);

  return svg;
}

function createOverlay() {
  const host = document.createElement("downloader-video-button");
  const styles = { all: "initial", position: "fixed", top: "0", left: "0", width: "0", height: "0", "z-index": "2147483647", "pointer-events": "none", display: "none" };

  for (const [name, value] of Object.entries(styles)) {
    host.style.setProperty(name, value, "important");
  }

  const root = host.attachShadow({ mode: "closed" });
  const style = document.createElement("style");
  style.textContent = BUTTON_STYLE;
  const button = document.createElement("button");
  button.type = "button";
  const label = document.createElement("span");
  label.textContent = chrome.i18n.getMessage("videoButton");
  button.append(downloadIcon(), label);
  button.addEventListener("click", sendVideo);

  // The player under the button must not take these as its own (pause, seek...).
  for (const type of ["mousedown", "mouseup", "pointerdown", "pointerup", "dblclick"]) {
    button.addEventListener(type, (event) => event.stopPropagation());
  }

  button.addEventListener("mouseenter", () => {
    overlay.overButton = true;
    clearTimeout(overlay.hideTimer);
  });
  button.addEventListener("mouseleave", () => {
    overlay.overButton = false;
    scheduleHide();
  });
  root.append(style, button);
  overlay.host = host;
  overlay.button = button;
  overlay.label = label;
}

function placeButton() {
  const video = overlay.video;

  if (!video) {
    return;
  }

  const rect = video.getBoundingClientRect();

  if (!video.isConnected || !isBigEnough(rect)) {
    hideButton();
    return;
  }

  const size = { width: overlay.button.offsetWidth, height: overlay.button.offsetHeight };
  const { left, top } = buttonPosition(rect, size, window.innerHeight);
  overlay.button.style.transform = `translate(${Math.round(left)}px, ${Math.round(top)}px)`;
}

// Right-aligned with the video, outside it so it does not cover the picture.
function buttonPosition(rect, size, viewportHeight) {
  const left = Math.max(rect.left, rect.right - size.width);
  const above = rect.top - size.height - BUTTON_GAP;

  if (above >= 0) {
    return { left, top: above };
  }

  const below = rect.bottom + BUTTON_GAP;

  if (below + size.height <= viewportHeight) {
    return { left, top: below };
  }

  const inside = Math.max(rect.left + BUTTON_MARGIN, rect.right - size.width - BUTTON_MARGIN);

  return { left: inside, top: Math.max(rect.top, 0) + BUTTON_MARGIN };
}

function showButton(video) {
  clearTimeout(overlay.hideTimer);

  if (!overlay.host) {
    createOverlay();
  }

  if (overlay.host.parentNode !== document.documentElement) {
    document.documentElement.append(overlay.host);
  }

  if (overlay.video !== video) {
    overlay.resize.disconnect();
    overlay.resize.observe(video);
    overlay.video = video;
  }

  overlay.host.style.setProperty("display", "block", "important");
  placeButton();
}

function hideButton() {
  clearTimeout(overlay.hideTimer);
  overlay.video = null;
  overlay.overButton = false;

  if (overlay.resize) {
    overlay.resize.disconnect();
  }

  if (overlay.host) {
    overlay.host.style.setProperty("display", "none", "important");
  }
}

function scheduleHide() {
  clearTimeout(overlay.hideTimer);
  overlay.hideTimer = setTimeout(() => {
    if (!overlay.overButton) {
      hideButton();
    }
  }, VIDEO_HIDE_DELAY_MS);
}

// Nothing over a video in fullscreen: it would only get in the way of watching.
function updateHover() {
  if (!overlay.enabled) {
    return;
  }

  if (document.fullscreenElement) {
    hideButton();
    return;
  }

  const video = videoAt(overlay.pointer.x, overlay.pointer.y);

  if (video) {
    showButton(video);
    return;
  }

  if (!overlay.overButton && overlay.video) {
    scheduleHide();
  }
}

// One animation frame runs every job asked for since the last one (follow the mouse, move the button).
// The frame is released before the jobs run, so a job can always ask for the next frame.
function nextFrame(work) {
  overlay.jobs.add(work);

  if (overlay.frame) {
    return;
  }

  overlay.frame = requestAnimationFrame(() => {
    overlay.frame = 0;
    const jobs = [...overlay.jobs];
    overlay.jobs.clear();

    for (const job of jobs) {
      job();
    }
  });
}

function onPointerMove(event) {
  overlay.pointer = { x: event.clientX, y: event.clientY };
  nextFrame(updateHover);
}

function onViewportChange() {
  if (overlay.video) {
    nextFrame(placeButton);
  }
}

// Mouse handlers are only added once the page has a video: pages without one pay nothing.
function listenToPointer() {
  if (overlay.listening) {
    return;
  }

  overlay.listening = true;
  window.addEventListener("mousemove", onPointerMove, { capture: true, passive: true });
  window.addEventListener("scroll", onViewportChange, { capture: true, passive: true });
  window.addEventListener("resize", onViewportChange, { passive: true });
  document.addEventListener("mouseleave", scheduleHide);
  document.addEventListener("fullscreenchange", hideButton);
}

function scanVideos() {
  overlay.scanTimer = 0;
  const videos = document.getElementsByTagName("video");

  for (const video of videos) {
    if (overlay.seen.has(video)) {
      continue;
    }

    overlay.seen.add(video);
    overlay.intersection.observe(video);
  }

  if (videos.length > 0) {
    listenToPointer();
  }
}

function scheduleScan() {
  if (!overlay.scanTimer) {
    overlay.scanTimer = setTimeout(scanVideos, VIDEO_SCAN_DELAY_MS);
  }
}

function startVideoButton() {
  if (overlay.started || !/^https?:$/.test(location.protocol)) {
    return;
  }

  overlay.started = true;
  overlay.intersection = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (entry.isIntersecting) {
        overlay.visible.add(entry.target);
        continue;
      }

      overlay.visible.delete(entry.target);
    }
  });
  overlay.resize = new ResizeObserver(() => nextFrame(placeButton));
  new MutationObserver(scheduleScan).observe(document, { childList: true, subtree: true });
  scheduleScan();
}

function setVideoButton(enabled) {
  overlay.enabled = enabled;

  if (!enabled) {
    hideButton();
    return;
  }

  startVideoButton();
}

chrome.storage.local.get("enabled").then(({ enabled = true }) => setVideoButton(enabled), () => {});
chrome.storage.onChanged.addListener((changes, area) => {
  if (area === "local" && changes.enabled) {
    setVideoButton(changes.enabled.newValue !== false);
  }
});
