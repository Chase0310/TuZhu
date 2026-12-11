"""Run ImgLabel selection/exit cycles on a separate, non-input desktop."""

import argparse
from contextlib import contextmanager
import ctypes as c
from ctypes import wintypes as w
import json
import mmap
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time
import uuid

from measure_idle import (
    DWORD, EXIT, HANDLE, OVERLAY_CLASS, PTR, WM_COMMAND, artifact_info, bind,
    check, current_run_value, delete_test_key, environment_info, get_prop, make_profile,
    post_message, process_counters, process_windows, socket_count, wait_for, wait_main,
)


class StartupInfo(c.Structure):
    _fields_ = [
        ("cb", DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR),
        ("x", DWORD), ("y", DWORD), ("width", DWORD), ("height", DWORD),
        ("x_chars", DWORD), ("y_chars", DWORD), ("fill", DWORD), ("flags", DWORD),
        ("show", w.WORD), ("reserved_size", w.WORD), ("reserved_data", PTR),
        ("stdin", HANDLE), ("stdout", HANDLE), ("stderr", HANDLE),
    ]


class ProcessInfo(c.Structure):
    _fields_ = [("process", HANDLE), ("thread", HANDLE), ("pid", DWORD), ("thread_id", DWORD)]


create_desktop = bind("user32", "CreateDesktopW", HANDLE, w.LPCWSTR, w.LPCWSTR, PTR, DWORD, DWORD, PTR)
get_thread_desktop = bind("user32", "GetThreadDesktop", HANDLE, DWORD)
set_thread_desktop = bind("user32", "SetThreadDesktop", w.BOOL, HANDLE)
close_desktop = bind("user32", "CloseDesktop", w.BOOL, HANDLE)
open_input_desktop = bind("user32", "OpenInputDesktop", HANDLE, DWORD, w.BOOL, DWORD)
get_station = bind("user32", "GetProcessWindowStation", HANDLE)
get_object_info = bind("user32", "GetUserObjectInformationW", w.BOOL, HANDLE, c.c_int, PTR, DWORD, PTR)
create_process = bind("kernel32", "CreateProcessW", w.BOOL, w.LPCWSTR, w.LPWSTR, PTR, PTR,
                      w.BOOL, DWORD, PTR, w.LPCWSTR, PTR, PTR)
close_handle = bind("kernel32", "CloseHandle", w.BOOL, HANDLE)
get_thread_id = bind("kernel32", "GetCurrentThreadId", DWORD)
wait_object = bind("kernel32", "WaitForSingleObject", DWORD, HANDLE, DWORD)
get_exit_code = bind("kernel32", "GetExitCodeProcess", w.BOOL, HANDLE, c.POINTER(DWORD))
terminate_process = bind("kernel32", "TerminateProcess", w.BOOL, HANDLE, w.UINT)
send_message_timeout = bind("user32", "SendMessageTimeoutW", w.LPARAM, w.HWND, w.UINT, w.WPARAM,
                            w.LPARAM, w.UINT, w.UINT, c.POINTER(c.c_size_t))
get_client_rect = bind("user32", "GetClientRect", w.BOOL, w.HWND, c.POINTER(w.RECT))
set_dpi_context = bind("user32", "SetThreadDpiAwarenessContext", HANDLE, HANDLE)
WM_HOTKEY = 0x0312
WM_NULL = 0
WM_LBUTTONDOWN = 0x0201
WM_MOUSEMOVE = 0x0200
WM_LBUTTONUP = 0x0202
WM_KEYDOWN = 0x0100
VK_ESCAPE = 0x1b
MK_LBUTTON = 1
FINISH_BUTTON = 7
BUTTON_CENTER = 0x8000 + 210
SELECTION_STATE = 0x8000 + 212
FIXTURE_HEADER = struct.Struct("<8I")
FIXTURE_MAGIC = 0x31474d49
FIXTURE_MAP_BYTES = 64 * 1024**2
CYCLE_HOTKEY = (0x0007 << 16) | 0x87  # Ctrl+Alt+Shift+F24


class Process:
    def __init__(self, executable, folder, desktop, env):
        startup = StartupInfo()
        startup.cb = c.sizeof(startup)
        startup.desktop = desktop
        info = ProcessInfo()
        command = c.create_unicode_buffer(subprocess.list2cmdline([str(executable)]))
        ordered_env = sorted(env.items(), key=lambda pair: pair[0].upper())
        environment = c.create_unicode_buffer("\0".join(f"{key}={value}" for key, value in ordered_env) + "\0\0")
        check(create_process(str(executable), command, None, None, False, 0x400,
                             environment, str(folder), c.byref(startup), c.byref(info)))
        close_handle(info.thread)
        self.handle = info.process
        self.pid = info.pid
        self.returncode = None

    def poll(self):
        return self.wait(0, allow_timeout=True)

    def wait(self, timeout, allow_timeout=False):
        status = wait_object(self.handle, int(timeout * 1000))
        if status == 258:
            if allow_timeout:
                return None
            raise TimeoutError(f"ImgLabel PID {self.pid} did not exit within {timeout}s")
        if status != 0:
            raise c.WinError(c.get_last_error())
        result = DWORD()
        check(get_exit_code(self.handle, c.byref(result)))
        self.returncode = result.value
        return self.returncode

    def terminate(self):
        check(terminate_process(self.handle, 1))

    def close(self):
        check(close_handle(self.handle))


class Fixture:
    def __init__(self, profile, width, height):
        self.width = width
        self.height = height
        self.output_offset = FIXTURE_HEADER.size + width * height * 4
        selection_width = width * 4 // 5 - width // 5
        selection_height = height * 4 // 5 - height // 5
        if self.output_offset + selection_width * selection_height * 8 + 8192 > FIXTURE_MAP_BYTES:
            raise ValueError("The synthetic screen is too large for input and output in the fixture")
        self.mapping = mmap.mmap(-1, FIXTURE_MAP_BYTES, tagname="Local\\ImgLabel.Fixture." + profile)
        try:
            FIXTURE_HEADER.pack_into(self.mapping, 0, FIXTURE_MAGIC, width, height, 0, 0, 0, 0, 0)
            lines = [
                b"".join(bytes(((x + step) % 256, (x // 8 + 3 * step) % 256, 180, 255))
                         for x in range(width)) for step in range(32)
            ]
            self.mapping[FIXTURE_HEADER.size:self.output_offset] = b"".join(lines[y % 32] for y in range(height))
        except BaseException:
            self.mapping.close()
            raise

    def close(self):
        self.mapping.close()

    def output(self, sequence, expected_size):
        _, _, _, _, actual_sequence, dib_bytes, png_bytes, _ = FIXTURE_HEADER.unpack_from(self.mapping)
        if actual_sequence != sequence:
            raise RuntimeError(f"Expected clipboard sequence {sequence}, got {actual_sequence}")
        if expected_size is None:
            return {"sequence": actual_sequence}
        if dib_bytes < 40 or png_bytes < 24 or self.output_offset + dib_bytes + png_bytes > FIXTURE_MAP_BYTES:
            raise RuntimeError(f"Invalid fixture image lengths: DIB={dib_bytes} PNG={png_bytes}")
        size, width, height, planes, bpp = struct.unpack_from("<IiiHH", self.mapping, self.output_offset)
        if size != 40 or planes != 1 or bpp != 32 or (width, height) != expected_size:
            raise RuntimeError(f"Unexpected DIB header: {(size, width, height, planes, bpp)}")
        png_offset = self.output_offset + dib_bytes
        if self.mapping[png_offset:png_offset + 8] != b"\x89PNG\x0d\x0a\x1a\x0a":
            raise RuntimeError("Fixture output did not begin with a PNG signature")
        if self.mapping[png_offset + 12:png_offset + 16] != b"IHDR":
            raise RuntimeError("Fixture PNG is missing its IHDR chunk")
        if struct.unpack_from(">2I", self.mapping, png_offset + 16) != expected_size:
            raise RuntimeError("Fixture PNG dimensions did not match the selection")
        return {"sequence": actual_sequence, "width": width, "height": height,
                "dib_bytes": dib_bytes, "png_bytes": png_bytes}


def object_name(handle):
    check(handle)
    text = c.create_unicode_buffer(256)
    check(get_object_info(handle, 2, text, c.sizeof(text), None))
    return text.value


@contextmanager
def isolated_desktop(result):
    original = get_thread_desktop(get_thread_id())
    station = object_name(get_station())
    name = "ImgLabelPerf" + uuid.uuid4().hex[:16]
    desktop = create_desktop(name, None, None, 0, 0x01ff, None)
    check(desktop)
    bound = False
    try:
        input_desktop = open_input_desktop(0, False, 1)
        check(input_desktop)
        try:
            input_name = object_name(input_desktop)
            if input_name == name:
                raise RuntimeError("The test desktop is the input desktop")
        finally:
            check(close_desktop(input_desktop))
        check(set_thread_desktop(desktop))
        bound = True
        check(object_name(get_thread_desktop(get_thread_id())) == name)
        result["desktop"] = {"station": station, "name": name, "input_desktop": input_name}
        yield station + "\\" + name
    finally:
        if bound:
            check(set_thread_desktop(original))
            result["desktop_restored"] = True
        check(close_desktop(desktop))
        result["test_desktop_closed"] = True


def send(hwnd, message, wparam=0, lparam=0):
    response = c.c_size_t()
    check(send_message_timeout(hwnd, message, wparam, lparam, 0x2, 3500, c.byref(response)))
    return c.c_ssize_t(response.value).value


def overlay_for(pid, visible_only=True):
    return next((hwnd for hwnd, name, visible in process_windows(pid)
                 if name == OVERLAY_CLASS and (visible or not visible_only)), None)


def packed_point(x, y):
    return (x & 0xffff) | ((y & 0xffff) << 16)


def drag(overlay, start, end):
    send(overlay, WM_LBUTTONDOWN, MK_LBUTTON, packed_point(*start))
    send(overlay, WM_MOUSEMOVE, MK_LBUTTON, packed_point(*end))
    send(overlay, WM_LBUTTONUP, 0, packed_point(*end))


def drag_selection(overlay):
    rect = w.RECT()
    check(get_client_rect(overlay, c.byref(rect)))
    if rect.right < 320 or rect.bottom < 320:
        raise RuntimeError(f"The overlay client is only {rect.right} × {rect.bottom}")
    start = rect.right // 5, rect.bottom // 5
    end = rect.right * 4 // 5, rect.bottom * 4 // 5
    drag(overlay, start, end)
    return start, (end[0] - start[0], end[1] - start[1])


def drag_design_annotation(overlay, origin, dimensions):
    x, y = origin
    width, height = dimensions
    drag(overlay, (x + width // 4, y + height // 4), (x + width // 2, y + height // 2))


def click_finish(overlay):
    center = send(overlay, BUTTON_CENTER, FINISH_BUTTON)
    if center in (-1, 0):
        raise RuntimeError("The toolbar did not report a Finish button center")
    send(overlay, WM_LBUTTONDOWN, MK_LBUTTON, center)
    send(overlay, WM_LBUTTONUP, 0, center)


def counter_snapshot(process, phase, cycle, started):
    counters = process_counters(process.handle)
    counters.update({
        "phase": phase, "cycle": cycle, "elapsed_s": time.perf_counter() - started,
        "socket_counts": socket_count(process.pid),
    })
    return counters


def run_cycles(process, hwnd, fixture, args, result):
    wait_for(process, "the app's isolated capture/clipboard handshake",
             lambda: get_prop(hwnd, "ImgLabel.TestSurface") == 1)
    hotkey_id = wait_for(process, "the isolated desktop's hotkey registration",
                         lambda: get_prop(hwnd, "ImgLabel.HotkeyId"))
    hotkey_lparam = ((CYCLE_HOTKEY & 0xffff) << 16) | (CYCLE_HOTKEY >> 16)
    if overlay_for(process.pid, visible_only=False):
        raise RuntimeError("An overlay was already visible after startup")
    time.sleep(args.warmup)
    started = time.perf_counter()
    samples = result["samples"] = [counter_snapshot(process, "baseline", 0, started)]
    cycles = result["cycles"] = []
    sequence = 0
    for number in range(1, args.cycles + 1):
        action = "finish" if number % 2 else "escape"
        cycle = {"cycle": number, "action": action}
        cycles.append(cycle)
        entered = time.perf_counter()
        check(post_message(hwnd, WM_HOTKEY, hotkey_id, hotkey_lparam))
        overlay = wait_for(process, "visible capture overlay", lambda: overlay_for(process.pid))
        send(hwnd, WM_NULL)
        if send(overlay, SELECTION_STATE) != -1:
            raise RuntimeError("The visible overlay did not report a fresh unselected state")
        response = get_prop(hwnd, "ImgLabel.ResponseUs")
        if response is None:
            response = wait_for(process, "capture response timing", lambda: get_prop(hwnd, "ImgLabel.ResponseUs"))
        cycle["hotkey_to_frame_us"] = response
        cycle["posting_to_observed_overlay_ms"] = (time.perf_counter() - entered) * 1000
        origin, dimensions = drag_selection(overlay)
        selection = send(overlay, SELECTION_STATE)
        if selection != 0:
            raise RuntimeError(f"Cycle {number} did not establish a selection")
        drag_design_annotation(overlay, origin, dimensions)
        annotations = send(overlay, SELECTION_STATE)
        if annotations != 1:
            raise RuntimeError(f"Cycle {number} expected one design annotation, got {annotations}")
        cycle["annotation_count"] = annotations
        cycle["active"] = counter_snapshot(process, "active", number, started)
        if action == "finish":
            click_finish(overlay)
            sequence += 1
        else:
            check(post_message(overlay, WM_KEYDOWN, VK_ESCAPE, 1))
        wait_for(process, f"return to idle after {action}",
                 lambda: not overlay_for(process.pid, visible_only=False))
        cycle["fixture_clipboard"] = fixture.output(sequence, dimensions if action == "finish" else None)
        cycle["overlay_closed"] = True
        time.sleep(args.settle)
        samples.append(counter_snapshot(process, action, number, started))
    time.sleep(args.final_settle)
    samples.append(counter_snapshot(process, "final", args.cycles, started))


def run(args, result):
    source = args.exe.resolve(strict=True)
    result["environment"] = environment_info()
    result["artifact"] = artifact_info(source)
    result["started_utc"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    result["requested_cycles"] = args.cycles
    result["synthetic_frame"] = {"width": args.width, "height": args.height}
    result["settle_s"] = args.settle
    result["final_settle_s"] = args.final_settle
    run_before = current_run_value()
    with tempfile.TemporaryDirectory(prefix="imglabel-cycle-") as folder, isolated_desktop(result) as desktop:
        staged = Path(folder) / source.name
        shutil.copy2(source, staged)
        if artifact_info(staged) != result["artifact"]:
            raise RuntimeError("The executable changed during staging")
        profile, key_path = make_profile(CYCLE_HOTKEY)
        process = None
        hwnd = None
        fixture = None
        original_dpi = None
        try:
            original_dpi = set_dpi_context(HANDLE(-4))
            check(original_dpi)
            env = os.environ.copy()
            env["IMGLABEL_TEST_PROFILE"] = profile
            env["IMGLABEL_TEST_SURFACE"] = "1"
            fixture = Fixture(profile, args.width, args.height)
            process = Process(staged, folder, desktop, env)
            hwnd = wait_main(process)
            result["pid"] = process.pid
            run_cycles(process, hwnd, fixture, args, result)
        finally:
            if process is not None:
                try:
                    if process.poll() is None:
                        if hwnd:
                            post_message(hwnd, WM_COMMAND, EXIT, 0)
                        try:
                            result["exit_code"] = process.wait(timeout=4)
                        except TimeoutError:
                            process.terminate()
                            result["forced_exit_code"] = process.wait(timeout=4)
                finally:
                    process.close()
            if fixture is not None:
                fixture.close()
            result["staged_directory_entries"] = sorted(item.name for item in Path(folder).iterdir())
            delete_test_key(key_path)
            result["real_run_value_unchanged"] = current_run_value() == run_before
            if original_dpi:
                check(set_dpi_context(original_dpi))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cycles", type=int, default=100)
    parser.add_argument("--warmup", type=float, default=3.0)
    parser.add_argument("--settle", type=float, default=0.25)
    parser.add_argument("--final-settle", type=float, default=15.0)
    parser.add_argument("--width", type=int, default=2560)
    parser.add_argument("--height", type=int, default=1600)
    args = parser.parse_args()
    if args.cycles < 1 or min(args.warmup, args.settle, args.final_settle) < 0:
        parser.error("cycles must be positive and durations must be nonnegative")
    if not (320 <= args.width <= 32767 and 320 <= args.height <= 32767):
        parser.error("synthetic frame width and height must each be between 320 and 32767")
    result = {}
    try:
        run(args, result)
    except Exception as error:
        result["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
