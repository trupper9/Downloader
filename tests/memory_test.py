"""Looks for leaks in the real Downloader.exe, measuring the process while it works.

Two rounds, after a warm-up (caches, reused windows, first layout):
  1. opens the capture window and cancels, many times (server query, reused window);
  2. downloads many small files to the end (engine, progress window, list rows).

Each round compares private memory, handles, GDI/USER objects and threads at the start and the end.
None of these may keep growing: round 2 only has slack for the new list rows.

The app runs isolated (DOWNLOADER_DATA_DIR): it does not touch the list, the options or the Downloads folder of
whoever runs it, and it does not talk to an open Downloader. The windows live on their own desktop
(hidden_desktop): they never show on screen or steal focus.

usage: python tests/memory_test.py [path to Downloader.exe]
"""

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
import range_server  # noqa: E402

DEFAULT_APP = os.path.join(HERE, "..", "bin", "x64", "Release", "Downloader.exe")
FILE_NAME = "small.bin"
FILE_SIZE = 256 * 1024
WARMUP = 15
CAPTURE_ROUNDS = 120
DOWNLOAD_ROUNDS = 60

# Growth limits between the start and the end of each round.
# GDI moves around ±15 just from drawing (measured over 200 downloads, with no upward trend).
CAPTURE_LIMITS = {"memory (MB)": 12, "handles": 40, "GDI": 20, "USER": 10, "threads": 6}
# Each download becomes a list row (XAML + data); that is expected and part of the slack.
# GDI: on the CI runners this round ends between +11 and +23 with no trend between runs; a leak of one
# object per download would already be +60.
DOWNLOAD_LIMITS = {"memory (MB)": 30, "handles": 40, "GDI": 30, "USER": 10, "threads": 6}

CAPTURE_TITLES = ("New download", "Novo download")
WM_KEYDOWN = 0x0100
WM_KEYUP = 0x0101
WM_CLOSE = 0x0010
VK_RETURN = 0x0D
VK_TAB = 0x09
GR_GDIOBJECTS = 0
GR_USEROBJECTS = 1
PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
TH32CS_SNAPTHREAD = 0x00000004

user32 = ctypes.windll.user32
kernel32 = ctypes.windll.kernel32
psapi = ctypes.windll.psapi
kernel32.OpenProcess.restype = wt.HANDLE
kernel32.CreateToolhelp32Snapshot.restype = wt.HANDLE
results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"
    if not passed:
        label = "FAILED"
    print(f"[{label}] {name} {detail}".rstrip(), flush=True)


class PROCESS_MEMORY_COUNTERS_EX(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("PageFaultCount", wt.DWORD), ("PeakWorkingSetSize", ctypes.c_size_t),
                ("WorkingSetSize", ctypes.c_size_t), ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPagedPoolUsage", ctypes.c_size_t), ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
                ("QuotaNonPagedPoolUsage", ctypes.c_size_t), ("PagefileUsage", ctypes.c_size_t),
                ("PeakPagefileUsage", ctypes.c_size_t), ("PrivateUsage", ctypes.c_size_t)]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", wt.LONG), ("tpDeltaPri", wt.LONG),
                ("dwFlags", wt.DWORD)]


def thread_count(pid):
    snapshot = kernel32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    entry = THREADENTRY32()
    entry.dwSize = ctypes.sizeof(THREADENTRY32)
    count = 0
    more = kernel32.Thread32First(snapshot, ctypes.byref(entry))
    while more:
        if entry.th32OwnerProcessID == pid:
            count += 1
        more = kernel32.Thread32Next(snapshot, ctypes.byref(entry))
    kernel32.CloseHandle(snapshot)
    return count


def measure(pid):
    process = kernel32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    memory = PROCESS_MEMORY_COUNTERS_EX()
    memory.cb = ctypes.sizeof(memory)
    psapi.GetProcessMemoryInfo(process, ctypes.byref(memory), memory.cb)
    handles = wt.DWORD()
    kernel32.GetProcessHandleCount(process, ctypes.byref(handles))
    result = {
        "memory (MB)": memory.PrivateUsage / (1024 * 1024),
        "handles": handles.value,
        "GDI": user32.GetGuiResources(process, GR_GDIOBJECTS),
        "USER": user32.GetGuiResources(process, GR_USEROBJECTS),
        "threads": thread_count(pid),
    }
    kernel32.CloseHandle(process)
    return result


def windows_of(pid):
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def visit(hwnd, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            length = user32.GetWindowTextLengthW(hwnd)
            buffer = ctypes.create_unicode_buffer(length + 1)
            user32.GetWindowTextW(hwnd, buffer, length + 1)
            found.append((hwnd, buffer.value))
        return True

    user32.EnumWindows(visit, 0)
    return found


def input_site(hwnd):
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def visit(child, _):
        name = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(child, name, 64)
        if name.value == "InputSiteWindowClass":
            found.append(child)
        return True

    user32.EnumChildWindows(hwnd, visit, 0)
    return found


def press(hwnd, code):
    for child in input_site(hwnd):
        user32.PostMessageW(child, WM_KEYDOWN, code, 0)
        user32.PostMessageW(child, WM_KEYUP, code, 0)
    time.sleep(0.15)


def wait_until(condition, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = condition()
        if value:
            return value
        time.sleep(0.05)
    return None


def capture_window(pid):
    for hwnd, title in windows_of(pid):
        if title in CAPTURE_TITLES:
            return hwnd
    return None


def start_server(root):
    # Any file name serves the same small file: each round uses a new name and the list
    # does not ask about duplicates.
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
    server.per_conn_bytes = 0
    server.max_conns = 1000
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


class App:
    def __init__(self, path, data, port):
        self.path = path
        self.port = port
        self.environment = dict(os.environ, DOWNLOADER_DATA_DIR=data, DOWNLOADER_LANGUAGE="en-US")
        self.process = hidden_desktop.launch([path], self.environment)
        wait_until(lambda: windows_of(self.process.pid), 20)
        time.sleep(3)

    def offer(self, name):
        hidden_desktop.launch([self.path, f"http://127.0.0.1:{self.port}/files/{name}"], self.environment)
        hwnd = wait_until(lambda: capture_window(self.process.pid), 10)
        if not hwnd:
            raise RuntimeError("the capture window did not show")
        time.sleep(0.4)
        return hwnd

    def cancel_capture(self, name):
        hwnd = self.offer(name)
        # Focus starts on "Download": Tab, Tab reaches "Cancel".
        press(hwnd, VK_TAB)
        press(hwnd, VK_TAB)
        press(hwnd, VK_RETURN)
        wait_until(lambda: not user32.IsWindowVisible(hwnd), 5)

    def download(self, name):
        hwnd = self.offer(name)
        press(hwnd, VK_RETURN)
        wait_until(lambda: not user32.IsWindowVisible(hwnd), 5)
        time.sleep(0.8)
        self.close_extra_windows()

    def close_extra_windows(self):
        for hwnd, title in windows_of(self.process.pid):
            if title != "Downloader":
                user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        time.sleep(0.2)

    def alive(self):
        return self.process.poll() is None


def settle():
    time.sleep(3)


def compare(round_name, before, after, limits):
    for key, limit in limits.items():
        growth = after[key] - before[key]
        detail = f"{before[key]:.1f} -> {after[key]:.1f} (+{growth:.1f}, limit +{limit})"
        check(f"{round_name}: {key}", growth <= limit, detail)


def run(path):
    with tempfile.TemporaryDirectory(prefix="dl-memory-") as data:
        root = os.path.join(data, "srv")
        os.makedirs(root)
        with open(os.path.join(root, FILE_NAME), "wb") as file:
            file.write(os.urandom(FILE_SIZE))
        with open(os.path.join(data, "settings.txt"), "w", encoding="utf-8") as file:
            file.write("check-updates=0\ncompleted-window=0\nsounds=0\nprogress-window=1\n")
        server = start_server(root)
        app = App(path, data, server.server_address[1])
        try:
            rounds(app)
        finally:
            app.process.kill()
            # With hundreds of windows opened and closed, Windows may take a few seconds to end the process.
            app.process.wait(timeout=30)
            server.shutdown()


def rounds(app):
    pid = app.process.pid

    for index in range(WARMUP):
        app.cancel_capture(f"warmup-{index}.bin")
        app.download(f"warmup-{index}.bin")
    settle()

    before = measure(pid)
    for index in range(CAPTURE_ROUNDS):
        app.cancel_capture(f"captura-{index}.bin")
    settle()
    after = measure(pid)
    check("the app stays open after the captures", app.alive())
    compare(f"{CAPTURE_ROUNDS} cancelled captures", before, after, CAPTURE_LIMITS)

    before = measure(pid)
    for index in range(DOWNLOAD_ROUNDS):
        app.download(f"file-{index}.bin")
    settle()
    after = measure(pid)
    check("the app stays open after the downloads", app.alive())
    compare(f"{DOWNLOAD_ROUNDS} downloads", before, after, DOWNLOAD_LIMITS)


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
