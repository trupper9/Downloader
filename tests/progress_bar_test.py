"""Checks that the bars of the progress window fill smoothly and never blink.

Downloads a big file from a slow local server with the real app, grabs the progress window many times
in a row and counts the pixels of the accent color (the filled part of the bars) in each frame. While
the download runs that count may only grow: the bars used to be rebuilt on every update, and the frames
caught between the rebuild and the next layout showed them empty.

The app runs isolated (DOWNLOADER_DATA_DIR) on its own desktop (hidden_desktop): nothing shows on
screen and nothing touches the list, the options or the Downloads folder of whoever runs it.

usage: python tests/progress_bar_test.py [path to Downloader.exe]
"""

import collections
import ctypes
import ctypes.wintypes as wt
import os
import sys
import tempfile
import threading
import time
from http.server import ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hidden_desktop  # noqa: E402
import memory_test  # noqa: E402
import range_server  # noqa: E402

DEFAULT_APP = os.path.join(HERE, "..", "bin", "x64", "Release", "Downloader.exe")
FILE_NAME = "big.bin"
FILE_SIZE = 64 * 1024 * 1024
# Slow enough for the download to last the whole sampling with 8 connections.
BYTES_PER_CONNECTION = 400 * 1024
SETTLE_SECONDS = 4
FRAMES = 60
FRAME_GAP_SECONDS = 0.03
# A frame with less than this share of the previous one's filled pixels counts as a blink.
DROP_RATIO = 0.9
# Difference between the strongest and the weakest channel for a pixel to count as colored.
MIN_SATURATION = 60

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32
user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"

    if not passed:
        label = "FAILED"

    print(f"[{label}] {name} {detail}".rstrip())


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD),
                ("biClrImportant", wt.DWORD)]


def grab(hwnd):
    """The window drawn into memory, as BGRA bytes."""
    rect = wt.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    width = rect.right - rect.left
    height = rect.bottom - rect.top
    screen = user32.GetDC(0)
    memory = gdi32.CreateCompatibleDC(screen)
    bitmap = gdi32.CreateCompatibleBitmap(screen, width, height)
    gdi32.SelectObject(memory, bitmap)
    # PW_RENDERFULLCONTENT: needed for WinUI content.
    user32.PrintWindow(hwnd, memory, 2)
    header = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), width, -height, 1, 32, 0, 0, 0, 0, 0, 0)
    pixels = ctypes.create_string_buffer(width * height * 4)
    gdi32.GetDIBits(memory, bitmap, 0, height, pixels, ctypes.byref(header), 0)
    gdi32.DeleteObject(bitmap)
    gdi32.DeleteDC(memory)
    user32.ReleaseDC(0, screen)
    return pixels.raw


def fill_color(frame):
    """The most common strongly colored pixel: the solid accent fill of the bars, whatever the accent color
    of the machine is (blue here, something else on the CI runners). Gray, white and black are skipped."""
    colors = collections.Counter()

    for offset in range(0, len(frame), 4):
        channels = frame[offset:offset + 3]

        if max(channels) - min(channels) >= MIN_SATURATION:
            colors[frame[offset:offset + 4]] += 1

    if not colors:
        return None

    return colors.most_common(1)[0][0]


def start_server(root):
    # Any path serves the same big file, slowly.
    class Handler(range_server.Handler):
        def route(self):
            self.path = f"/plain/{FILE_NAME}"
            super().route()

    class Server(ThreadingHTTPServer):
        def handle_error(self, request, client_address):
            return

    server = Server(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    server.root = root
    server.per_conn_bytes = BYTES_PER_CONNECTION
    server.max_conns = 1000
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def progress_window(pid):
    for hwnd, title in memory_test.windows_of(pid):
        if "%" in title:
            return hwnd

    return None


def sample(hwnd):
    first = grab(hwnd)
    color = fill_color(first)
    detail = ""

    if color is not None:
        detail = f"color #{color[2]:02x}{color[1]:02x}{color[0]:02x}, {first.count(color)} pixels"

    check("the bars have a filled part", color is not None, detail)

    if color is None:
        return

    counts = [first.count(color)]

    for _ in range(FRAMES - 1):
        time.sleep(FRAME_GAP_SECONDS)
        counts.append(grab(hwnd).count(color))

    drops = sum(1 for before, after in zip(counts, counts[1:]) if after < before * DROP_RATIO)
    check("the bars never blink", drops == 0, f"{drops} drops in {FRAMES} frames")
    check("the bars keep filling", counts[-1] > counts[0], f"{counts[0]} -> {counts[-1]} pixels")


def run(path):
    # The slow server may still be sending the file on a connection the killed app left behind: the folder
    # is deleted as far as Windows allows, without failing the test.
    with tempfile.TemporaryDirectory(prefix="dl-bars-", ignore_cleanup_errors=True) as data:
        root = os.path.join(data, "srv")
        os.makedirs(root)

        with open(os.path.join(root, FILE_NAME), "wb") as file:
            file.write(os.urandom(FILE_SIZE))

        with open(os.path.join(data, "settings.txt"), "w", encoding="utf-8") as file:
            file.write("check-updates=0\ncompleted-window=0\nsounds=0\nprogress-window=1\n")

        server = start_server(root)
        app = memory_test.App(path, data, server.server_address[1])

        try:
            capture = app.offer(FILE_NAME)
            memory_test.press(capture, memory_test.VK_RETURN)
            hwnd = memory_test.wait_until(lambda: progress_window(app.process.pid), 15)
            check("the progress window opens", hwnd is not None)

            if hwnd is None:
                return

            time.sleep(SETTLE_SECONDS)
            sample(hwnd)
        finally:
            app.process.kill()
            app.process.wait(timeout=30)
            server.shutdown()
            server.server_close()


def main():
    path = DEFAULT_APP

    if len(sys.argv) > 1:
        path = sys.argv[1]

    hidden_desktop.enter()
    run(os.path.abspath(path))
    passed = sum(results)
    print(f"\n{passed}/{len(results)} checks ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
