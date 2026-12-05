"""Roda o Downloader dos testes numa área de trabalho do Windows própria, que nunca aparece na tela.

As janelas do app existem e funcionam de verdade (layout, foco, teclas, medidas de memória), mas
ficam numa área de trabalho separada: não piscam na frente de quem está usando o computador e não
roubam o foco. Para ver o que o teste faz, rode com DOWNLOADER_TEST_VISIBLE=1.

Uso:
    import hidden_desktop
    hidden_desktop.enter()                       # antes de qualquer janela; o teste passa a ver só ela
    process = hidden_desktop.launch([app], env)  # como subprocess.Popen, na área de trabalho dos testes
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
    """Cria a área de trabalho dos testes e passa esta thread para ela (EnumWindows e PostMessage
    passam a enxergar as janelas de lá). Precisa vir antes de a thread criar qualquer janela."""
    global _desktop

    if visible_requested() or _desktop:
        return

    desktop = user32.CreateDesktopW(DESKTOP_NAME, None, None, 0, GENERIC_ALL, None)

    if not desktop:
        raise OSError(ctypes.GetLastError(), "não foi possível criar a área de trabalho dos testes")

    if not user32.SetThreadDesktop(desktop):
        raise OSError(ctypes.GetLastError(), "não foi possível entrar na área de trabalho dos testes")

    _desktop = desktop


def environment_block(environment):
    entries = "".join(f"{key}={value}\0" for key, value in sorted(environment.items(), key=lambda item: item[0].upper()))
    return ctypes.create_unicode_buffer(entries + "\0")


class Process:
    """O mínimo de subprocess.Popen que os testes usam: pid, poll, wait e kill."""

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
            raise OSError(ctypes.GetLastError(), f"não foi possível abrir {arguments[0]}")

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
    """Abre o processo na área de trabalho dos testes (ou na tela, com DOWNLOADER_TEST_VISIBLE=1)."""
    if visible_requested():
        return subprocess.Popen(arguments, env=environment)

    return Process(arguments, environment)
