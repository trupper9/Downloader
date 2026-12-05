// Registra quais teclas estavam seguradas no clique, para o background decidir se captura
// (ex.: Alt = deixar o navegador baixar; Alt+Shift = forçar o Downloader) e se o menu do botão
// direito foi aberto, porque o "Salvar como" de lá fica com o navegador.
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
