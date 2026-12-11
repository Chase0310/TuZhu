"""Observe DLL-load debug events from one isolated Release ImgLabel process."""

import argparse
from collections import Counter
import ctypes as c
from ctypes import wintypes as w
import json
import ntpath
import os
from pathlib import Path
import queue
import shutil
import subprocess
import tempfile
import threading
import time
import uuid

from measure_cycles import (
    CYCLE_HOTKEY, Fixture, Process, ProcessInfo, StartupInfo, close_handle,
    create_process, isolated_desktop, run_cycles, set_dpi_context,
)
from measure_idle import (
    DWORD, EXIT, HANDLE, PTR, WM_COMMAND, artifact_info, bind, check, current_run_value,
    delete_test_key, environment_info, make_profile, post_message, wait_main,
)


wait_debug_event = bind("kernel32", "WaitForDebugEventEx", w.BOOL, PTR, DWORD)
continue_debug_event = bind("kernel32", "ContinueDebugEvent", w.BOOL, DWORD, DWORD, DWORD)
final_path = bind("kernel32", "GetFinalPathNameByHandleW", DWORD, HANDLE, w.LPWSTR, DWORD, DWORD)
mapped_name = bind("psapi", "GetMappedFileNameW", DWORD, HANDLE, PTR, w.LPWSTR, DWORD)
start_trace = bind("advapi32", "StartTraceW", DWORD, c.POINTER(c.c_uint64), w.LPCWSTR, PTR)
control_trace = bind("advapi32", "ControlTraceW", DWORD, c.c_uint64, w.LPCWSTR, PTR, DWORD)
DEBUG_ONLY_THIS_PROCESS = 2
CREATE_UNICODE_ENVIRONMENT = 0x400
DBG_CONTINUE = 0x00010002
DBG_EXCEPTION_NOT_HANDLED = 0x80010001
EXCEPTION_BREAKPOINT = 0x80000003
WAIT_TIMEOUT = 121
NETWORK_DLLS = set("""
    ws2_32.dll wsock32.dll mswsock.dll dnsapi.dll winhttp.dll wininet.dll
    webio.dll urlmon.dll winhttps.dll httpapi.dll wldap32.dll
""".split())
NETWORK_CONFIG_DLLS = set("""
    iphlpapi.dll netiohlp.dll fwpuclnt.dll winrnr.dll nsi.dll
    rasapi32.dll dhcpcsvc.dll dhcpcsvc6.dll
""".split())


class Guid(c.Structure):
    _fields_ = [("data1", DWORD), ("data2", w.WORD), ("data3", w.WORD), ("data4", c.c_ubyte * 8)]


class Wnode(c.Structure):
    _fields_ = [("size", DWORD), ("provider", DWORD), ("historical", c.c_uint64),
                ("time", c.c_int64), ("guid", Guid), ("clock", DWORD), ("flags", DWORD)]


class TraceProperties(c.Structure):
    _fields_ = [("wnode", Wnode)] + [(name, DWORD) for name in (
        "buffer_size", "min_buffers", "max_buffers", "max_file_size", "log_mode", "flush",
        "enable_flags", "age_limit", "buffers", "free_buffers", "events_lost", "buffers_written",
        "log_buffers_lost", "real_time_buffers_lost"
    )] + [("thread", HANDLE), ("log_file_offset", DWORD), ("logger_offset", DWORD)]


class TraceBuffer(c.Structure):
    _fields_ = [("properties", TraceProperties), ("logger", w.WCHAR * 128)]


class LoadDllInfo(c.Structure):
    _fields_ = [("file", HANDLE), ("base", PTR), ("debug_offset", DWORD), ("debug_size", DWORD),
                ("image_name", PTR), ("unicode", w.WORD)]


class ExceptionRecord(c.Structure):
    _fields_ = [("code", DWORD), ("flags", DWORD), ("record", PTR), ("address", PTR),
                ("parameters", DWORD), ("values", c.c_size_t * 15)]


class ExceptionInfo(c.Structure):
    _fields_ = [("record", ExceptionRecord), ("first_chance", DWORD)]


class EventInfo(c.Union):
    _fields_ = [("load_dll", LoadDllInfo), ("image_file", HANDLE), ("exit_code", DWORD),
                ("exception", ExceptionInfo)]


class DebugEvent(c.Structure):
    _fields_ = [("code", DWORD), ("pid", DWORD), ("thread", DWORD), ("info", EventInfo)]


def probe_realtime_etw():
    # Check the controller permission before enabling any provider. This session accepts no events.
    name = "ImgLabelPermissionProbe" + uuid.uuid4().hex
    buffer = TraceBuffer()
    properties = buffer.properties
    properties.wnode.size = c.sizeof(buffer)
    properties.wnode.clock = 1
    properties.wnode.flags = 0x20000  # WNODE_FLAG_TRACED_GUID
    properties.log_mode = 0x100  # EVENT_TRACE_REAL_TIME_MODE
    properties.logger_offset = TraceBuffer.logger.offset
    handle = c.c_uint64()
    status = start_trace(c.byref(handle), name, c.byref(buffer))
    result = {"starttrace_status": status, "providers_enabled": 0}
    if status == 0:
        result["controltrace_stop_status"] = control_trace(handle, name, c.byref(buffer), 1)
        if result["controltrace_stop_status"] != 0:
            raise OSError(f"Failed to stop empty ETW capability probe: {result['controltrace_stop_status']}")
    return result


def loaded_name(process, details):
    name = c.create_unicode_buffer(32768)
    if details.file and final_path(details.file, name, len(name), 0) in range(1, len(name)):
        return ntpath.basename(name.value).lower()
    if mapped_name(process.handle, details.base, name, len(name)):
        return ntpath.basename(name.value).lower()
    return None


def create_debugged(exe, folder, desktop, env):
    startup = StartupInfo()
    startup.cb = c.sizeof(startup)
    startup.desktop = desktop
    info = ProcessInfo()
    command = c.create_unicode_buffer(subprocess.list2cmdline([str(exe)]))
    ordered = sorted(env.items(), key=lambda pair: pair[0].upper())
    environment = c.create_unicode_buffer("\0".join(f"{key}={value}" for key, value in ordered) + "\0\0")
    check(create_process(str(exe), command, None, None, False,
                         DEBUG_ONLY_THIS_PROCESS | CREATE_UNICODE_ENVIRONMENT,
                         environment, str(folder), c.byref(startup), c.byref(info)))
    check(close_handle(info.thread))
    # Process's existing wait/terminate/close methods need only a native handle and PID.
    process = Process.__new__(Process)
    process.handle = info.process
    process.pid = info.pid
    process.returncode = None
    return process


def handle_debug_events(process, trace):
    counted = Counter()
    loads = []
    trace["loads"] = loads
    started = time.perf_counter()
    initial_breakpoint = False
    event = DebugEvent()
    while True:
        if not wait_debug_event(c.byref(event), 1000):
            if c.get_last_error() in (WAIT_TIMEOUT, 258):
                continue
            raise c.WinError(c.get_last_error())
        status = DBG_CONTINUE
        counted[event.code] += 1
        try:
            if event.pid != process.pid:
                raise RuntimeError("Received a debug event from outside the isolated process")
            if event.code == 1:
                exception = event.info.exception
                if exception.record.code == EXCEPTION_BREAKPOINT and exception.first_chance and not initial_breakpoint:
                    initial_breakpoint = True
                else:
                    status = DBG_EXCEPTION_NOT_HANDLED
            elif event.code == 3 and event.info.image_file:
                close_handle(event.info.image_file)
            elif event.code == 5:
                trace["debug_event_exit_code"] = event.info.exit_code
            elif event.code == 6:
                details = event.info.load_dll
                try:
                    loads.append({"elapsed_s": round(time.perf_counter() - started, 6),
                                  "module": loaded_name(process, details)})
                finally:
                    if details.file:
                        close_handle(details.file)
        finally:
            check(continue_debug_event(event.pid, event.thread, status))
        if event.code == 5:
            break
    trace["debug_event_counts"] = dict(counted)
    trace["trace_duration_s"] = time.perf_counter() - started
    trace["initial_breakpoint"] = initial_breakpoint
    modules = {item["module"] for item in loads if item["module"]}
    trace["unique_identified_modules"] = len(modules)
    trace["unidentified_loads"] = sum(not item["module"] for item in loads)
    trace["network_client_modules"] = sorted(modules & NETWORK_DLLS)
    trace["network_configuration_modules"] = sorted(modules & NETWORK_CONFIG_DLLS)


def debug_worker(path, folder, desktop, env, ready, trace):
    process = None
    try:
        process = create_debugged(path, folder, desktop, env)
        ready.put(process)
        handle_debug_events(process, trace)
    except Exception as error:
        trace["debugger_error"] = f"{type(error).__name__}: {error}"
        if process is None:
            ready.put(error)
        elif process.poll() is None:
            process.terminate()


def capture(args, result):
    result["artifact"] = artifact_info(args.exe)
    result["environment"] = environment_info()
    result["empty_etw_capability_probe"] = probe_realtime_etw()
    result["configured_captures"] = args.cycles
    result["startup_idle_s"] = args.warmup
    result["final_idle_s"] = args.final_settle
    result["started_utc"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    run_before = current_run_value()
    with tempfile.TemporaryDirectory(prefix="imglabel-net-") as folder, isolated_desktop(result) as desktop:
        executable = Path(folder) / args.exe.name
        shutil.copy2(args.exe, executable)
        if artifact_info(executable) != result["artifact"]:
            raise RuntimeError("The executable changed during staging")
        profile, key_path = make_profile(CYCLE_HOTKEY)
        process = None
        hwnd = None
        dpi = None
        fixture = None
        worker = None
        trace = result["dll_debug_trace"] = {}
        drive = {}
        try:
            dpi = set_dpi_context(HANDLE(-4))
            check(dpi)
            fixture = Fixture(profile, 2560, 1600)
            env = os.environ.copy()
            env["IMGLABEL_TEST_PROFILE"] = profile
            env["IMGLABEL_TEST_SURFACE"] = "1"
            ready = queue.Queue(maxsize=1)
            worker = threading.Thread(target=debug_worker, daemon=True,
                                      args=(executable, folder, desktop, env, ready, trace))
            worker.start()
            process = ready.get(timeout=10)
            if isinstance(process, Exception):
                error, process = process, None
                raise error
            result["pid"] = process.pid
            hwnd = wait_main(process)
            run_cycles(process, hwnd, fixture, args, drive)
        finally:
            cycles = drive.get("cycles", [])
            result["cycle_actions"] = dict(Counter(cycle["action"] for cycle in cycles
                                                  if cycle.get("overlay_closed")))
            sampled = drive.get("samples", []) + [cycle["active"] for cycle in cycles if "active" in cycle]
            result["endpoint_sample_count"] = len(sampled)
            result["samples_with_endpoints"] = sum(
                any(count != 0 for count in sample["socket_counts"].values()) for sample in sampled)
            try:
                if process is not None:
                    if process.poll() is None and hwnd:
                        post_message(hwnd, WM_COMMAND, EXIT, 0)
                    try:
                        result["process_exit_code"] = process.wait(timeout=5)
                    except TimeoutError:
                        process.terminate()
                        result["forced_exit_code"] = process.wait(timeout=5)
            finally:
                if worker is not None:
                    worker.join(timeout=6)
                    result["debugger_thread_finished"] = not worker.is_alive()
                if process is not None:
                    process.close()
                if fixture is not None:
                    fixture.close()
                delete_test_key(key_path)
                result["real_run_value_unchanged"] = current_run_value() == run_before
                if dpi:
                    check(set_dpi_context(dpi))
        if trace.get("debugger_error") or trace.get("debug_event_exit_code") != 0:
            raise RuntimeError("The debug trace did not reach a normal process exit")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cycles", type=int, default=100)
    parser.add_argument("--warmup", type=float, default=15.0)
    parser.add_argument("--settle", type=float, default=0.15)
    parser.add_argument("--final-settle", type=float, default=15.0)
    args = parser.parse_args()
    if args.cycles < 1 or min(args.warmup, args.settle, args.final_settle) < 0:
        parser.error("cycles must be positive and durations must be nonnegative")
    result = {}
    try:
        capture(args, result)
    except Exception as error:
        result["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
