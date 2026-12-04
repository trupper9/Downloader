"""Abre o Downloader.exe de verdade e confere que ele fica aberto, com a janela principal.

Ao abrir, o app monta a janela principal e pré-carrega todas as outras telas (captura, opções,
duplicado, concluído), então um XAML quebrado, um texto que estraga o XAML ou uma DLL que não
carrega derrubam o processo nos primeiros segundos. Roda em cada idioma.

uso: python tests/app_smoke_test.py [caminho do Downloader.exe]
"""

import ctypes
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_APP = os.path.join(HERE, "..", "bin", "x64", "Release", "Downloader.exe")
LANGUAGES = ["en-US", "pt-BR", "es"]
ALIVE_SECONDS = 8
WINDOW_TITLE = "Downloader"

user32 = ctypes.windll.user32
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"
    if not passed:
        label = "FALHOU"
    print(f"[{label}] {name} {detail}".rstrip())


def app_already_running():
    listing = subprocess.run(["tasklist", "/FI", "IMAGENAME eq Downloader.exe", "/NH"], capture_output=True, text=True)
    return "Downloader.exe" in listing.stdout


def visible_window_of(process_id):
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    def visit(window, _):
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == process_id and user32.IsWindowVisible(window):
            length = user32.GetWindowTextLengthW(window)
            buffer = ctypes.create_unicode_buffer(length + 1)
            user32.GetWindowTextW(window, buffer, length + 1)
            found.append(buffer.value)
        return True

    user32.EnumWindows(visit, 0)
    return found


def run_in(app, language, data_dir):
    environment = dict(os.environ, DOWNLOADER_LANGUAGE=language, DOWNLOADER_DATA_DIR=data_dir)
    process = subprocess.Popen([app], env=environment)
    deadline = time.monotonic() + ALIVE_SECONDS
    while time.monotonic() < deadline and process.poll() is None:
        time.sleep(0.25)
    exit_code = process.poll()
    titles = []
    if exit_code is None:
        titles = visible_window_of(process.pid)
        process.kill()
        process.wait(timeout=10)
    detail = ""
    if exit_code is not None:
        detail = f"fechou sozinho com código 0x{exit_code & 0xFFFFFFFF:08X}"
    check(f"{language}: o app abre e continua aberto", exit_code is None, detail)
    check(f"{language}: a janela principal aparece", WINDOW_TITLE in titles, str(titles))


def main():
    app = DEFAULT_APP
    if len(sys.argv) > 1:
        app = sys.argv[1]
    app = os.path.abspath(app)
    if app_already_running():
        print("Downloader já está aberto nesta máquina: feche-o para rodar este teste.")
        sys.exit(1)
    # Pasta de dados própria: o teste não mexe na lista nem nas opções de quem roda.
    with tempfile.TemporaryDirectory(prefix="dl-smoke-") as data_dir:
        for language in LANGUAGES:
            run_in(app, language, data_dir)
    passed = sum(results)
    print(f"\n{passed}/{len(results)} verificações ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
