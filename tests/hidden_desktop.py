"""Runs the test Downloader on its own Windows desktop, which never shows on screen.

The app windows exist and really work (layout, focus, keys, memory measures), but
they live on a separate desktop: they do not flash in front of whoever is using the computer and do not
steal focus. To see what the test does, run it with DOWNLOADER_TEST_VISIBLE=1.

Usage:
    import hidden_desktop
    hidden_desktop.enter()                       # before any window; the test then sees only this desktop
    process = hidden_desktop.launch([app], env)  # like subprocess.Popen, on the test desktop
"""

import ctypes
import ctypes.wintypes as wt
import os
import subprocess

DESKTOP_NAME = "downloader-tests"
GENERIC_ALL = 0x10000000
CREATE_UNICODE_ENVIRONMENT = 0x00000400
STILL_ACTIVE = 259
INFINITE = 0xFFFFFFFF
WAIT_TIMEOUT = 0x00000102

user32 = ctypes.windll.user32
kernel32 = ctypes.windll.kernel32
user32.CreateDesktopW.restype = wt.HANDLE
user32.CreateDesktopW.argtypes = [wt.LPCWSTR, wt.LPCWSTR, ctypes.c_void_p, wt.DWORD, wt.DWORD, ctypes.c_void_p]
user32.SetThreadDesktop.argtypes = [wt.HANDLE]
kernel32.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
kernel32.GetExitCodeProcess.argtypes = [wt.HANDLE, ctypes.POINTER(wt.DWORD)]
kernel32.TerminateProcess.argtypes = [wt.HANDLE, wt.UINT]
kernel32.CloseHandle.argtypes = [wt.HANDLE]

_desktop = None


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("lpReserved", wt.LPWSTR), ("lpDesktop", wt.LPWSTR), ("lpTitle", wt.LPWSTR),
                ("dwX", wt.DWORD), ("dwY", wt.DWORD), ("dwXSize", wt.DWORD), ("dwYSize", wt.DWORD),
                ("dwXCountChars", wt.DWORD), ("dwYCountChars", wt.DWORD), ("dwFillAttribute", wt.DWORD),
                ("dwFlags", wt.DWORD), ("wShowWindow", wt.WORD), ("cbReserved2", wt.WORD),
                ("lpReserved2", ctypes.c_void_p), ("hStdInput", wt.HANDLE), ("hStdOutput", wt.HANDLE),
                ("hStdError", wt.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wt.HANDLE), ("hThread", wt.HANDLE), ("dwProcessId", wt.DWORD),
                ("dwThreadId", wt.DWORD)]


kernel32.CreateProcessW.argtypes = [wt.LPCWSTR, wt.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wt.BOOL, wt.DWORD,
                                    ctypes.c_void_p, wt.LPCWSTR, ctypes.POINTER(STARTUPINFOW),
                                    ctypes.POINTER(PROCESS_INFORMATION)]


def visible_requested():
    return os.environ.get("DOWNLOADER_TEST_VISIBLE") == "1"


def enter():
    """Creates the test desktop and moves this thread to it (EnumWindows and PostMessage
    then see the windows there). Must come before the thread creates any window."""
    global _desktop

    if visible_requested() or _desktop:
        return

    desktop = user32.CreateDesktopW(DESKTOP_NAME, None, None, 0, GENERIC_ALL, None)

    if not desktop:
        raise OSError(ctypes.GetLastError(), "could not create the test desktop")

    if not user32.SetThreadDesktop(desktop):
        raise OSError(ctypes.GetLastError(), "could not enter the test desktop")

    _desktop = desktop


def environment_block(environment):
    entries = "".join(f"{key}={value}\0" for key, value in sorted(environment.items(), key=lambda item: item[0].upper()))
    return ctypes.create_unicode_buffer(entries + "\0")


class Process:
    """The bit of subprocess.Popen the tests use: pid, poll, wait and kill."""

    def __init__(self, arguments, environment):
        startup = STARTUPINFOW()
        startup.cb = ctypes.sizeof(STARTUPINFOW)
        desktop_name = ctypes.create_unicode_buffer(DESKTOP_NAME)
        startup.lpDesktop = ctypes.cast(desktop_name, wt.LPWSTR)
        information = PROCESS_INFORMATION()
        command = ctypes.create_unicode_buffer(subprocess.list2cmdline(arguments))
        block = environment_block(environment)
        created = kernel32.CreateProcessW(None, command, None, None, False, CREATE_UNICODE_ENVIRONMENT, block, None,
                                          ctypes.byref(startup), ctypes.byref(information))

        if not created:
            raise OSError(ctypes.GetLastError(), f"could not open {arguments[0]}")

        kernel32.CloseHandle(information.hThread)
        self._handle = information.hProcess
        self.pid = information.dwProcessId

    def poll(self):
        code = wt.DWORD()
        kernel32.GetExitCodeProcess(self._handle, ctypes.byref(code))

        if code.value == STILL_ACTIVE:
            return None

        return code.value

    def wait(self, timeout=None):
        milliseconds = INFINITE

        if timeout is not None:
            milliseconds = int(timeout * 1000)

        if kernel32.WaitForSingleObject(self._handle, milliseconds) == WAIT_TIMEOUT:
            raise subprocess.TimeoutExpired("Downloader.exe", timeout)

        return self.poll()

    def kill(self):
        kernel32.TerminateProcess(self._handle, 1)

    def __del__(self):
        kernel32.CloseHandle(self._handle)


def launch(arguments, environment):
    """Opens the process on the test desktop (or on screen, with DOWNLOADER_TEST_VISIBLE=1)."""
    if visible_requested():
        return subprocess.Popen(arguments, env=environment)

    return Process(arguments, environment)
