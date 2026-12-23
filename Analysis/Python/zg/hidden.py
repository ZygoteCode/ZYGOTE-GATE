"""Runs a program on a Windows desktop of its own that nobody sees: plug-ins like to open windows, and somebody may be working at this PC.
If the hidden desktop cannot be made, nothing is started. Windows that the program opens are only listed; a program that waits for an answer
ends at the timeout."""
from __future__ import annotations

import ctypes
import os
import subprocess
import threading
import time
from ctypes import wintypes
from pathlib import Path


class _Startup(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR), ("title", wintypes.LPWSTR)] + [
        (n, wintypes.DWORD) for n in ("x", "y", "w", "h", "cx", "cy", "fill", "flags")] + [
        ("show", wintypes.WORD), ("cb2", wintypes.WORD), ("r2", ctypes.c_void_p), ("i", wintypes.HANDLE), ("o", wintypes.HANDLE), ("e", wintypes.HANDLE)]


class _Process(ctypes.Structure):
    _fields_ = [("process", wintypes.HANDLE), ("thread", wintypes.HANDLE), ("pid", wintypes.DWORD), ("tid", wintypes.DWORD)]


user32, kernel32 = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
user32.CreateDesktopW.restype = wintypes.HANDLE
user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
user32.CloseDesktop.argtypes = [wintypes.HANDLE]
_ENUM = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumDesktopWindows.argtypes = [wintypes.HANDLE, _ENUM, wintypes.LPARAM]
user32.IsWindowVisible.argtypes = [wintypes.HWND]
kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]


def run(command, out: Path, timeout=300):
    """command: list; its output and errors go to the file `out`. Returns (exit code or None after the timeout, titles of the windows it opened)."""
    name = f"ZygoteHidden{os.getpid()}_{threading.get_ident() % 100000}"
    desk = user32.CreateDesktopW(name, None, None, 0, 0x10000000, None)
    if not desk:
        raise RuntimeError("no hidden desktop: nothing started")
    si, pi = _Startup(desktop=name), _Process()
    si.cb = ctypes.sizeof(si)
    line = ctypes.create_unicode_buffer(f'cmd.exe /d /s /c "{subprocess.list2cmdline([str(c) for c in command])} > "{out}" 2>&1"')
    if not kernel32.CreateProcessW(None, line, None, None, False, 0x08000000, None, None, ctypes.byref(si), ctypes.byref(pi)):
        user32.CloseDesktop(desk)
        raise RuntimeError(f"did not start: error {ctypes.get_last_error()}")
    seen, end, code = [], time.time() + timeout, None

    def each(h, _):
        if user32.IsWindowVisible(h):
            b = ctypes.create_unicode_buffer(300)
            user32.GetWindowTextW(h, b, 300)
            if b.value and b.value not in seen:
                seen.append(b.value)
        return True
    try:
        while kernel32.WaitForSingleObject(pi.process, 300) != 0:
            user32.EnumDesktopWindows(desk, _ENUM(each), 0)
            if time.time() > end:
                subprocess.run(["taskkill", "/PID", str(pi.pid), "/T", "/F"], capture_output=True)            # this process and its children only
                break
        else:
            c = wintypes.DWORD()
            kernel32.GetExitCodeProcess(pi.process, ctypes.byref(c))
            code = c.value
    finally:
        for h in (pi.thread, pi.process):
            kernel32.CloseHandle(h)
        user32.CloseDesktop(desk)
    return code, seen
