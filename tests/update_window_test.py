"""Checks the update flow of the real app with a simulated new version (DOWNLOADER_FAKE_UPDATE=1).

In each language: the update window opens by itself with the release notes, Enter ("Update now")
opens the progress window, and at the end the app closes by itself to restart on the new version.
Runs on its own desktop (hidden_desktop): the windows never show on screen.

usage: python tests/update_window_test.py [path to Downloader.exe]
"""

import ctypes
import ctypes.wintypes as wt
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hidden_desktop  # noqa: E402

DEFAULT_APP = os.path.join(HERE, "..", "bin", "x64", "Release", "Downloader.exe")
OFFER_TITLES = {"en-US": "Update available", "pt-BR": "Atualização disponível", "es": "Actualización disponible"}
PROGRESS_TITLES = {"en-US": "Updating Downloader", "pt-BR": "Atualizando o Downloader", "es": "Actualizando Downloader"}
# The first check runs 2 s after start in fake mode; a fresh exe can take longer to open.
OFFER_SECONDS = 30
PROGRESS_SECONDS = 10
EXIT_SECONDS = 30
WM_KEYDOWN = 0x0100
WM_KEYUP = 0x0101
VK_RETURN = 0x0D

user32 = ctypes.windll.user32
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"

    if not passed:
        label = "FALHOU"

    print(f"[{label}] {name} {detail}".rstrip())


def window_titled(pid, title):
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def visit(hwnd, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        length = user32.GetWindowTextLengthW(hwnd)
        buffer = ctypes.create_unicode_buffer(length + 1)
        user32.GetWindowTextW(hwnd, buffer, length + 1)

        if owner.value == pid and user32.IsWindowVisible(hwnd) and buffer.value == title:
            found.append(hwnd)

        return True

    user32.EnumWindows(visit, 0)

    if found:
        return found[0]

    return None


def press_enter(hwnd):
    children = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def visit(child, _):
        name = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(child, name, 64)

        if name.value == "InputSiteWindowClass":
            children.append(child)

        return True

    user32.EnumChildWindows(hwnd, visit, 0)

    for child in children:
        user32.PostMessageW(child, WM_KEYDOWN, VK_RETURN, 0)
        user32.PostMessageW(child, WM_KEYUP, VK_RETURN, 0)


def wait_until(condition, seconds):
    deadline = time.monotonic() + seconds

    while time.monotonic() < deadline:
        value = condition()

        if value:
            return value

        time.sleep(0.1)

    return None


def run_in(app, language, data_dir):
    environment = dict(os.environ, DOWNLOADER_LANGUAGE=language, DOWNLOADER_DATA_DIR=data_dir,
                       DOWNLOADER_FAKE_UPDATE="1")
    process = hidden_desktop.launch([app], environment)

    try:
        offer = wait_until(lambda: window_titled(process.pid, OFFER_TITLES[language]), OFFER_SECONDS)
        check(f"{language}: a janela de atualização abre sozinha", offer is not None)

        if offer is None:
            return

        # The window opens focused on "Update now".
        time.sleep(0.5)
        press_enter(offer)
        progress = wait_until(lambda: window_titled(process.pid, PROGRESS_TITLES[language]), PROGRESS_SECONDS)
        check(f"{language}: Enter abre a janela de progresso", progress is not None)
        exited = wait_until(lambda: process.poll() is not None, EXIT_SECONDS)
        check(f"{language}: o app fecha sozinho para reiniciar", bool(exited), f"código {process.poll()}")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=10)


def main():
    app = DEFAULT_APP

    if len(sys.argv) > 1:
        app = sys.argv[1]

    app = os.path.abspath(app)
    hidden_desktop.enter()

    for language in OFFER_TITLES:
        with tempfile.TemporaryDirectory(prefix="dl-update-") as data_dir:
            run_in(app, language, data_dir)

    passed = sum(results)
    print(f"\n{passed}/{len(results)} verificações ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
