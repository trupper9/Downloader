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
function load({ config = DEFAULT_CONFIG, hostReply = { ok: true }, enabled = true } = {}) {
  const sent = [];
  const calls = { cancel: [], erase: [], download: [], suggest: [] };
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
    },
    i18n: { getMessage: (key) => key },
    storage: { local: { get: async () => ({ enabled }) } },
    cookies: { getAll: async ({ url }) => [{ name: "sessao", value: `de-${new URL(url).host}` }] },
    downloads: {
      onDeterminingFilename: event(),
      cancel: async (id) => calls.cancel.push(id),
      erase: async ({ id }) => calls.erase.push(id),
      download: ({ url }) => calls.download.push(url),
    },
    contextMenus: { create: () => {}, onClicked: event() },
  };
  const context = vm.createContext({ chrome, console: { warn: () => {} }, navigator: { userAgent: "UA-teste" }, URL, Date, Set });
  vm.runInContext(SOURCE, context);
  // A new download, as the browser announces it before naming the file: waits for the extension to decide
  // (suggest = the browser keeps it and goes on, including its own "Save as" when that is turned on).
  chrome.downloads.offer = (item) => context.decide(item, () => calls.suggest.push(item.id));

  return { context, chrome, sent, calls };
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
