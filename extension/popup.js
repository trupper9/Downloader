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
}

// Mostra o erro exato do navegador: "host not found", "host has exited", "access forbidden"...
function hostError(response) {
  if (chrome.runtime.lastError) {
    return chrome.runtime.lastError.message;
  }
  if (!response) {
    return "o host não respondeu";
  }
  return response.error || "";
}

function checkHost() {
  chrome.runtime.sendNativeMessage(HOST, { action: "ping" }, (response) => {
    const error = hostError(response);
    if (error || !response.ok) {
      showStatus(false, `Sem conexão com o Downloader: ${error}`);
      return;
    }
    showStatus(true, "Conectado ao Downloader.");
  });
}

checkbox.addEventListener("change", () => chrome.storage.local.set({ enabled: checkbox.checked }));
loadToggle();
checkHost();
