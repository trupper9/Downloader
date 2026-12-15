// Extension tests: runs the real background.js in an isolated context, with a fake "chrome".
// usage: node --test tests/extension_tests.mjs

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const HERE = dirname(fileURLToPath(import.meta.url));
const SOURCE = readFileSync(join(HERE, "..", "extension", "background.js"), "utf8");
const OUR_ID = "mfeciionjbclfpmmcmofhgpgapegicoc";
const KEY_ALT = 1;
const KEY_SHIFT = 4;

const DEFAULT_CONFIG = {
  ok: true,
  captureTypes: ["zip", "exe", "r0*"],
  ignoredSites: ["*.ignorado.com"],
  preventKeys: KEY_ALT,
  forceKeys: KEY_ALT | KEY_SHIFT,
};

function event() {
  const listeners = [];

  return {
    addListener: (listener) => listeners.push(listener),
    fire: (...args) => Promise.all(listeners.map((listener) => listener(...args))),
  };
}

// Builds the extension with the host answering `hostReply` to "add" requests.
// `tabs` are the open tabs (id -> { url, title }), `playlists` what fetch() answers (url -> text).
function load({ config = DEFAULT_CONFIG, hostReply = { ok: true }, enabled = true, tabs = {}, playlists = {} } = {}) {
  const sent = [];
  const calls = { cancel: [], erase: [], download: [], suggest: [], badge: [], fetch: [] };
  const local = { enabled };
  const session = {};
  const chrome = {
    runtime: {
      id: OUR_ID,
      lastError: undefined,
      onMessage: event(),
      onInstalled: event(),
      sendNativeMessage: (host, message, reply) => {
        sent.push(message);

        if (message.action === "config") {
          reply(config);
          return;
        }

        reply(hostReply);
      },
      getMessage: (key) => key,
      getURL: (path) => `chrome-extension://${OUR_ID}/${path}`,
    },
    i18n: { getMessage: (key) => key },
    storage: {
      local: { get: async () => ({ ...local }) },
      session: {
        get: async (key) => {
          if (key === null) {
            return structuredClone(session);
          }

          return structuredClone(key in session ? { [key]: session[key] } : {});
        },
        set: async (values) => Object.assign(session, structuredClone(values)),
        remove: async (key) => delete session[key],
      },
      onChanged: event(),
    },
    cookies: { getAll: async ({ url }) => [{ name: "sessao", value: `de-${new URL(url).host}` }] },
    downloads: {
      onDeterminingFilename: event(),
      cancel: async (id) => calls.cancel.push(id),
      erase: async ({ id }) => calls.erase.push(id),
      download: ({ url }) => calls.download.push(url),
    },
    contextMenus: { create: () => {}, onClicked: event() },
    webRequest: { onResponseStarted: event() },
    tabs: {
      get: async (id) => {
        if (!tabs[id]) {
          throw new Error("no tab");
        }

        return { id, ...tabs[id] };
      },
      onUpdated: event(),
      onRemoved: event(),
    },
    action: { setBadgeText: async ({ tabId, text }) => calls.badge.push({ tabId, text }) },
  };
  const fetch = async (url) => {
    calls.fetch.push(url);

    if (!(url in playlists)) {
      return new Response("", { status: 404 });
    }

    return new Response(playlists[url]);
  };
  const context = vm.createContext({
    chrome,
    console: { warn: () => {} },
    navigator: { userAgent: "UA-teste" },
    URL,
    Date,
    Set,
    Map,
    fetch,
    AbortController,
    TextDecoder,
    setTimeout,
    clearTimeout,
  });
  vm.runInContext(SOURCE, context);
  // A new download, as the browser announces it before naming the file: waits for the extension to decide
  // (suggest = the browser keeps it and goes on, including its own "Save as" when that is turned on).
  chrome.downloads.offer = (item) => context.decide(item, () => calls.suggest.push(item.id));
  // Turns capture on or off as the popup does.
  chrome.storage.toggle = (value) => {
    local.enabled = value;
    return chrome.storage.onChanged.fire({ enabled: { newValue: value } }, "local");
  };

  return { context, chrome, sent, calls, session };
}

function download(url, filename = "", mime = "") {
  return { id: 7, url, finalUrl: url, filename, mime, state: "in_progress", referrer: "https://site.com/pagina" };
}

function addRequests(sent) {
  return sent.filter((message) => message.action === "add");
}

test("only web links can be captured", () => {
  const { context } = load();

  assert.equal(context.isWebUrl("https://a.com/f.zip"), true);
  assert.equal(context.isWebUrl("http://a.com/f.zip"), true);
  assert.equal(context.isWebUrl("blob:https://a.com/123"), false);
  assert.equal(context.isWebUrl("data:text/plain,oi"), false);
  assert.equal(context.isWebUrl("file:///C:/x.zip"), false);
});

test("the file extension ignores query and case", () => {
  const { context } = load();

  assert.equal(context.extensionOf("Setup.EXE"), "exe");
  assert.equal(context.extensionOf("a.zip?x=1#y"), "zip");
  assert.equal(context.extensionOf("sem-ponto"), "");
  assert.equal(context.extensionOf("termina."), "");
});

test("wildcards do not become dangerous regular expressions", () => {
  const { context } = load();

  assert.equal(context.matchesAny("x.ignorado.com", ["*.ignorado.com"]), true);
  assert.equal(context.matchesAny("ignoradoXcom", ["ignorado.com"]), false);
  assert.equal(context.matchesAny("r05", ["r0*"]), true);
  assert.equal(context.matchesAny("a(b", ["a(b"]), true);
});

test("a file of a captured type goes to the app with the site's own cookies", async () => {
  const { chrome, sent, calls } = load();
  await chrome.downloads.offer(download("https://site.com/f.zip", "C:\\Users\\x\\Downloads\\f.zip"));
  const [request] = addRequests(sent);

  assert.deepEqual(calls.cancel, [7]);
  assert.equal(request.url, "https://site.com/f.zip");
  assert.equal(request.fileName, "f.zip");
  assert.equal(request.cookies, "sessao=de-site.com");
  assert.equal(request.referrer, "https://site.com/pagina");
  assert.equal(request.userAgent, "UA-teste");
});

test("a type not in the list stays with the browser", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer(download("https://site.com/pagina.html", "pagina.html"));

  assert.deepEqual(calls.cancel, []);
});

test("an ignored site stays with the browser", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer(download("https://cdn.ignorado.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("a link on the browser list stays with the browser, by the clicked link or the final one", async () => {
  const redirected = { ...download("https://site.com/get", "f.zip"), finalUrl: "https://cdn.site.com/f.zip?sig=1" };
  const byLink = load({ config: { ...DEFAULT_CONFIG, browserLinks: ["https://site.com/get"] } });
  await byLink.chrome.downloads.offer(redirected);
  const byFinal = load({ config: { ...DEFAULT_CONFIG, browserLinks: ["https://cdn.site.com/f.zip?sig=1"] } });
  await byFinal.chrome.downloads.offer(redirected);

  assert.deepEqual(byLink.calls.cancel, []);
  assert.deepEqual(byLink.calls.suggest, [7]);
  assert.deepEqual(byFinal.calls.cancel, []);
});

test("the request carries the clicked link, before redirects", async () => {
  const { chrome, sent } = load();
  await chrome.downloads.offer({ ...download("https://site.com/get", "f.zip"), finalUrl: "https://cdn.site.com/f.zip" });
  const [request] = addRequests(sent);

  assert.equal(request.url, "https://cdn.site.com/f.zip");
  assert.equal(request.link, "https://site.com/get");
});

test("the options are asked again on every download, so a new browser link counts at once", async () => {
  const { chrome, sent } = load();
  await chrome.downloads.offer(download("https://site.com/a.zip", "a.zip"));
  await chrome.downloads.offer(download("https://site.com/b.zip", "b.zip"));

  assert.equal(sent.filter((message) => message.action === "config").length, 2);
});

test("capture turned off in the popup captures nothing", async () => {
  const { chrome, calls } = load({ enabled: false });
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("without the app (empty config) the browser downloads normally", async () => {
  const { chrome, calls } = load({ config: null });
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("Alt lets the browser download; Alt+Shift forces the app", async () => {
  const prevent = load();
  await prevent.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT }, { id: OUR_ID });
  await prevent.chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(prevent.calls.cancel, []);

  const force = load();
  await force.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT | KEY_SHIFT }, { id: OUR_ID });
  await force.chrome.downloads.offer(download("https://site.com/pagina.html", "pagina.html"));
  assert.deepEqual(force.calls.cancel, [7]);
});

test("a click notice from outside or invalid is ignored", async () => {
  const outsider = load();
  await outsider.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT }, { id: "outra-extensao" });
  await outsider.chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(outsider.calls.cancel, [7]);

  const invalid = load();
  await invalid.chrome.runtime.onMessage.fire({ type: "click", keys: "1; alert(1)" }, { id: OUR_ID });
  await invalid.chrome.runtime.onMessage.fire({ type: "click", keys: 999 }, { id: OUR_ID });
  await invalid.chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(invalid.calls.cancel, [7]);
});

test("if the app fails, the download goes back to the browser only once", async () => {
  const { chrome, calls } = load({ hostReply: { ok: false, error: "fechado" } });
  const item = download("https://site.com/f.zip", "f.zip");
  await chrome.downloads.offer(item);

  assert.deepEqual(calls.download, ["https://site.com/f.zip"]);

  // The browser starts the download again: this time it is not captured again.
  await chrome.downloads.offer(item);
  assert.deepEqual(calls.cancel, [7]);
});

test("a binary without extension is recognized by its MIME type", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer(download("https://site.com/baixar", "", "application/octet-stream"));

  assert.deepEqual(calls.cancel, [7]);
});

test("\"Save as\" from the right-click menu stays with the browser", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.downloads.offer(download("https://site.com/imagem", "", "application/octet-stream"));
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("menu opened and then a normal click captures again", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: false }, { id: OUR_ID });
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});

test("with the option on, \"Save as\" from the menu is captured too", async () => {
  const { chrome, calls } = load({ config: { ...DEFAULT_CONFIG, captureMenu: true } });
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});

test("Alt+Shift on the menu still forces the app", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT | KEY_SHIFT, menu: true }, { id: OUR_ID });
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});

test("the decision comes before the browser names the file, so its own \"Save as\" never opens", async () => {
  const { chrome, calls } = load();
  const answers = await chrome.downloads.onDeterminingFilename.fire(download("https://site.com/f.zip", "f.zip"), () => {
    calls.suggest.push("early");
  });

  // true: the browser waits for the answer instead of going on to its "Save as".
  assert.deepEqual(answers, [true]);
});

test("a captured download is cancelled without letting the browser go on", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
  assert.deepEqual(calls.suggest, []);
});

test("a download that stays with the browser gets its answer exactly once", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer(download("https://site.com/pagina.html", "pagina.html"));

  assert.deepEqual(calls.cancel, []);
  assert.deepEqual(calls.suggest, [7]);
});

test("even a broken link gets an answer, so the browser never waits forever", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.offer({ ...download("https://site.com/f.zip", "f.zip"), finalUrl: "https://[quebrado" });

  assert.deepEqual(calls.suggest, [7]);
});

// ---------------------------------------------------------------------------------------------------
// Video detection

const TAB = 3;
const PAGE = "https://videos.com/watch-page";
const POPUP = { id: OUR_ID, url: `chrome-extension://${OUR_ID}/popup.html` };
const BIG = 5 * 1024 * 1024;

function loadVideos(options = {}) {
  return load({ tabs: { [TAB]: { url: PAGE, title: "My video" } }, ...options });
}

// A response the browser saw in the tab.
function media(url, { type = "", size = 0, status = 200, total = 0, tabId = TAB, initiator = "https://videos.com" } = {}) {
  const responseHeaders = [];

  if (type) {
    responseHeaders.push({ name: "Content-Type", value: type });
  }

  if (size) {
    responseHeaders.push({ name: "Content-Length", value: String(size) });
  }

  if (total) {
    responseHeaders.push({ name: "Content-Range", value: `bytes 0-1023/${total}` });
  }

  return { url, tabId, statusCode: status, responseHeaders, initiator, type: "media" };
}

function see(chrome, ...responses) {
  return responses.reduce((previous, details) => previous.then(() => chrome.webRequest.onResponseStarted.fire(details)), Promise.resolve());
}

// Sends a message as the popup or a content script would and waits for the answer.
function ask(chrome, message, sender = POPUP) {
  return new Promise((resolve) => {
    // A copy: arrays made inside the vm have another prototype for deepEqual.
    const answer = (value) => resolve(JSON.parse(JSON.stringify(value)));
    chrome.runtime.onMessage.fire(message, sender, answer).then((answers) => {
      if (!answers.includes(true)) {
        resolve(undefined);
      }
    });
  });
}

async function listed(chrome) {
  const answer = await ask(chrome, { type: "videoList", tabId: TAB });

  return answer.items;
}

function lastBadge(calls, tabId = TAB) {
  const ofTab = calls.badge.filter((call) => call.tabId === tabId);

  return ofTab.length && ofTab[ofTab.length - 1].text;
}

test("responses are classified as HLS, DASH, file or nothing", () => {
  const { context } = load();

  assert.equal(context.classifyMedia("https://a.com/live/index.m3u8?t=1", ""), "hls");
  assert.equal(context.classifyMedia("https://a.com/play", "application/vnd.apple.mpegurl"), "hls");
  assert.equal(context.classifyMedia("https://a.com/play", "audio/x-mpegURL; charset=utf-8"), "hls");
  assert.equal(context.classifyMedia("https://a.com/manifest.mpd", ""), "dash");
  assert.equal(context.classifyMedia("https://a.com/play", "application/dash+xml"), "dash");
  assert.equal(context.classifyMedia("https://a.com/get?id=1", "video/mp4"), "file");
  assert.equal(context.classifyMedia("https://a.com/song.mp3", "application/octet-stream"), "file");
  assert.equal(context.classifyMedia("https://a.com/seg-1.ts", "video/mp2t"), "");
  assert.equal(context.classifyMedia("https://a.com/chunk", "video/mp2t"), "");
  assert.equal(context.classifyMedia("https://a.com/seg-1.m4s", "video/mp4"), "");
  assert.equal(context.classifyMedia("https://a.com/audio-1.aac", "audio/aac"), "");
  assert.equal(context.classifyMedia("https://a.com/chunk", "video/iso.segment"), "");
  assert.equal(context.classifyMedia("https://a.com/erro.mp4", "text/html"), "");
  assert.equal(context.classifyMedia("https://a.com/api", "application/json"), "");
});

test("small files, fragments, other tabs and non-web addresses are not listed", async () => {
  const { chrome } = loadVideos();
  await see(
    chrome,
    media("https://cdn.com/small.mp4", { type: "video/mp4", size: 100 * 1024 }),
    media("https://cdn.com/part.mp4", { type: "video/mp4", status: 206, total: 200 * 1024 }),
    media("https://cdn.com/seg-1.ts", { type: "video/mp2t", size: BIG }),
    media("https://cdn.com/other.mp4", { type: "video/mp4", size: BIG, tabId: -1 }),
    media("blob:https://videos.com/123", { type: "video/mp4", size: BIG }),
    media("https://cdn.com/ours.m3u8", { initiator: `chrome-extension://${OUR_ID}` }),
    media("https://cdn.com/error.mp4", { type: "video/mp4", size: BIG, status: 404 }),
  );

  assert.deepEqual(await listed(chrome), []);
});

test("a file asked in ranges is listed once, with its total size", async () => {
  const { chrome } = loadVideos();
  await see(
    chrome,
    media("https://cdn.com/movie.mp4", { type: "video/mp4", status: 206, total: BIG }),
    media("https://cdn.com/movie.mp4", { type: "video/mp4", status: 206, total: BIG }),
    media("https://r1.googlevideo.com/videoplayback?id=9&range=0-1000&rn=1", { type: "video/webm", size: BIG }),
    media("https://r1.googlevideo.com/videoplayback?id=9&range=1001-2000&rn=2", { type: "video/webm", size: BIG }),
  );
  const items = await listed(chrome);

  assert.deepEqual(items.map((item) => item.url).sort(), ["https://cdn.com/movie.mp4", "https://r1.googlevideo.com/videoplayback?id=9"]);
  assert.equal(items.find((item) => item.url === "https://cdn.com/movie.mp4").size, BIG);
});

test("an HLS master hides its own playlists and shows the best resolution", async () => {
  const master = "https://cdn.com/hls/master.m3u8";
  const playlist = [
    "#EXTM3U",
    "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",URI=\"audio/en.m3u8\"",
    "#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360",
    "360/index.m3u8",
    "#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080,AUDIO=\"a\"",
    "https://cdn2.com/1080/index.m3u8",
  ].join("\n");
  const { chrome, calls } = loadVideos({ playlists: { [master]: playlist } });
  await see(
    chrome,
    media(master, { type: "application/vnd.apple.mpegurl" }),
    media("https://cdn.com/hls/360/index.m3u8", { type: "application/vnd.apple.mpegurl" }),
    media("https://cdn2.com/1080/index.m3u8"),
    media("https://cdn.com/hls/audio/en.m3u8"),
    media(master, { type: "application/vnd.apple.mpegurl" }),
  );
  const items = await listed(chrome);

  assert.deepEqual(calls.fetch, [master]);
  assert.equal(items.length, 1);
  assert.equal(items[0].url, master);
  assert.equal(items[0].quality, "1080p");
  assert.equal(lastBadge(calls), "1");
});

test("a media playlist on its own stays listed", async () => {
  const single = "https://cdn.com/only.m3u8";
  const { chrome } = loadVideos({ playlists: { [single]: "#EXTM3U\n#EXTINF:4,\nseg-1.ts\n#EXT-X-ENDLIST" } });
  await see(chrome, media(single));

  assert.deepEqual((await listed(chrome)).map((item) => item.url), [single]);
});

test("the badge counts the videos of each tab", async () => {
  const { chrome, calls } = loadVideos();
  await see(chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }), media("https://cdn.com/b.webm", { size: BIG }));

  assert.equal(lastBadge(calls), "2");
});

test("a new page in the tab clears its list; a #hash change does not", async () => {
  const { chrome, calls } = loadVideos();
  await see(chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }));
  await chrome.tabs.onUpdated.fire(TAB, { url: `${PAGE}#t=10` });
  assert.equal((await listed(chrome)).length, 1);

  await chrome.tabs.onUpdated.fire(TAB, { url: "https://videos.com/another" });
  assert.deepEqual(await listed(chrome), []);
  assert.equal(lastBadge(calls), "");
});

test("a closed tab forgets its list", async () => {
  const { chrome, session } = loadVideos();
  await see(chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }));
  assert.ok(session[`media:${TAB}`]);

  await chrome.tabs.onRemoved.fire(TAB);
  assert.equal(session[`media:${TAB}`], undefined);
});

test("the list survives the service worker restarting (storage.session)", async () => {
  const first = loadVideos();
  await see(first.chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }));
  const second = loadVideos();
  Object.assign(second.session, first.session);

  assert.deepEqual((await listed(second.chrome)).map((item) => item.url), ["https://cdn.com/a.mp4"]);
});

test("site pages are recognized by their address", () => {
  const { context } = load();
  const sites = [
    "https://www.youtube.com/watch?v=abc",
    "https://m.youtube.com/watch?v=abc",
    "https://music.youtube.com/watch?v=abc",
    "https://www.youtube.com/shorts/abc",
    "https://youtu.be/abc",
    "https://vimeo.com/123456",
    "https://www.dailymotion.com/video/x8abc",
    "https://www.twitch.tv/videos/123",
    "https://x.com/someone/status/1",
    "https://twitter.com/someone/status/1",
    "https://www.instagram.com/reel/abc/",
    "https://www.instagram.com/p/abc/",
    "https://www.tiktok.com/@someone/video/1",
    "https://www.facebook.com/someone/videos/1",
    "https://www.facebook.com/watch?v=1",
    "https://www.reddit.com/r/videos/comments/abc/title/",
  ];
  const others = [
    "https://www.youtube.com/",
    "https://www.youtube.com/watchlater",
    "https://notyoutube.com/watch?v=abc",
    "https://vimeo.com/channels",
    "https://x.com/someone",
    "https://site.com/youtube.com/watch",
    "chrome://extensions",
  ];

  sites.forEach((url) => assert.equal(context.isSitePage(url), true, url));
  others.forEach((url) => assert.equal(context.isSitePage(url), false, url));
});

test("on site pages the sniffed pieces are hidden and the page itself is offered", async () => {
  const { chrome, calls } = load({ tabs: { [TAB]: { url: "https://www.youtube.com/watch?v=abc", title: "Clip" } } });
  await see(chrome, media("https://r1.googlevideo.com/videoplayback?id=9&range=0-1", { type: "video/mp4", size: BIG }));
  const answer = await ask(chrome, { type: "videoList", tabId: TAB });

  assert.equal(answer.site, true);
  assert.deepEqual(answer.items, []);
  assert.equal(lastBadge(calls), "");
});

test("the video button sends the best item: HLS master or DASH, then the largest file", async () => {
  const sender = { id: OUR_ID, tab: { id: TAB }, url: "https://player.com/embed" };
  const { chrome, sent } = loadVideos();
  await see(chrome, media("https://cdn.com/small.mp4", { type: "video/mp4", size: BIG }), media("https://cdn.com/large.mp4", { type: "video/mp4", size: 3 * BIG }));
  await ask(chrome, { type: "videoButton" }, sender);
  await see(chrome, media("https://cdn.com/manifest.mpd"), media("https://cdn.com/newest.mp4", { type: "video/mp4", size: BIG }));
  await ask(chrome, { type: "videoButton" }, sender);
  const [first, second] = addRequests(sent);

  assert.equal(first.url, "https://cdn.com/large.mp4");
  assert.equal(first.media, "file");
  assert.equal(second.url, "https://cdn.com/manifest.mpd");
  assert.equal(second.media, "dash");
});

test("the video button with nothing found, or on a site page, sends the page address", async () => {
  const sender = { id: OUR_ID, tab: { id: TAB } };
  const plain = loadVideos();
  await ask(plain.chrome, { type: "videoButton" }, sender);
  const site = load({ tabs: { [TAB]: { url: "https://vimeo.com/123", title: "Clip" } } });
  await see(site.chrome, media("https://cdn.vimeo.com/x.mp4", { type: "video/mp4", size: BIG }));
  await ask(site.chrome, { type: "videoButton" }, sender);

  assert.equal(addRequests(plain.sent)[0].url, PAGE);
  assert.equal(addRequests(plain.sent)[0].media, "site");
  assert.equal(addRequests(site.sent)[0].url, "https://vimeo.com/123");
  assert.equal(addRequests(site.sent)[0].media, "site");
});

test("a video request carries media, title, page and the media host's own cookies", async () => {
  const { chrome, sent } = loadVideos();
  await see(chrome, media("https://cdn.com/hls/master.m3u8"));
  const answer = await ask(chrome, { type: "videoDownload", tabId: TAB, url: "https://cdn.com/hls/master.m3u8" });
  const [request] = addRequests(sent);

  assert.equal(answer.ok, true);
  assert.equal(request.action, "add");
  assert.equal(request.url, "https://cdn.com/hls/master.m3u8");
  assert.equal(request.media, "hls");
  assert.equal(request.title, "My video");
  assert.equal(request.pageUrl, PAGE);
  assert.equal(request.referrer, PAGE);
  assert.equal(request.fileName, "");
  assert.equal(request.cookies, "sessao=de-cdn.com");
  assert.equal(request.userAgent, "UA-teste");
});

test("\"Try with the page address\" sends the page as a site download", async () => {
  const { chrome, sent } = loadVideos();
  await ask(chrome, { type: "videoDownload", tabId: TAB, site: true });
  const [request] = addRequests(sent);

  assert.equal(request.url, PAGE);
  assert.equal(request.media, "site");
  assert.equal(request.cookies, "sessao=de-videos.com");
});

test("the popup can only send addresses that are on the tab's list", async () => {
  const { chrome, sent } = loadVideos();
  const answer = await ask(chrome, { type: "videoDownload", tabId: TAB, url: "https://evil.com/x.mp4" });

  assert.equal(answer.ok, false);
  assert.deepEqual(addRequests(sent), []);
});

test("video messages from outside, or popup messages from a page, are ignored", async () => {
  const { chrome, sent } = loadVideos();

  assert.equal(await ask(chrome, { type: "videoButton" }, { id: "outra-extensao", tab: { id: TAB } }), undefined);
  assert.equal(await ask(chrome, { type: "videoDownload", tabId: TAB, site: true }, { id: OUR_ID, tab: { id: TAB }, url: PAGE }), undefined);
  assert.equal(await ask(chrome, { type: "videoList", tabId: "3" }), undefined);
  assert.deepEqual(addRequests(sent), []);
});

test("with capture off nothing is detected, the badge is empty and the button sends nothing", async () => {
  const { chrome, sent, calls } = loadVideos({ enabled: false });
  await see(chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }));
  const answer = await ask(chrome, { type: "videoButton" }, { id: OUR_ID, tab: { id: TAB } });

  assert.deepEqual(await listed(chrome), []);
  assert.equal(answer.ok, false);
  assert.deepEqual(addRequests(sent), []);
  assert.deepEqual(calls.badge, []);
});

test("turning capture off clears the badge, and on again shows the count", async () => {
  const { chrome, calls } = loadVideos();
  await see(chrome, media("https://cdn.com/a.mp4", { type: "video/mp4", size: BIG }));
  await chrome.storage.toggle(false);
  assert.equal(lastBadge(calls), "");

  await chrome.storage.toggle(true);
  assert.equal(lastBadge(calls), "1");
});

// ---------------------------------------------------------------------------------------------------
// "Download video" button over the player (content.js), on a minimal fake page: one video, the mouse,
// animation frames and timers run by hand.

const CONTENT_SOURCE = readFileSync(join(HERE, "..", "extension", "content.js"), "utf8");
const VIDEO_RECT = { left: 100, top: 100, right: 740, bottom: 460, width: 640, height: 360 };

class FakeElement {
  constructor(tag) {
    this.tagName = tag.toUpperCase();
    this.listeners = {};
    this.children = [];
    this.parentNode = null;
    this.isConnected = true;
    this.offsetWidth = 120;
    this.offsetHeight = 28;
    this.disabled = false;
    this.textContent = "";
    this.style = { values: {}, setProperty(name, value) { this.values[name] = value; } };
  }

  addEventListener(type, listener) {
    (this.listeners[type] ||= []).push(listener);
  }

  fire(type) {
    for (const listener of this.listeners[type] || []) {
      listener({ type, preventDefault() {}, stopPropagation() {} });
    }
  }

  append(...nodes) {
    for (const node of nodes) {
      node.parentNode = this;
      this.children.push(node);
    }
  }

  attachShadow() {
    return new FakeElement("shadow-root");
  }

  setAttribute() {}

  getBoundingClientRect() {
    return VIDEO_RECT;
  }
}

function loadVideoButton() {
  const frames = [];
  const timers = new Map();
  let nextTimer = 1;
  const resizeCallbacks = [];
  const windowListeners = {};
  const video = new FakeElement("video");
  const root = new FakeElement("html");
  let button = null;
  const document = {
    documentElement: root,
    fullscreenElement: null,
    addEventListener() {},
    getElementsByTagName: (tag) => (tag === "video" ? [video] : []),
    createElementNS: (namespace, tag) => new FakeElement(tag),
    createElement(tag) {
      const element = new FakeElement(tag);

      if (tag === "button") {
        button = element;
      }

      return element;
    },
  };
  const context = vm.createContext({
    document,
    location: { protocol: "https:" },
    window: { innerHeight: 800, addEventListener: (type, listener) => (windowListeners[type] ||= []).push(listener) },
    chrome: {
      runtime: { sendMessage: async () => ({ ok: true }) },
      i18n: { getMessage: (key) => key },
      storage: { local: { get: async () => ({ enabled: true }) }, onChanged: { addListener() {} } },
    },
    getComputedStyle: () => ({ visibility: "visible", opacity: "1" }),
    requestAnimationFrame: (callback) => frames.push(callback),
    setTimeout: (callback) => {
      timers.set(nextTimer, callback);
      return nextTimer++;
    },
    clearTimeout: (id) => timers.delete(id),
    IntersectionObserver: class {
      constructor(callback) {
        this.callback = callback;
      }

      observe(target) {
        this.callback([{ target, isIntersecting: true }]);
      }
    },
    ResizeObserver: class {
      constructor(callback) {
        resizeCallbacks.push(callback);
      }

      observe() {}

      disconnect() {}
    },
    MutationObserver: class {
      observe() {}
    },
  });
  vm.runInContext(CONTENT_SOURCE, context);
  const runFrames = () => {
    for (const callback of frames.splice(0)) {
      callback();
    }
  };
  const runTimers = () => {
    const pending = [...timers.values()];
    timers.clear();

    for (const callback of pending) {
      callback();
    }
  };
  const page = {
    runTimers,
    moveMouse(x, y) {
      for (const listener of windowListeners.mousemove || []) {
        listener({ clientX: x, clientY: y });
      }

      runFrames();
    },
    // The browser tells the button the video was resized (it also does so as soon as it starts watching).
    resize() {
      for (const callback of resizeCallbacks) {
        callback();
      }

      runFrames();
    },
    position: (rect, viewportHeight) =>
      JSON.parse(vm.runInContext(`JSON.stringify(buttonPosition(${JSON.stringify(rect)}, { width: 120, height: 28 }, ${viewportHeight}))`, context)),
    fullscreen: (element) => {
      document.fullscreenElement = element;
    },
    shown: () => vm.runInContext("overlay.host?.style.values.display", context) === "block",
    button: () => button,
  };

  return page;
}

async function startedVideoButton() {
  const page = loadVideoButton();
  // The storage answer arrives after a tick; then the scan of the page finds the video.
  await new Promise((resolve) => setImmediate(resolve));
  page.runTimers();

  return page;
}

test("the video button shows again after the mouse goes over it and leaves", async () => {
  const page = await startedVideoButton();
  page.moveMouse(300, 300);
  page.resize();
  assert.equal(page.shown(), true);

  page.button().fire("mouseenter");
  page.button().fire("mouseleave");
  page.moveMouse(5, 5);
  page.runTimers();
  assert.equal(page.shown(), false);

  page.moveMouse(300, 300);
  assert.equal(page.shown(), true);
});

test("the video button shows again after a resize and the mouse leaving the page", async () => {
  const page = await startedVideoButton();
  page.moveMouse(300, 300);
  page.resize();
  page.resize();
  page.moveMouse(5, 5);
  page.runTimers();
  assert.equal(page.shown(), false);

  page.moveMouse(320, 200);
  assert.equal(page.shown(), true);
});

test("the video button stays hidden while the page is in fullscreen", async () => {
  const page = await startedVideoButton();
  page.moveMouse(300, 300);
  assert.equal(page.shown(), true);

  page.fullscreen({ tagName: "DIV" });
  page.moveMouse(310, 300);
  assert.equal(page.shown(), false);

  page.fullscreen(null);
  page.moveMouse(300, 300);
  assert.equal(page.shown(), true);
});

test("the video button sits outside the video: above, below when there is no room, inside as a last resort", async () => {
  const page = await startedVideoButton();

  assert.deepEqual(page.position(VIDEO_RECT, 800), { left: 620, top: 68 });
  assert.deepEqual(page.position({ ...VIDEO_RECT, top: 10, bottom: 370 }, 800), { left: 620, top: 374 });
  assert.deepEqual(page.position({ ...VIDEO_RECT, top: 0, bottom: 800 }, 800), { left: 612, top: 8 });
});
