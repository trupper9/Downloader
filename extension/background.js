// Captures browser downloads and hands them to Downloader through the native messaging host.
// What to capture comes from the app Options (file types, ignored sites and keys).
// If the app cannot take it, the download goes back to the browser.

const HOST = "com.downloader.host";
const MENU_ID = "send-to-downloader";
const CLICK_MAX_AGE_MS = 4000;
// Time to pick "Save as" in the menu after opening it.
const MENU_MAX_AGE_MS = 60 * 1000;
const BINARY_MIME_TYPES = ["application/octet-stream", "application/x-msdownload", "application/zip", "binary/octet-stream"];

// URLs we handed back to the browser ourselves: they must not be captured again.
const returnedToBrowser = new Set();
let lastClick = { keys: 0, time: 0, menu: false };
// Last answer from the app, used only when it cannot answer now.
let config = null;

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

// Asked on every download: a link the app just added to the browser list must count at once.
async function currentConfig() {
  const response = await talkToHost({ action: "config" });

  if (response.ok) {
    config = response;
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

  // Links the user chose to always download with the browser.
  const browserLinks = settings.browserLinks || [];

  if (browserLinks.includes(item.url) || browserLinks.includes(url)) {
    return false;
  }

  return isWantedType(settings, item, url);
}

async function cookieHeader(url) {
  const cookies = await chrome.cookies.getAll({ url });

  return cookies.map((cookie) => `${cookie.name}=${cookie.value}`).join("; ");
}

async function buildRequest(url, referrer, fileName, link) {
  return {
    action: "add",
    url,
    link: link || url,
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
  const result = await talkToHost(await buildRequest(url, item.referrer, baseName(item.filename), item.url));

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

// ---------------------------------------------------------------------------------------------------
// Video detection: watches the responses of each tab for videos (files, HLS and DASH playlists), so the
// popup and the button over the video can send them to the app.

const MEDIA_MAX_ITEMS = 30;
const MEDIA_MAX_HIDDEN = 300;
const MEDIA_MIN_BYTES = 512 * 1024;
const PLAYLIST_MAX_BYTES = 512 * 1024;
const PLAYLIST_TIMEOUT_MS = 8000;
const MEDIA_KEY_PREFIX = "media:";
const HLS_TYPES = ["application/vnd.apple.mpegurl", "application/x-mpegurl", "audio/mpegurl", "audio/x-mpegurl"];
const DASH_TYPES = ["application/dash+xml"];
const FRAGMENT_TYPES = ["video/mp2t", "video/iso.segment"];
const FRAGMENT_EXTENSIONS = ["ts", "m4s", "aac"];
const FILE_EXTENSIONS = ["mp4", "webm", "m4v", "mov", "mkv", "flv", "mp3", "m4a", "ogg", "wav"];
// Query parameters that only pick a byte range of the same file (googlevideo-like URLs).
const RANGE_PARAMS = ["range", "rn", "rbuf"];
// Pages where sniffing cannot work (own streaming protocols): the app downloads the page itself with yt-dlp.
// Matched against "host/path"; any subdomain (www., m., music.) is accepted.
const SITE_PAGES = [
  "youtube\\.com/watch$",
  "youtube\\.com/shorts/",
  "youtu\\.be/.",
  "vimeo\\.com/\\d+",
  "dailymotion\\.com/video/",
  "twitch\\.tv/videos/",
  "x\\.com/[^/]+/status/",
  "twitter\\.com/[^/]+/status/",
  "instagram\\.com/reel/",
  "instagram\\.com/p/",
  "tiktok\\.com/@[^/]+/video/",
  "facebook\\.com/[^/]+/videos/",
  "facebook\\.com/watch(/|$)",
  "reddit\\.com/r/[^/]+/comments/",
].map((pattern) => new RegExp(`^(?:[a-z0-9-]+\\.)*${pattern}`));

// tabId -> Promise of { pageUrl, items, children, playlists }, also kept in storage.session.
const mediaTabs = new Map();

function isSitePage(url) {
  if (!isWebUrl(url)) {
    return false;
  }

  const parsed = new URL(url);

  return SITE_PAGES.some((pattern) => pattern.test(parsed.hostname + parsed.pathname));
}

function withoutHash(url) {
  return (url || "").split("#")[0];
}

function headerValue(headers, name) {
  const header = (headers || []).find((entry) => entry.name.toLowerCase() === name);

  if (!header) {
    return "";
  }

  return header.value || "";
}

// Total size of the file, also for a partial (206) answer; 0 when unknown.
function totalSize(statusCode, headers) {
  if (statusCode === 206) {
    const match = /\/\s*(\d+)\s*$/.exec(headerValue(headers, "content-range"));

    if (!match) {
      return 0;
    }

    return Number(match[1]);
  }

  return Number(headerValue(headers, "content-length")) || 0;
}

// "hls", "dash", "file", or "" for anything else (including HLS/DASH fragments).
function classifyMedia(url, contentType) {
  const type = (contentType || "").split(";")[0].trim().toLowerCase();
  const extension = extensionOf(new URL(url).pathname);

  if (FRAGMENT_TYPES.includes(type) || FRAGMENT_EXTENSIONS.includes(extension)) {
    return "";
  }

  if (HLS_TYPES.includes(type) || extension === "m3u8") {
    return "hls";
  }

  if (DASH_TYPES.includes(type) || extension === "mpd") {
    return "dash";
  }

  if (type.startsWith("video/") || type.startsWith("audio/")) {
    return "file";
  }

  if (FILE_EXTENSIONS.includes(extension) && !type.startsWith("text/")) {
    return "file";
  }

  return "";
}

// The same file asked in byte ranges is one item.
function mediaKey(url) {
  const parsed = new URL(url);
  parsed.hash = "";

  if (parsed.searchParams.has("range")) {
    RANGE_PARAMS.forEach((name) => parsed.searchParams.delete(name));
  }

  return parsed.href;
}

function emptyMedia(pageUrl) {
  return { pageUrl: pageUrl || "", items: [], children: [], playlists: [] };
}

function sessionKey(tabId) {
  return MEDIA_KEY_PREFIX + tabId;
}

// One shared promise per tab, so events arriving together change the same object.
function tabMedia(tabId) {
  if (!mediaTabs.has(tabId)) {
    const key = sessionKey(tabId);
    const loading = chrome.storage.session.get(key).then((stored) => stored[key] || emptyMedia()).catch(() => emptyMedia());
    mediaTabs.set(tabId, loading);
  }

  return mediaTabs.get(tabId);
}

async function saveMedia(tabId, state) {
  // The tab moved to another page meanwhile: this list is gone.
  if ((await mediaTabs.get(tabId)) !== state) {
    return;
  }

  await chrome.storage.session.set({ [sessionKey(tabId)]: state }).catch(() => {});
}

function mediaRank(item) {
  if ((item.kind === "hls" && item.master) || item.kind === "dash") {
    return 2;
  }

  if (item.kind === "file") {
    return 1;
  }

  return 0;
}

// Best first: HLS master or DASH, then the largest file, then the most recent.
function compareMedia(a, b) {
  return mediaRank(b) - mediaRank(a) || (b.size || 0) - (a.size || 0) || b.time - a.time;
}

// On site pages the sniffed items are fragments of the site's own protocol: only the page counts.
function visibleMedia(state, pageUrl) {
  if (isSitePage(pageUrl)) {
    return [];
  }

  return state.items.filter((item) => !state.children.includes(item.url)).sort(compareMedia);
}

async function showBadge(tabId, state) {
  let text = "";
  const count = visibleMedia(state, state.pageUrl).length;

  if (count > 0 && (await captureEnabled())) {
    text = String(count);
  }

  await Promise.resolve(chrome.action.setBadgeText({ tabId, text })).catch(() => {});
}

async function tabUrl(tabId) {
  const tab = await chrome.tabs.get(tabId).catch(() => null);

  if (!tab) {
    return "";
  }

  return tab.url || "";
}

async function clearTab(tabId, pageUrl) {
  const state = emptyMedia(pageUrl);
  mediaTabs.set(tabId, Promise.resolve(state));
  await saveMedia(tabId, state);
  await showBadge(tabId, state);
}

// Reads at most PLAYLIST_MAX_BYTES of a playlist, with the browser cookies; "" on any failure.
async function readPlaylist(url) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), PLAYLIST_TIMEOUT_MS);

  try {
    const response = await fetch(url, { credentials: "include", signal: controller.signal });

    if (!response.ok || !response.body) {
      return "";
    }

    const reader = response.body.getReader();
    const decoder = new TextDecoder();
    let text = "";
    let total = 0;

    while (total < PLAYLIST_MAX_BYTES) {
      const { done, value } = await reader.read();

      if (done) {
        break;
      }

      total += value.length;
      text += decoder.decode(value, { stream: true });
    }

    reader.cancel().catch(() => {});

    return text;
  } catch {
    return "";
  } finally {
    clearTimeout(timer);
  }
}

function resolveUrl(path, base) {
  try {
    return new URL(path, base).href;
  } catch {
    return "";
  }
}

// A master playlist lists its variants (#EXT-X-STREAM-INF + URI line) and renditions (URI="...").
function parsePlaylist(text, baseUrl) {
  const playlist = { master: false, children: [], quality: "" };
  let height = 0;
  let variantNext = false;

  for (const raw of (text || "").split(/\r?\n/)) {
    const line = raw.trim();
    const uri = /URI="([^"]+)"/.exec(line);

    if (line.startsWith("#EXT-X-STREAM-INF")) {
      const resolution = /RESOLUTION=\d+x(\d+)/i.exec(line);
      playlist.master = true;
      variantNext = true;
      height = Math.max(height, Number(resolution && resolution[1]) || 0);
      continue;
    }

    if ((line.startsWith("#EXT-X-MEDIA") || line.startsWith("#EXT-X-I-FRAME-STREAM-INF")) && uri) {
      playlist.master = true;
      playlist.children.push(resolveUrl(uri[1], baseUrl));
      continue;
    }

    if (line && !line.startsWith("#") && variantNext) {
      playlist.children.push(resolveUrl(line, baseUrl));
      variantNext = false;
    }
  }

  playlist.children = playlist.children.filter(isWebUrl).map(mediaKey);

  if (height > 0) {
    playlist.quality = `${height}p`;
  }

  return playlist;
}

async function inspectPlaylist(tabId, state, item) {
  const playlist = parsePlaylist(await readPlaylist(item.url), item.url);

  if (!playlist.master) {
    return;
  }

  item.master = true;
  item.quality = playlist.quality;
  state.children = state.children.concat(playlist.children).slice(-MEDIA_MAX_HIDDEN);
  state.items = state.items.filter((entry) => !state.children.includes(entry.url));
  await saveMedia(tabId, state);
  await showBadge(tabId, state);
}

async function recordMedia(details) {
  if (details.tabId < 0 || !isWebUrl(details.url) || details.statusCode < 200 || details.statusCode > 299) {
    return;
  }

  // Requests made by an extension (ours included: the playlist reads).
  if ((details.initiator || "").startsWith("chrome-extension://")) {
    return;
  }

  const headers = details.responseHeaders || [];
  const contentType = headerValue(headers, "content-type");
  const kind = classifyMedia(details.url, contentType);

  if (!kind) {
    return;
  }

  const size = totalSize(details.statusCode, headers);

  if (kind === "file" && size > 0 && size < MEDIA_MIN_BYTES) {
    return;
  }

  if (!(await captureEnabled())) {
    return;
  }

  const tabId = details.tabId;
  const state = await tabMedia(tabId);
  const url = mediaKey(details.url);

  if (state.children.includes(url)) {
    return;
  }

  if (!state.pageUrl) {
    state.pageUrl = await tabUrl(tabId);
  }

  let item = state.items.find((entry) => entry.url === url);

  if (!item) {
    item = { url, kind, size: 0, quality: "", contentType, time: 0, initiator: details.initiator || "" };
    state.items.push(item);
    state.items = state.items.slice(-MEDIA_MAX_ITEMS);
  }

  item.time = Date.now();
  item.size = Math.max(item.size, size);
  await saveMedia(tabId, state);
  await showBadge(tabId, state);

  if (kind !== "hls" || state.playlists.includes(url)) {
    return;
  }

  state.playlists = state.playlists.concat(url).slice(-MEDIA_MAX_HIDDEN);
  await inspectPlaylist(tabId, state, item);
}

chrome.webRequest.onResponseStarted.addListener(
  (details) => recordMedia(details).catch(() => {}),
  { urls: ["<all_urls>"], types: ["media", "xmlhttprequest", "other", "object"] },
  ["responseHeaders"],
);

// A new page in the tab starts a new list (a change of #hash only does not).
chrome.tabs.onUpdated.addListener(async (tabId, changeInfo) => {
  if (!changeInfo.url) {
    return;
  }

  const state = await tabMedia(tabId);

  if (withoutHash(state.pageUrl) === withoutHash(changeInfo.url)) {
    return;
  }

  await clearTab(tabId, changeInfo.url);
});

chrome.tabs.onRemoved.addListener(async (tabId) => {
  mediaTabs.delete(tabId);
  await chrome.storage.session.remove(sessionKey(tabId)).catch(() => {});
});

// Capture turned on or off in the popup: shows or hides the counts.
chrome.storage.onChanged.addListener(async (changes, area) => {
  if (area !== "local" || !changes.enabled) {
    return;
  }

  const stored = await chrome.storage.session.get(null).catch(() => ({}));

  for (const name of Object.keys(stored)) {
    if (!name.startsWith(MEDIA_KEY_PREFIX)) {
      continue;
    }

    const tabId = Number(name.slice(MEDIA_KEY_PREFIX.length));
    await showBadge(tabId, await tabMedia(tabId));
  }
});

// Sends a video to the app: the media URL's own cookies, the page as referrer, the tab title for the name.
async function sendMedia(tab, url, media) {
  if (!isWebUrl(url)) {
    return { ok: false, error: chrome.i18n.getMessage("videoBadAddress") };
  }

  let pageUrl = "";

  if (isWebUrl(tab.url)) {
    pageUrl = tab.url;
  }

  const request = await buildRequest(url, pageUrl, "");
  request.media = media;
  request.title = tab.title || "";
  request.pageUrl = pageUrl;

  return talkToHost(request);
}

async function sendPage(tab) {
  return sendMedia(tab, tab.url, "site");
}

// The button over the video: the page itself on site pages, else the best item found, else the page.
async function sendBest(tabId) {
  if (!(await captureEnabled())) {
    return { ok: false, error: "disabled" };
  }

  const tab = await chrome.tabs.get(tabId);

  if (isSitePage(tab.url)) {
    return sendPage(tab);
  }

  const [best] = visibleMedia(await tabMedia(tabId), tab.url);

  if (!best) {
    return sendPage(tab);
  }

  return sendMedia(tab, best.url, best.kind);
}

// Only items on the tab's list can be sent from the popup, never an arbitrary address.
async function sendItem(tabId, url) {
  const tab = await chrome.tabs.get(tabId);
  const item = visibleMedia(await tabMedia(tabId), tab.url).find((entry) => entry.url === url);

  if (!item) {
    return { ok: false, error: chrome.i18n.getMessage("videoNotFound") };
  }

  return sendMedia(tab, item.url, item.kind);
}

async function listMedia(tabId) {
  const tab = await chrome.tabs.get(tabId);
  const items = visibleMedia(await tabMedia(tabId), tab.url).map((item) => ({
    url: item.url,
    kind: item.kind,
    size: item.size,
    quality: item.quality,
    contentType: item.contentType,
  }));

  return { ok: true, site: isSitePage(tab.url), web: isWebUrl(tab.url), items };
}

function fromExtensionPage(sender) {
  return !sender.tab && (sender.url || "").startsWith(chrome.runtime.getURL(""));
}

// Returns the work for a video message, or null when it is not one we accept.
function videoMessage(message, sender) {
  if (message.type === "videoButton" && sender.tab && Number.isInteger(sender.tab.id)) {
    return sendBest(sender.tab.id);
  }

  if (!fromExtensionPage(sender) || !Number.isInteger(message.tabId)) {
    return null;
  }

  if (message.type === "videoList") {
    return listMedia(message.tabId);
  }

  if (message.type === "videoDownload" && message.site === true) {
    return chrome.tabs.get(message.tabId).then(sendPage);
  }

  if (message.type === "videoDownload" && typeof message.url === "string") {
    return sendItem(message.tabId, message.url);
  }

  return null;
}

chrome.runtime.onMessage.addListener((message, sender, sendResponse) => {
  if (sender.id !== chrome.runtime.id || !message) {
    return false;
  }

  const work = videoMessage(message, sender);

  if (!work) {
    return false;
  }

  work.then(sendResponse, (error) => sendResponse({ ok: false, error: String(error && error.message) }));

  // The answer comes later.
  return true;
});
