"""The same browser download cancelled twice: the app offers to leave that link to the browser.

Opens the real Downloader.exe on its own desktop (hidden_desktop), with its own data folder, and
sends a browser download through the real host (DownloaderHost.exe), like the extension does.
Closing "New download" once asks nothing; closing it a second time opens "Download with the
browser?". "Not now" saves nothing and starts the count again. The "Download with the browser"
button is not clicked: it opens the link in the real browser of the machine.

usage: python tests/browser_offer_test.py [path to Downloader.exe] [path to DownloaderHost.exe]
"""

import ctypes
import ctypes.wintypes as wt
import json
import os
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hidden_desktop  # noqa: E402

BIN = os.path.join(HERE, "..", "bin", "x64", "Release")
DEFAULT_APP = os.path.join(BIN, "Downloader.exe")
DEFAULT_HOST = os.path.join(BIN, "DownloaderHost.exe")
OUR_ORIGIN = "chrome-extension://mfeciionjbclfpmmcmofhgpgapegicoc/"
LANGUAGE = "pt-BR"
CAPTURE_TITLE = "Novo download"
OFFER_TITLE = "Baixar pelo navegador?"
# Right after a build, the antivirus may delay the first start of the new exe.
START_SECONDS = 30
WINDOW_SECONDS = 10
# Long enough for a window that should not open to have opened.
QUIET_SECONDS = 2
LINK = "https://site.invalid/get?os=windows"
FINAL_URL = "https://cdn.site.invalid/files/Setup.exe?sig=abc"
WM_CLOSE = 0x0010

user32 = ctypes.windll.user32
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"

    if not passed:
        label = "FAILED"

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


def wait_until(condition, seconds):
    deadline = time.monotonic() + seconds

    while time.monotonic() < deadline:
        value = condition()

        if value:
            return value

        time.sleep(0.1)

    return None


def send_download(host, environment):
    """Sends a download the way the extension does: the final link plus the link that was clicked."""
    message = json.dumps({"action": "add", "url": FINAL_URL, "link": LINK, "fileName": "Setup.exe",
                          "referrer": "https://site.invalid/", "userAgent": "Mozilla/5.0"}).encode()
    reply = subprocess.run([host, OUR_ORIGIN], input=struct.pack("<I", len(message)) + message,
                           capture_output=True, timeout=30, env=environment)
    size = struct.unpack("<I", reply.stdout[:4])[0]

    return json.loads(reply.stdout[4:4 + size])


def cancel_capture(pid, host, environment, name):
    """Sends the download and closes "New download" without starting it."""
    reply = send_download(host, environment)
    capture = wait_until(lambda: window_titled(pid, CAPTURE_TITLE), WINDOW_SECONDS)
    check(f"{name}: the host delivers and \"New download\" opens", reply.get("ok") is True and capture is not None,
          str(reply))

    if capture is None:
        return

    user32.PostMessageW(capture, WM_CLOSE, 0, 0)
    closed = wait_until(lambda: window_titled(pid, CAPTURE_TITLE) is None, WINDOW_SECONDS)
    check(f"{name}: \"New download\" closes", bool(closed))


def saved_browser_links(data_dir):
    path = os.path.join(data_dir, "settings.txt")

    if not os.path.exists(path):
        return ""

    with open(path, encoding="utf-8") as settings:
        for line in settings:
            if line.startswith("browser-links="):
                return line.split("=", 1)[1].strip()

    return ""


def run(app, host, data_dir):
    environment = dict(os.environ, DOWNLOADER_LANGUAGE=LANGUAGE, DOWNLOADER_DATA_DIR=data_dir)
    process = hidden_desktop.launch([app], environment)

    try:
        started = wait_until(lambda: window_titled(process.pid, "Downloader"), START_SECONDS)
        check("the app opens", started is not None)

        if started is None:
            return

        cancel_capture(process.pid, host, environment, "first cancel")
        time.sleep(QUIET_SECONDS)
        check("one cancel asks nothing", window_titled(process.pid, OFFER_TITLE) is None)

        cancel_capture(process.pid, host, environment, "second cancel")
        offer = wait_until(lambda: window_titled(process.pid, OFFER_TITLE), WINDOW_SECONDS)
        check("the second cancel offers the browser", offer is not None)

        if offer is None:
            return

        # Closing the window is "Not now".
        user32.PostMessageW(offer, WM_CLOSE, 0, 0)
        closed = wait_until(lambda: window_titled(process.pid, OFFER_TITLE) is None, WINDOW_SECONDS)
        check("\"Not now\" closes the offer", bool(closed))
        check("\"Not now\" saves no link", saved_browser_links(data_dir) == "", saved_browser_links(data_dir))

        cancel_capture(process.pid, host, environment, "third cancel")
        time.sleep(QUIET_SECONDS)
        check("after \"Not now\" the count starts again", window_titled(process.pid, OFFER_TITLE) is None)

        cancel_capture(process.pid, host, environment, "fourth cancel")
        offer = wait_until(lambda: window_titled(process.pid, OFFER_TITLE), WINDOW_SECONDS)
        check("two more cancels offer the browser again", offer is not None)
        check("the app is still open", process.poll() is None)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=10)


def main():
    app = os.path.abspath(DEFAULT_APP)
    host = os.path.abspath(DEFAULT_HOST)

    if len(sys.argv) > 1:
        app = os.path.abspath(sys.argv[1])

    if len(sys.argv) > 2:
        host = os.path.abspath(sys.argv[2])

    hidden_desktop.enter()

    with tempfile.TemporaryDirectory(prefix="dl-browser-offer-") as data_dir:
        run(app, host, data_dir)

    passed = sum(results)
    print(f"\n{passed}/{len(results)} checks passed")

    if passed != len(results):
        sys.exit(1)


if __name__ == "__main__":
    main()
