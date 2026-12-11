"""Sample a Release ImgLabel process at idle with an isolated settings profile."""

import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import uuid
import winreg


def bind(library, name, result, *args):
    function = getattr(c.WinDLL(library, use_last_error=True), name)
    function.argtypes = args
    function.restype = result
    return function


HANDLE = w.HANDLE
DWORD = w.DWORD
PTR = c.c_void_p
SIZE_T = c.c_size_t
LPDWORD = c.POINTER(DWORD)
WNDENUM = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
MONITORENUM = c.WINFUNCTYPE(w.BOOL, HANDLE, w.HDC, c.POINTER(w.RECT), w.LPARAM)
WM_COMMAND = 0x0111
EXIT = 1004
MIB = 1024**2
TEST_HOTKEY = (0x0007 << 16) | 0x86  # Ctrl+Alt+Shift+F23
MAIN_CLASS = "ImgLabel.MainWindow"
OVERLAY_CLASS = "ImgLabel.Overlay"
TEST_ROOT = r"Software\ImgLabelTest"
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"

enum_desktop_windows = bind("user32", "EnumDesktopWindows", w.BOOL, HANDLE, WNDENUM, w.LPARAM)
get_thread_desktop = bind("user32", "GetThreadDesktop", HANDLE, DWORD)
get_thread_id = bind("kernel32", "GetCurrentThreadId", DWORD)
window_pid = bind("user32", "GetWindowThreadProcessId", DWORD, w.HWND, LPDWORD)
window_class = bind("user32", "GetClassNameW", c.c_int, w.HWND, w.LPWSTR, c.c_int)
window_visible = bind("user32", "IsWindowVisible", w.BOOL, w.HWND)
post_message = bind("user32", "PostMessageW", w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
get_prop = bind("user32", "GetPropW", HANDLE, w.HWND, w.LPCWSTR)
get_gui_resources = bind("user32", "GetGuiResources", DWORD, HANDLE, DWORD)
get_process_times = bind("kernel32", "GetProcessTimes", w.BOOL, HANDLE, PTR, PTR, PTR, PTR)
get_handle_count = bind("kernel32", "GetProcessHandleCount", w.BOOL, HANDLE, LPDWORD)
get_process_io = bind("kernel32", "GetProcessIoCounters", w.BOOL, HANDLE, PTR)
get_active_processors = bind("kernel32", "GetActiveProcessorCount", DWORD, w.WORD)
get_memory_info = bind("psapi", "GetProcessMemoryInfo", w.BOOL, HANDLE, PTR, DWORD)
get_tcp_table = bind("iphlpapi", "GetExtendedTcpTable", DWORD, PTR, LPDWORD, w.BOOL, w.ULONG, c.c_int, w.ULONG)
get_udp_table = bind("iphlpapi", "GetExtendedUdpTable", DWORD, PTR, LPDWORD, w.BOOL, w.ULONG, c.c_int, w.ULONG)
enum_monitors = bind("user32", "EnumDisplayMonitors", w.BOOL, w.HDC, PTR, MONITORENUM, w.LPARAM)
get_monitor_info = bind("user32", "GetMonitorInfoW", w.BOOL, HANDLE, PTR)
get_scale = bind("shcore", "GetScaleFactorForMonitor", c.c_long, HANDLE, c.POINTER(c.c_int))
set_dpi_context = bind("user32", "SetThreadDpiAwarenessContext", HANDLE, HANDLE)


class MemoryCounters(c.Structure):
    _fields_ = [("cb", DWORD), ("page_faults", DWORD)] + [
        (name, SIZE_T) for name in (
            "peak_working_set", "working_set", "peak_paged_pool", "paged_pool",
            "peak_nonpaged_pool", "nonpaged_pool", "pagefile", "peak_pagefile",
            "private_commit", "private_working_set"
        )
    ] + [("shared_commit", c.c_uint64)]


class IoCounters(c.Structure):
    _fields_ = [(name, c.c_uint64) for name in (
        "read_ops", "write_ops", "other_ops", "read_bytes", "write_bytes", "other_bytes"
    )]


class MonitorInfo(c.Structure):
    _fields_ = [("cb", DWORD), ("monitor", w.RECT), ("work", w.RECT), ("flags", DWORD),
                ("device", w.WCHAR * 32)]


def check(success):
    if not success:
        raise c.WinError(c.get_last_error())


def process_windows(pid):
    result = []

    @WNDENUM
    def collect(hwnd, _):
        owner = DWORD()
        window_pid(hwnd, c.byref(owner))
        if owner.value == pid:
            name = c.create_unicode_buffer(256)
            window_class(hwnd, name, len(name))
            result.append((hwnd, name.value, bool(window_visible(hwnd))))
        return True

    desktop = get_thread_desktop(get_thread_id())
    check(desktop)
    c.set_last_error(0)
    if not enum_desktop_windows(desktop, collect, 0) and c.get_last_error() not in (0, 122):
        raise c.WinError(c.get_last_error())
    return result


def wait_for(process, description, predicate, timeout=8.0):
    limit = time.perf_counter() + timeout
    while time.perf_counter() < limit:
        if process.poll() is not None:
            raise RuntimeError(f"ImgLabel exited with code {process.returncode} while waiting for {description}")
        result = predicate()
        if result:
            return result
        time.sleep(0.01)
    raise TimeoutError(f"Timed out waiting for {description}")


def wait_main(process):
    return wait_for(process, "hidden main window", lambda: next(
        (hwnd for hwnd, name, visible in process_windows(process.pid)
         if name == MAIN_CLASS and not visible), None))


def process_counters(handle):
    created, exited, kernel, user = (w.FILETIME() for _ in range(4))
    check(get_process_times(handle, c.byref(created), c.byref(exited), c.byref(kernel), c.byref(user)))
    cpu = sum((part.dwHighDateTime << 32) | part.dwLowDateTime for part in (kernel, user))
    memory = MemoryCounters()
    memory.cb = c.sizeof(memory)
    memory_supported = get_memory_info(handle, c.byref(memory), memory.cb)
    memory_error = None if memory_supported else c.get_last_error()
    handles = DWORD()
    check(get_handle_count(handle, c.byref(handles)))
    io = IoCounters()
    check(get_process_io(handle, c.byref(io)))
    return {
        "cpu_100ns": cpu,
        "private_working_set_bytes": memory.private_working_set if memory_supported else None,
        "private_working_set_winerror": memory_error,
        "gdi_objects": get_gui_resources(handle, 0),
        "user_objects": get_gui_resources(handle, 1),
        "handles": handles.value,
        "write_ops": io.write_ops,
        "write_bytes": io.write_bytes,
    }


def socket_count(pid):
    # Owner-PID tables expose socket metadata; no packets or user data are recorded.
    protocols = (
        ("tcp4", get_tcp_table, socket.AF_INET, 5, 24, 20),
        ("tcp6", get_tcp_table, socket.AF_INET6, 5, 56, 52),
        ("udp4", get_udp_table, socket.AF_INET, 1, 12, 8),
        ("udp6", get_udp_table, socket.AF_INET6, 1, 28, 24),
    )
    counts = {}
    for label, get_table, family, table_class, row_size, pid_offset in protocols:
        size = DWORD(0)
        table = None
        for attempt in range(4):
            status = get_table(table, c.byref(size), False, family, table_class, 0)
            if status != 122:  # ERROR_INSUFFICIENT_BUFFER
                break
            table = c.create_string_buffer(size.value)
        if status or table is None:
            counts[label] = {"winerror": status}
            continue
        rows = struct.unpack_from("I", table)[0]
        counts[label] = sum(struct.unpack_from("I", table, 4 + index * row_size + pid_offset)[0] == pid
                            for index in range(rows))
    return counts


def environment_info():
    monitors = []
    monitor_errors = []

    @MONITORENUM
    def collect(monitor, _, __, ___):
        info = MonitorInfo()
        info.cb = c.sizeof(info)
        if not get_monitor_info(monitor, c.byref(info)):
            monitor_errors.append(c.get_last_error())
            return True
        scale = c.c_int()
        scale_status = get_scale(monitor, c.byref(scale))
        rect = info.monitor
        monitors.append({
            "device": info.device, "primary": bool(info.flags & 1),
            "left": rect.left, "top": rect.top,
            "width_px": rect.right - rect.left, "height_px": rect.bottom - rect.top,
            "scale_percent": scale.value if scale_status == 0 else None,
            "scale_hresult": scale_status,
        })
        return True

    original_context = set_dpi_context(HANDLE(-4))  # Per-Monitor Aware V2
    check(original_context)
    try:
        check(enum_monitors(None, None, collect, 0))
    finally:
        check(set_dpi_context(original_context))
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Windows NT\CurrentVersion") as key:
        revision = winreg.QueryValueEx(key, "UBR")[0]
        release = winreg.QueryValueEx(key, "DisplayVersion")[0]
    win = platform.win32_ver()
    processors = get_active_processors(0xffff)
    check(processors)
    return {
        "windows": win[0], "version": win[1], "build_revision": revision, "display_version": release,
        "architecture": platform.machine(), "cpu": cpu, "logical_processors": processors,
        "monitor_count": len(monitors), "monitors": monitors, "monitor_errors": monitor_errors,
    }


def current_run_value():
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as key:
            return winreg.QueryValueEx(key, "ImgLabel")
    except FileNotFoundError:
        return None


def make_profile(hotkey=TEST_HOTKEY):
    profile = "perf" + uuid.uuid4().hex[:16]
    key_path = TEST_ROOT + "\\" + profile
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as key:
        winreg.SetValueEx(key, "Hotkey", 0, winreg.REG_DWORD, hotkey)
    return profile, key_path


def delete_test_key(key_path):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path, 0,
                            winreg.KEY_READ | winreg.KEY_WRITE) as key:
            while True:
                try:
                    child = winreg.EnumKey(key, 0)
                except OSError as error:
                    if error.winerror != 259:  # ERROR_NO_MORE_ITEMS
                        raise
                    break
                delete_test_key(key_path + "\\" + child)
        winreg.DeleteKey(winreg.HKEY_CURRENT_USER, key_path)
    except FileNotFoundError:
        pass


def artifact_info(path):
    with path.open("rb") as file:
        checksum = hashlib.file_digest(file, "sha256").hexdigest()
    return {"name": path.name, "bytes": path.stat().st_size, "sha256": checksum}


def sample_idle(args, result):
    source = args.exe.resolve(strict=True)
    result["environment"] = environment_info()
    result["artifact"] = artifact_info(source)
    result["started_utc"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    run_before = current_run_value()
    with tempfile.TemporaryDirectory(prefix="imglabel-perf-") as folder:
        staged = Path(folder) / source.name
        shutil.copy2(source, staged)
        if artifact_info(staged) != result["artifact"]:
            raise RuntimeError("The executable changed during staging")
        profile, key_path = make_profile()
        process = None
        hwnd = None
        try:
            env = os.environ.copy()
            env["IMGLABEL_TEST_PROFILE"] = profile
            env.pop("IMGLABEL_TEST_SURFACE", None)
            process = subprocess.Popen([staged], cwd=folder, env=env)
            hwnd = wait_main(process)
            hotkey_id = wait_for(process, "Ctrl+Alt+Shift+F23 registration",
                                 lambda: get_prop(hwnd, "ImgLabel.HotkeyId"))
            result["pid"] = process.pid
            result["test_hotkey_id"] = hotkey_id
            result["warmup_s"] = args.warmup
            result["requested_sample_s"] = args.duration
            result["sample_interval_s"] = args.interval
            print(f"Idle sampling PID {process.pid} after {args.warmup:g}s warmup", flush=True)
            time.sleep(args.warmup)
            start = time.perf_counter()
            samples = result["samples"] = []
            tick = 0
            while True:
                if process.poll() is not None:
                    raise RuntimeError(f"ImgLabel exited with code {process.returncode} during idle sampling")
                elapsed = time.perf_counter() - start
                counters = process_counters(process._handle)
                counters.update({
                    "elapsed_s": elapsed,
                    "visible_classes": [name for _, name, visible in process_windows(process.pid) if visible],
                    "capture_response_stamp": get_prop(hwnd, "ImgLabel.ResponseUs"),
                    "socket_counts": socket_count(process.pid),
                })
                samples.append(counters)
                final_elapsed = samples[0]["elapsed_s"] + args.duration
                if elapsed >= final_elapsed:
                    break
                tick += 1
                deadline = min(tick * args.interval, final_elapsed)
                time.sleep(max(0.0, start + deadline - time.perf_counter()))
            first, last = samples[0], samples[-1]
            duration = last["elapsed_s"] - first["elapsed_s"]
            delta = last["cpu_100ns"] - first["cpu_100ns"]
            working_sets = [row["private_working_set_bytes"] for row in samples
                            if row["private_working_set_bytes"] is not None]
            result["summary"] = {
                "sampled_s": duration, "process_cpu_s": delta / 10_000_000,
                "host_capacity_cpu_percent": 100 * delta / (10_000_000 * duration *
                    result["environment"]["logical_processors"]),
                "peak_private_working_set_bytes": max(working_sets, default=None),
                "write_delta_ops": last["write_ops"] - first["write_ops"],
                "write_delta_bytes": last["write_bytes"] - first["write_bytes"],
                "visible_window_sample_count": sum(bool(row["visible_classes"]) for row in samples),
                "response_stamp_sample_count": sum(bool(row["capture_response_stamp"]) for row in samples),
            }
        finally:
            if process is not None and process.poll() is None:
                if hwnd:
                    post_message(hwnd, WM_COMMAND, EXIT, 0)
                try:
                    result["exit_code"] = process.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    result["forced_exit_code"] = process.wait(timeout=4)
            result["staged_directory_entries"] = sorted(item.name for item in Path(folder).iterdir())
            delete_test_key(key_path)
            result["real_run_value_unchanged"] = current_run_value() == run_before


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--duration", type=float, default=300.0)
    parser.add_argument("--interval", type=float, default=5.0)
    parser.add_argument("--warmup", type=float, default=15.0)
    args = parser.parse_args()
    if args.duration <= 0 or args.interval <= 0 or args.warmup < 0:
        parser.error("duration and interval must be positive and warmup must be nonnegative")
    result = {}
    try:
        sample_idle(args, result)
    except Exception as error:
        result["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
