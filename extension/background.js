// Captures browser downloads and hands them to Downloader through the native messaging host.
// What to capture comes from the app Options (file types, ignored sites and keys).
// If the app cannot take it, the download goes back to the browser.

const HOST = "com.downloader.host";
const MENU_ID = "send-to-downloader";
const CONFIG_MAX_AGE_MS = 60 * 1000;
const CLICK_MAX_AGE_MS = 4000;
// Time to pick "Save as" in the menu after opening it.
const MENU_MAX_AGE_MS = 60 * 1000;
const BINARY_MIME_TYPES = ["application/octet-stream", "application/x-msdownload", "application/zip", "binary/octet-stream"];

// URLs we handed back to the browser ourselves: they must not be captured again.
const returnedToBrowser = new Set();
let lastClick = { keys: 0, time: 0, menu: false };
let config = null;
let configTime = 0;

function isWebUrl(url) {
  return /^https?:\/\//i.test(url || "");
}

function baseName(path) {
  return (path || "").split(/[\\/]/).pop();
}

function extensionOf(name) {
  const clean = (name || "").split(/[?#]/)[0];
  const dot = clean.lastIndexOf(".");

  if (dot < 0 || dot === clean.length - 1) {
    return "";
  }

  return clean.slice(dot + 1).toLowerCase();
}

function wildcardToRegex(pattern) {
  const escaped = pattern.toLowerCase().replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*").replace(/\?/g, ".");

  return new RegExp(`^${escaped}$`);
}

function matchesAny(value, patterns) {
  return patterns.some((pattern) => wildcardToRegex(pattern).test(value));
}

function hostOf(url) {
  return new URL(url).hostname.toLowerCase();
}

function talkToHost(message) {
  return new Promise((resolve) => {
    chrome.runtime.sendNativeMessage(HOST, message, (response) => {
      if (chrome.runtime.lastError) {
        resolve({ ok: false, error: chrome.runtime.lastError.message });
        return;
      }

      resolve(response || { ok: false, error: chrome.i18n.getMessage("hostNoAnswer") });
    });
  });
}

async function currentConfig() {
  if (config && Date.now() - configTime < CONFIG_MAX_AGE_MS) {
    return config;
  }

  const response = await talkToHost({ action: "config" });

  if (response.ok) {
    config = response;
    configTime = Date.now();
  }

  return config;
}

async function captureEnabled() {
  const { enabled = true } = await chrome.storage.local.get("enabled");

  return enabled;
}

function recentKeys() {
  if (Date.now() - lastClick.time > CLICK_MAX_AGE_MS) {
    return 0;
  }

  return lastClick.keys;
}

// The last gesture on the page opened the right-click menu: the download came from "Save as",
// "Save image as" or "Save link as". A normal click after that clears the mark.
function fromContextMenu() {
  return lastClick.menu && Date.now() - lastClick.time <= MENU_MAX_AGE_MS;
}

function isWantedType(settings, item, url) {
  const extension = extensionOf(baseName(item.filename)) || extensionOf(new URL(url).pathname);

  if (extension) {
    return matchesAny(extension, settings.captureTypes);
  }

  return BINARY_MIME_TYPES.includes((item.mime || "").toLowerCase());
}

async function shouldCapture(item, url) {
  if (returnedToBrowser.delete(url)) {
    return false;
  }

  if (!isWebUrl(url) || item.state !== "in_progress" || !(await captureEnabled())) {
    return false;
  }

  const settings = await currentConfig();

  if (!settings) {
    return false;
  }

  const keys = recentKeys();

  if (settings.preventKeys && keys === settings.preventKeys) {
    return false;
  }

  if (settings.forceKeys && keys === settings.forceKeys) {
    return true;
  }

  if (!settings.captureMenu && fromContextMenu()) {
    return false;
  }

  if (matchesAny(hostOf(url), settings.ignoredSites)) {
    return false;
  }

  return isWantedType(settings, item, url);
}

async function cookieHeader(url) {
  const cookies = await chrome.cookies.getAll({ url });

  return cookies.map((cookie) => `${cookie.name}=${cookie.value}`).join("; ");
}

async function buildRequest(url, referrer, fileName) {
  return {
    action: "add",
    url,
    referrer: referrer || "",
    fileName: fileName || "",
    cookies: await cookieHeader(url),
    userAgent: navigator.userAgent,
  };
}

function returnToBrowser(url) {
  returnedToBrowser.add(url);
  chrome.downloads.download({ url });
}

const ALL_KEYS = 7;

// Only accepts the click notice from our own content script, with a valid key number.
chrome.runtime.onMessage.addListener((message, sender) => {
  if (sender.id !== chrome.runtime.id || !message || message.type !== "click") {
    return;
  }

  if (!Number.isInteger(message.keys) || message.keys < 0 || message.keys > ALL_KEYS) {
    return;
  }

  lastClick = { keys: message.keys, time: Date.now(), menu: message.menu === true };
});

// Takes the download from the browser, or hands it back if the app cannot take it.
async function capture(item, url) {
  await chrome.downloads.cancel(item.id);
  await chrome.downloads.erase({ id: item.id });
  const result = await talkToHost(await buildRequest(url, item.referrer, baseName(item.filename)));

  if (result.ok) {
    return;
  }

  console.warn("Downloader is not available, handing back to the browser:", result.error);
  returnToBrowser(url);
}

// Every new download goes through here before the browser picks its name. Deciding at this step matters:
// with "Ask where to save each file" on, the browser opens its own "Save as" right after it, and a
// download cancelled later (onCreated) left that window open next to ours.
async function decide(item, suggest) {
  const url = item.finalUrl || item.url;
  const wanted = await shouldCapture(item, url).catch(() => false);

  if (!wanted) {
    suggest();
    return;
  }

  await capture(item, url);
}

chrome.downloads.onDeterminingFilename.addListener((item, suggest) => {
  decide(item, suggest);

  // The answer (suggest) comes later, after asking the app for its settings.
  return true;
});

chrome.runtime.onInstalled.addListener(() => {
  chrome.contextMenus.create({
    id: MENU_ID,
    title: chrome.i18n.getMessage("menuDownload"),
    contexts: ["link", "video", "audio", "image"],
  });
});

chrome.contextMenus.onClicked.addListener(async (info, tab) => {
  const url = info.linkUrl || info.srcUrl;

  if (info.menuItemId !== MENU_ID || !isWebUrl(url)) {
    return;
  }

  await talkToHost(await buildRequest(url, tab && tab.url, ""));
});
