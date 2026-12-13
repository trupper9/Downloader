const HOST = "com.downloader.host";
const checkbox = document.getElementById("enabled");
const status = document.getElementById("status");

function showStatus(ok, text) {
  status.className = "fail";

  if (ok) {
    status.className = "ok";
  }

  status.textContent = text;
}

async function loadToggle() {
  const { enabled = true } = await chrome.storage.local.get("enabled");
  checkbox.checked = enabled;
  await loadVideos();
}

// Shows the exact browser error: "host not found", "host has exited", "access forbidden"...
function hostError(response) {
  if (chrome.runtime.lastError) {
    return chrome.runtime.lastError.message;
  }

  if (!response) {
    return chrome.i18n.getMessage("hostNoAnswer");
  }

  return response.error || "";
}

function checkHost() {
  chrome.runtime.sendNativeMessage(HOST, { action: "ping" }, (response) => {
    const error = hostError(response);

    if (error || !response.ok) {
      showStatus(false, chrome.i18n.getMessage("popupDisconnected", [error]));
      return;
    }

    showStatus(true, chrome.i18n.getMessage("popupConnected"));
  });
}

const videos = document.getElementById("videos");
const videoList = document.getElementById("video-list");
const videoHint = document.getElementById("video-hint");
const tryPage = document.getElementById("try-page");
const videoResult = document.getElementById("video-result");
let activeTabId = -1;

function formatSize(bytes) {
  const units = ["KB", "MB", "GB"];
  let value = bytes / 1024;
  let unit = 0;

  while (value >= 1024 && unit < units.length - 1) {
    value /= 1024;
    unit += 1;
  }

  return `${value.toLocaleString(chrome.i18n.getUILanguage(), { maximumFractionDigits: 1 })} ${units[unit]}`;
}

function fileNameOf(url) {
  const name = new URL(url).pathname.split("/").pop();

  try {
    return decodeURIComponent(name);
  } catch {
    return name;
  }
}

function kindLabel(item) {
  if (item.kind !== "file") {
    return item.kind.toUpperCase();
  }

  const name = fileNameOf(item.url);
  const dot = name.lastIndexOf(".");

  if (dot > 0) {
    return name.slice(dot + 1).toUpperCase();
  }

  return chrome.i18n.getMessage("popupKindFile");
}

function videoName(item) {
  if (item.quality) {
    return item.quality;
  }

  return fileNameOf(item.url) || new URL(item.url).hostname;
}

async function sendVideo(message) {
  videoResult.textContent = "";
  const response = await chrome.runtime.sendMessage({ ...message, tabId: activeTabId }).catch((error) => ({ ok: false, error: error.message }));

  if (response && response.ok) {
    videoResult.textContent = chrome.i18n.getMessage("popupSent");
    return;
  }

  videoResult.textContent = chrome.i18n.getMessage("popupSendFailed", [(response && response.error) || chrome.i18n.getMessage("hostNoAnswer")]);
}

function videoRow(name, meta, message) {
  const row = document.createElement("li");
  const text = document.createElement("div");
  const title = document.createElement("div");
  const details = document.createElement("div");
  const button = document.createElement("button");
  text.className = "video-text";
  title.className = "video-name";
  details.className = "video-meta";
  title.textContent = name;
  details.textContent = meta;
  button.type = "button";
  button.textContent = chrome.i18n.getMessage("popupDownload");
  button.addEventListener("click", () => sendVideo(message));
  text.append(title);

  if (meta) {
    text.append(details);
  }

  row.append(text, button);

  return row;
}

function itemRow(item) {
  const meta = [kindLabel(item)];

  if (item.size > 0) {
    meta.push(formatSize(item.size));
  }

  const row = videoRow(videoName(item), meta.join(" · "), { type: "videoDownload", url: item.url });
  row.title = item.url;

  return row;
}

function showVideos(answer) {
  videoList.replaceChildren();
  videoHint.hidden = true;
  tryPage.hidden = true;

  if (!answer || !answer.ok || !answer.web) {
    videos.hidden = true;
    return;
  }

  videos.hidden = false;

  if (answer.site) {
    videoList.append(videoRow(chrome.i18n.getMessage("popupSiteVideo"), "", { type: "videoDownload", site: true }));
    return;
  }

  videoList.append(...answer.items.map(itemRow));

  if (answer.items.length === 0) {
    videoHint.hidden = false;
    tryPage.hidden = false;
  }
}

// Videos the background found on the active tab; hidden while capture is off.
async function loadVideos() {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });

  if (!tab || !checkbox.checked) {
    videos.hidden = true;
    return;
  }

  activeTabId = tab.id;
  showVideos(await chrome.runtime.sendMessage({ type: "videoList", tabId: tab.id }).catch(() => null));
}

// Popup texts in the browser language (_locales).
for (const element of document.querySelectorAll("[data-i18n]")) {
  element.textContent = chrome.i18n.getMessage(element.dataset.i18n);
}

checkbox.addEventListener("change", async () => {
  await chrome.storage.local.set({ enabled: checkbox.checked });
  await loadVideos();
});
tryPage.addEventListener("click", () => sendVideo({ type: "videoDownload", site: true }));
loadToggle();
checkHost();
