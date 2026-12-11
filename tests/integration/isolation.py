"""Create a private window station and a desktop without switching input desktops."""

from contextlib import contextmanager
import ctypes as C
import os
from pathlib import Path
import subprocess
from uuid import uuid4

import win32 as w


@contextmanager
def isolated_desktop(*, private_station=True):
    original_station = w.require(w.GetProcessWindowStation(), "GetProcessWindowStation")
    original_desktop = w.require(w.GetThreadDesktop(w.GetCurrentThreadId()), "GetThreadDesktop")
    desktop_name = "ImgLabelIntegration_" + uuid4().hex
    station = None
    if private_station:
        # CWF_CREATE_ONLY prevents using an existing station and its clipboard.
        flags = 1
        station = w.CreateWindowStation("ImgLabelIntegration_" + uuid4().hex, flags, 0x037F, None)
        if not station:
            named_error = C.get_last_error()
            station = w.require(w.CreateWindowStation(None, flags, 0x037F, None),
                                f"CreateWindowStationW(unnamed; named failed with {named_error})")
    station_name = w.user_object_name(station or original_station)
    if private_station and (station_name.casefold() == w.user_object_name(original_station).casefold() or station_name.casefold() == "winsta0"):
        w.CloseWindowStation(station)
        raise RuntimeError("The isolated window station resolves to an existing interactive station")
    desktop = None
    attached = False
    try:
        if station:
            w.require(w.SetProcessWindowStation(station), "SetProcessWindowStation(private)")
        desktop = w.require(w.CreateDesktop(desktop_name, None, None, 0, 0x000F01FF, None), "CreateDesktopW")
        w.require(w.SetThreadDesktop(desktop), "SetThreadDesktop(private)")
        attached = True
        actual_station = w.user_object_name(w.GetProcessWindowStation())
        actual_desktop = w.user_object_name(w.GetThreadDesktop(w.GetCurrentThreadId()))
        if (actual_station.casefold(), actual_desktop.casefold()) != (station_name.casefold(), desktop_name.casefold()):
            raise RuntimeError(f"Private desktop attachment verification failed: {actual_station}\\{actual_desktop}")
        yield station_name + "\\" + desktop_name, desktop, station_name
    finally:
        if station:
            w.require(w.SetProcessWindowStation(original_station), "SetProcessWindowStation(original)")
        if attached:
            w.require(w.SetThreadDesktop(original_desktop), "SetThreadDesktop(original)")
        if desktop:
            w.require(w.CloseDesktop(desktop), "CloseDesktop")
        if station:
            w.require(w.CloseWindowStation(station), "CloseWindowStation")


@contextmanager
def start_process(args, desktop, env=None):
    startup = w.STARTUPINFO(cb=C.sizeof(w.STARTUPINFO), lpDesktop=desktop)
    process = w.PROCESS_INFORMATION()
    environment = None
    if env is not None:
        variables = sorted(env.items(), key=lambda entry: entry[0].upper())
        block = "\0".join(f"{key}={value}" for key, value in variables) + "\0\0"
        environment = C.create_unicode_buffer(block)
    command = C.create_unicode_buffer(subprocess.list2cmdline([str(arg) for arg in args]))
    w.require(w.CreateProcess(str(Path(args[0]).resolve()), command, None, None, False,
                             0x00000400, environment, os.getcwd(), C.byref(startup),
                             C.byref(process)), "CreateProcessW(private desktop)")
    w.CloseHandle(process.hThread)
    try:
        yield process
    finally:
        if w.WaitForSingleObject(process.hProcess, 0) == 258:
            w.require(w.TerminateProcess(process.hProcess, 99), "TerminateProcess(test child)")
            if w.WaitForSingleObject(process.hProcess, 5000) != 0:
                raise RuntimeError("Test child did not terminate")
        w.CloseHandle(process.hProcess)


def capture_probe():
    display = w.GetDC(None)
    if not display:
        return {"GetDC": False, "win32_error": C.get_last_error()}
    memory = w.require(w.CreateCompatibleDC(display), "CreateCompatibleDC")
    bitmap = w.require(w.CreateCompatibleBitmap(display, 16, 16), "CreateCompatibleBitmap")
    old_bitmap = w.SelectObject(memory, bitmap)
    try:
        C.set_last_error(0)
        copied = bool(w.BitBlt(memory, 0, 0, 16, 16, display, 0, 0, 0x40CC0020))
        error = C.get_last_error()
        return {"GetDC": True, "BitBlt": copied, "win32_error": error}
    finally:
        w.SelectObject(memory, old_bitmap)
        w.DeleteObject(bitmap)
        w.DeleteDC(memory)
        w.ReleaseDC(None, display)


if __name__ == "__main__":
    import argparse
    import json

    parser = argparse.ArgumentParser()
    parser.add_argument("--probe-shared-station", action="store_true")
    args = parser.parse_args()
    w.SetProcessDpiAwarenessContext(C.c_void_p(-4))
    before = w.GetClipboardSequenceNumber()
    with isolated_desktop(private_station=not args.probe_shared_station) as (path, _, _):
        result = {"desktop": path, "virtual_size": [w.GetSystemMetrics(78), w.GetSystemMetrics(79)],
                  "capture": capture_probe(), "probe_clipboard_sequence": w.GetClipboardSequenceNumber()}
    result["original_clipboard_sequence_before"] = before
    result["original_clipboard_sequence_after"] = w.GetClipboardSequenceNumber()
    print(json.dumps(result, ensure_ascii=False))
