// Testes da extensão: roda o background.js de verdade num contexto isolado, com um "chrome" falso.
// uso: node --test tests/extension_tests.mjs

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

// Monta a extensão com o host respondendo `hostReply` para pedidos "add".
function load({ config = DEFAULT_CONFIG, hostReply = { ok: true }, enabled = true } = {}) {
  const sent = [];
  const calls = { cancel: [], erase: [], download: [] };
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
      onCreated: event(),
      cancel: async (id) => calls.cancel.push(id),
      erase: async ({ id }) => calls.erase.push(id),
      download: ({ url }) => calls.download.push(url),
    },
    contextMenus: { create: () => {}, onClicked: event() },
  };
  const context = vm.createContext({ chrome, console: { warn: () => {} }, navigator: { userAgent: "UA-teste" }, URL, Date, Set });
  vm.runInContext(SOURCE, context);

  return { context, chrome, sent, calls };
}

function download(url, filename = "", mime = "") {
  return { id: 7, url, finalUrl: url, filename, mime, state: "in_progress", referrer: "https://site.com/pagina" };
}

function addRequests(sent) {
  return sent.filter((message) => message.action === "add");
}

test("só links web são capturáveis", () => {
  const { context } = load();

  assert.equal(context.isWebUrl("https://a.com/f.zip"), true);
  assert.equal(context.isWebUrl("http://a.com/f.zip"), true);
  assert.equal(context.isWebUrl("blob:https://a.com/123"), false);
  assert.equal(context.isWebUrl("data:text/plain,oi"), false);
  assert.equal(context.isWebUrl("file:///C:/x.zip"), false);
});

test("extensão do arquivo ignora query e caixa", () => {
  const { context } = load();

  assert.equal(context.extensionOf("Setup.EXE"), "exe");
  assert.equal(context.extensionOf("a.zip?x=1#y"), "zip");
  assert.equal(context.extensionOf("sem-ponto"), "");
  assert.equal(context.extensionOf("termina."), "");
});

test("curingas não viram expressões regulares perigosas", () => {
  const { context } = load();

  assert.equal(context.matchesAny("x.ignorado.com", ["*.ignorado.com"]), true);
  assert.equal(context.matchesAny("ignoradoXcom", ["ignorado.com"]), false);
  assert.equal(context.matchesAny("r05", ["r0*"]), true);
  assert.equal(context.matchesAny("a(b", ["a(b"]), true);
});

test("arquivo de tipo capturado vai para o app com cookies do próprio site", async () => {
  const { chrome, sent, calls } = load();
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "C:\\Users\\x\\Downloads\\f.zip"));
  const [request] = addRequests(sent);

  assert.deepEqual(calls.cancel, [7]);
  assert.equal(request.url, "https://site.com/f.zip");
  assert.equal(request.fileName, "f.zip");
  assert.equal(request.cookies, "sessao=de-site.com");
  assert.equal(request.referrer, "https://site.com/pagina");
  assert.equal(request.userAgent, "UA-teste");
});

test("tipo que não está na lista fica com o navegador", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.onCreated.fire(download("https://site.com/pagina.html", "pagina.html"));

  assert.deepEqual(calls.cancel, []);
});

test("site ignorado fica com o navegador", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.onCreated.fire(download("https://cdn.ignorado.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("captura desligada no popup não captura nada", async () => {
  const { chrome, calls } = load({ enabled: false });
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("sem app (config vazia) o navegador baixa normalmente", async () => {
  const { chrome, calls } = load({ config: null });
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("Alt deixa o navegador baixar; Alt+Shift força o app", async () => {
  const prevent = load();
  await prevent.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT }, { id: OUR_ID });
  await prevent.chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(prevent.calls.cancel, []);

  const force = load();
  await force.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT | KEY_SHIFT }, { id: OUR_ID });
  await force.chrome.downloads.onCreated.fire(download("https://site.com/pagina.html", "pagina.html"));
  assert.deepEqual(force.calls.cancel, [7]);
});

test("aviso de clique de fora ou inválido é ignorado", async () => {
  const outsider = load();
  await outsider.chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT }, { id: "outra-extensao" });
  await outsider.chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(outsider.calls.cancel, [7]);

  const invalid = load();
  await invalid.chrome.runtime.onMessage.fire({ type: "click", keys: "1; alert(1)" }, { id: OUR_ID });
  await invalid.chrome.runtime.onMessage.fire({ type: "click", keys: 999 }, { id: OUR_ID });
  await invalid.chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));
  assert.deepEqual(invalid.calls.cancel, [7]);
});

test("se o app falhar o download volta para o navegador uma vez só", async () => {
  const { chrome, calls } = load({ hostReply: { ok: false, error: "fechado" } });
  const item = download("https://site.com/f.zip", "f.zip");
  await chrome.downloads.onCreated.fire(item);

  assert.deepEqual(calls.download, ["https://site.com/f.zip"]);

  // O navegador recomeça o download: desta vez ele não é capturado de novo.
  await chrome.downloads.onCreated.fire(item);
  assert.deepEqual(calls.cancel, [7]);
});

test("binário sem extensão é reconhecido pelo tipo MIME", async () => {
  const { chrome, calls } = load();
  await chrome.downloads.onCreated.fire(download("https://site.com/baixar", "", "application/octet-stream"));

  assert.deepEqual(calls.cancel, [7]);
});

test("\"Salvar como\" do menu do botão direito fica com o navegador", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.downloads.onCreated.fire(download("https://site.com/imagem", "", "application/octet-stream"));
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, []);
});

test("menu aberto e depois um clique comum volta a capturar", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: false }, { id: OUR_ID });
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});

test("com a opção ligada o \"Salvar como\" do menu também é capturado", async () => {
  const { chrome, calls } = load({ config: { ...DEFAULT_CONFIG, captureMenu: true } });
  await chrome.runtime.onMessage.fire({ type: "click", keys: 0, menu: true }, { id: OUR_ID });
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});

test("Alt+Shift no menu ainda força o app", async () => {
  const { chrome, calls } = load();
  await chrome.runtime.onMessage.fire({ type: "click", keys: KEY_ALT | KEY_SHIFT, menu: true }, { id: OUR_ID });
  await chrome.downloads.onCreated.fire(download("https://site.com/f.zip", "f.zip"));

  assert.deepEqual(calls.cancel, [7]);
});
