"""Opens the real Downloader.exe and checks that it stays open, with the main window.

On start, the app builds the main window and preloads every other screen (capture, options,
duplicate, finished), so a broken XAML, a text that breaks the XAML or a DLL that does not
load crashes the process in the first seconds. Runs in each language, on its own
desktop (hidden_desktop): the windows never show on screen.

usage: python tests/app_smoke_test.py [path to Downloader.exe]
"""

import ctypes
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hidden_desktop  # noqa: E402

DEFAULT_APP = os.path.join(HERE, "..", "bin", "x64", "Release", "Downloader.exe")
LANGUAGES = ["en-US", "pt-BR", "es"]
ALIVE_SECONDS = 8
# Right after a build, the antivirus may delay the first start of the new exe.
WINDOW_SECONDS = 30
WINDOW_TITLE = "Downloader"

user32 = ctypes.windll.user32
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"
    if not passed:
        label = "FAILED"
    print(f"[{label}] {name} {detail}".rstrip())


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
    process = hidden_desktop.launch([app], environment)
    deadline = time.monotonic() + ALIVE_SECONDS
    while time.monotonic() < deadline and process.poll() is None:
        time.sleep(0.25)
    titles = []
    deadline = time.monotonic() + WINDOW_SECONDS - ALIVE_SECONDS
    while process.poll() is None:
        titles = visible_window_of(process.pid)
        if WINDOW_TITLE in titles or time.monotonic() >= deadline:
            break
        time.sleep(0.25)
    exit_code = process.poll()
    if exit_code is None:
        process.kill()
        process.wait(timeout=10)
    detail = ""
    if exit_code is not None:
        detail = f"closed by itself with code 0x{exit_code & 0xFFFFFFFF:08X}"
    check(f"{language}: the app opens and stays open", exit_code is None, detail)
    check(f"{language}: the main window shows", WINDOW_TITLE in titles, str(titles))


def main():
    app = DEFAULT_APP
    if len(sys.argv) > 1:
        app = sys.argv[1]
    app = os.path.abspath(app)
    hidden_desktop.enter()
    # Own data folder: the test does not touch the list or options of whoever runs it, and the test
    # app uses its own channel (it does not talk to a Downloader that is already open).
    with tempfile.TemporaryDirectory(prefix="dl-smoke-") as data_dir:
        for language in LANGUAGES:
            run_in(app, language, data_dir)
    passed = sum(results)
    print(f"\n{passed}/{len(results)} checks ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
