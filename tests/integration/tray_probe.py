"""Check the Release notification icon through the active Windows Explorer shell."""

import argparse
import ctypes as C
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import time
from uuid import uuid4
import winreg

from driver import hwnd_class, hwnd_pid, packed, post, windows_on
from isolation import start_process
import win32 as w


ROOT = Path(__file__).resolve().parents[2]
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
PROFILE_KEY = r"Software\ImgLabelTest"
MODIFIERS = 0x0007  # Ctrl + Alt + Shift
MOD_NOREPEAT = 0x4000
PROBE_HOTKEY_ID = 7324
TRAY_ICON_ID = 1
APP_CLASS = "ImgLabel.MainWindow"


class NotifyIconIdentifier(C.Structure):
    _fields_ = [("cbSize", w.W.DWORD), ("hWnd", w.W.HWND), ("uID", w.W.UINT),
                ("guidItem", C.c_ubyte * 16)]


SHELL = C.WinDLL("shell32", use_last_error=True)
Shell_NotifyIconGetRect = w.bind(SHELL, "Shell_NotifyIconGetRect", w.W.LONG,
                                C.POINTER(NotifyIconIdentifier), C.POINTER(w.W.RECT))
OpenInputDesktop = w.bind(w.USER, "OpenInputDesktop", w.HANDLE, w.W.DWORD, w.W.BOOL, w.W.DWORD)
FindWindow = w.bind(w.USER, "FindWindowW", w.W.HWND, w.W.LPCWSTR, w.W.LPCWSTR)
OpenProcess = w.bind(w.KERNEL, "OpenProcess", w.HANDLE, w.W.DWORD, w.W.BOOL, w.W.DWORD)
QueryFullProcessImageName = w.bind(w.KERNEL, "QueryFullProcessImageNameW", w.W.BOOL,
                                  w.HANDLE, w.W.DWORD, w.W.LPWSTR, C.POINTER(w.W.DWORD))
ProcessIdToSessionId = w.bind(w.KERNEL, "ProcessIdToSessionId", w.W.BOOL, w.W.DWORD, C.POINTER(w.W.DWORD))


def record(report, name, basis, steps, actual, status, recovery=None):
    item = {"用例": name, "依据": basis, "步骤": steps, "实测": actual, "结论": status}
    if recovery:
        item["恢复条件"] = recovery
    report["结果"].append(item)


def registry_snapshot(path):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            _, count, last_write = winreg.QueryInfoKey(key)
            values = {name.casefold(): (value, kind) for name, value, kind in
                      (winreg.EnumValue(key, index) for index in range(count))}
            return {"last_write": last_write, "values": values}
    except FileNotFoundError:
        return {"last_write": None, "values": {}}


def shell_context():
    station = w.user_object_name(w.GetProcessWindowStation())
    desktop = w.GetThreadDesktop(w.GetCurrentThreadId())
    desktop_name = w.user_object_name(desktop)
    input_desktop = w.require(OpenInputDesktop(0, False, 1), "OpenInputDesktop")
    try:
        input_name = w.user_object_name(input_desktop)
    finally:
        w.CloseDesktop(input_desktop)
    if station.casefold() != "winsta0" or desktop_name.casefold() != input_name.casefold():
        raise RuntimeError("需在当前 WinSta0 输入桌面运行探针")

    tray = w.require(FindWindow("Shell_TrayWnd", None), "FindWindowW(Shell_TrayWnd)")
    shell_pid = hwnd_pid(tray)
    process = w.require(OpenProcess(0x1000, False, shell_pid), "OpenProcess(Shell_TrayWnd)")
    try:
        image = C.create_unicode_buffer(32768)
        size = w.W.DWORD(len(image))
        w.require(QueryFullProcessImageName(process, 0, image, C.byref(size)), "QueryFullProcessImageNameW(Explorer)")
        shell_name = Path(image.value).name
    finally:
        w.CloseHandle(process)
    if shell_name.casefold() != "explorer.exe":
        raise RuntimeError(f"Shell_TrayWnd 由 {shell_name} 提供，需要 Explorer 托盘环境")
    session = w.W.DWORD()
    w.require(ProcessIdToSessionId(shell_pid, C.byref(session)), "ProcessIdToSessionId(Explorer)")
    return desktop, {"window_station": station, "input_desktop": desktop_name, "explorer_image": shell_name,
                     "explorer_session_id": session.value}


def register_hotkey(vk):
    C.set_last_error(0)
    registered = bool(w.RegisterHotKey(None, PROBE_HOTKEY_ID, MODIFIERS | MOD_NOREPEAT, vk))
    return {"registered": registered, "win32_error": 0 if registered else C.get_last_error()}


def release_probe_hotkey():
    w.require(w.UnregisterHotKey(None, PROBE_HOTKEY_ID), "UnregisterHotKey(probe)")


def choose_hotkey():
    for vk in (0x87, 0x86, 0x85):  # F24, F23, F22
        initial = register_hotkey(vk)
        if initial["registered"]:
            release_probe_hotkey()
            return vk, initial
    raise RuntimeError("Ctrl + Alt + Shift + F22/F23/F24 均无法注册，需可用的临时组合键")


def find_app_windows(desktop, pid):
    return [window for window in windows_on(desktop) if hwnd_pid(window) == pid]


def poll(read, ready, timeout=3):
    deadline = time.monotonic() + timeout
    while True:
        value = read()
        if ready(value) or time.monotonic() >= deadline:
            return value
        time.sleep(0.05)


def icon_query(window, icon_id=TRAY_ICON_ID):
    item = NotifyIconIdentifier(cbSize=C.sizeof(NotifyIconIdentifier), hWnd=window, uID=icon_id)
    rect = w.W.RECT()
    status = Shell_NotifyIconGetRect(C.byref(item), C.byref(rect))
    return {"hresult": f"0x{status & 0xffffffff:08X}", "rect": [rect.left, rect.top, rect.right, rect.bottom],
            "resolved": status == 0 and rect.right > rect.left and rect.bottom > rect.top,
            "lookup_failed": status < 0}


def exercise(report, exe, desktop, desktop_path, profile, vk, initial):
    # No fixture mapping is created. The Release capture entry point therefore fails closed
    # before reaching BitBlt, even if the rare test hotkey is pressed during the probe.
    env = dict(os.environ, IMGLABEL_TEST_PROFILE=profile, IMGLABEL_TEST_SURFACE="1")
    with start_process([exe], desktop_path, env) as process:
        windows = lambda: find_app_windows(desktop, process.dwProcessId)

        def owner():
            return next((window for window in windows() if hwnd_class(window) == APP_CLASS), None)

        window = poll(owner, bool, timeout=5)
        if not window:
            raise AssertionError("启动的 Release 未创建本进程的 ImgLabel.MainWindow")
        fixture_guard = poll(lambda: w.GetProp(window, "ImgLabel.TestSurface"), lambda value: value == 1)
        if fixture_guard != 1:
            raise AssertionError("进程未确认禁止真实截图的保护标志")

        before = poll(lambda: icon_query(window), lambda value: value["resolved"])
        invalid = icon_query(window, TRAY_ICON_ID + 1)
        status = "PASS" if before["resolved"] and invalid["lookup_failed"] else ("FAIL" if before["resolved"] else "BLOCKED")
        record(report, "Explorer 托盘注册", "Explorer 能定位已注册图标，无效图标 ID 查询失败",
               "按自有窗口 HWND 与图标 ID 1 查询矩形，再用同一 HWND 和不存在的 ID 2 对照",
               {"registered_id_1": before, "unregistered_id_2": invalid}, status,
               "在能返回图标矩形的 Explorer 环境重跑或由用户现场核对溢出图标" if status == "BLOCKED" else None)

        app_windows = [{"window_class": hwnd_class(item), "visible": bool(w.IsWindowVisible(item)),
                        "extended_style": f"0x{w.GetWindowLong(item, -20) & 0xffffffff:08X}"} for item in windows()]
        quiet = all(not item["visible"] for item in app_windows)
        record(report, "后台窗口", "常驻进程的所有顶级窗口均隐藏",
               "枚举输入桌面顶级窗口，按探针自己创建的 Release 进程 ID 过滤",
               app_windows, "PASS" if quiet and app_windows else "FAIL")

        running = register_hotkey(vk)
        if running["registered"]:
            release_probe_hotkey()
        hotkey_property = w.GetProp(window, "ImgLabel.HotkeyId")
        report["运行中剪贴板序号"] = w.GetClipboardSequenceNumber()
        report["运行中真实 Run 快照"] = registry_snapshot(RUN_KEY)
        profile_values = registry_snapshot(PROFILE_KEY + "\\" + profile)["values"]
        profile_initialized = profile_values.get("startupcommand") == (f'"{exe}"', winreg.REG_SZ)
        record(report, "自启动测试项", "首次启动把带引号的 EXE 路径写入隔离配置",
               "只读取测试 profile 的 StartupCommand，核对是否为启动的 Release 路径",
               {"expected_test_startup_command": profile_initialized}, "PASS" if profile_initialized else "FAIL")

        # This is the command posted by the tray menu to its own window after selection.
        post(window, 0x0111, 1004)
        exited = w.WaitForSingleObject(process.hProcess, 5000) == 0
        exit_code = w.W.DWORD()
        w.require(w.GetExitCodeProcess(process.hProcess, C.byref(exit_code)), "GetExitCodeProcess(tray command)")
        owner_gone = not w.IsWindow(window)
        record(report, "托盘退出命令", "退出命令销毁后台窗口，进程以 0 退出",
               "仅向自有主窗口投递 WM_COMMAND 1004，等待进程句柄发出信号",
               {"process_exited": exited, "exit_code": exit_code.value, "owner_window_destroyed": owner_gone},
               "PASS" if exited and exit_code.value == 0 and owner_gone else "FAIL")

        after = poll(lambda: icon_query(window), lambda value: value["lookup_failed"])
        status = "PASS" if before["resolved"] and after["lookup_failed"] else ("FAIL" if after["resolved"] else "BLOCKED")
        record(report, "Explorer 托盘图标移除", "应用退出后，Explorer 无法再定位原托盘图标",
               "退出后沿用原 HWND 和图标 ID 查询 Explorer，比较退出前后的矩形",
               {"before_exit": before, "after_exit": after}, status,
               "需要取得同一图标退出前的有效矩形和退出后的 API 失败结果，或由用户观察启动与退出" if status == "BLOCKED" else None)

        released = register_hotkey(vk)
        if released["registered"]:
            release_probe_hotkey()
        status = "PASS" if hotkey_property and running["win32_error"] == 1409 and released["registered"] else "FAIL"
        record(report, "原生快捷键冲突与释放", "常驻时同一组合键无法重复注册，退出后可注册",
               "Release 启动前、常驻时和退出后三次实际注册同一组合键，成功的探针注册立即注销",
               {"combo": f"Ctrl + Alt + Shift + F{vk - 0x6f}", "before_start": initial, "while_running": running,
                "release_hotkey_id": hotkey_property, "after_exit": released}, status)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "dist" / "ImgLabel.exe")
    parser.add_argument("--evidence", type=Path, default=ROOT / "evidence" / "tray.json")
    args = parser.parse_args()
    exe = args.exe.resolve(strict=True)
    args.evidence.parent.mkdir(parents=True, exist_ok=True)
    profile = "trayprobe" + uuid4().hex
    isolated_path = PROFILE_KEY + "\\" + profile
    clipboard_before = w.GetClipboardSequenceNumber()
    run_before = registry_snapshot(RUN_KEY)
    report = {"环境": {"timestamp_utc": datetime.now(timezone.utc).isoformat(), "windows": platform.version(),
                       "release_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
                       "release_size_bytes": exe.stat().st_size}, "结果": [],
              "范围": "程序性调用 Explorer 托盘查询和自有窗口退出命令，禁用真实捕获。托盘菜单的物理操作及溢出面板视觉状态留待交互验收。",
              "复跑": "python -B -X utf8 tests/integration/tray_probe.py"}
    created = False
    try:
        desktop, shell = shell_context()
        report["环境"].update(shell)
        vk, initial = choose_hotkey()
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, isolated_path) as key:
            created = True
            winreg.SetValueEx(key, "Hotkey", 0, winreg.REG_DWORD, packed((vk, MODIFIERS)))
        exercise(report, exe, desktop, shell["window_station"] + "\\" + shell["input_desktop"], profile, vk, initial)
    except (OSError, RuntimeError, AssertionError) as error:
        status = "FAIL" if isinstance(error, AssertionError) else "BLOCKED"
        record(report, "运行条件", "当前为 Explorer 输入桌面，Release 提供隔离测试模式",
               "在当前 Explorer 输入桌面启动并检测实例", str(error), status,
               "在有 Explorer 的 WinSta0 输入桌面运行，并检查发布版的测试 profile 支持" if status == "BLOCKED" else None)
    finally:
        if created:
            try:
                winreg.DeleteKey(winreg.HKEY_CURRENT_USER, isolated_path)
            except FileNotFoundError:
                pass
        record(report, "测试配置清理", "运行结束后测试 profile 已删除", "删除本次唯一测试 profile 后复查",
               registry_snapshot(isolated_path)["last_write"] is None,
               "PASS" if registry_snapshot(isolated_path)["last_write"] is None else "FAIL")

        clipboard_during = report.pop("运行中剪贴板序号", None)
        clipboard_after = w.GetClipboardSequenceNumber()
        clip_status = ("PASS" if clipboard_before == clipboard_during == clipboard_after else
                       "BLOCKED" if clipboard_during is None or clipboard_before != clipboard_after else "FAIL")
        record(report, "真实剪贴板序号", "启动前、常驻中和退出后序号相同",
               "启动前、常驻中和退出后仅调用 GetClipboardSequenceNumber",
               {"before": clipboard_before, "while_running": clipboard_during, "after": clipboard_after}, clip_status,
               "在此窗口期内剪贴板无外部更新的交互会话重跑" if clip_status == "BLOCKED" else None)

        run_during = report.pop("运行中真实 Run 快照", None)
        run_after = registry_snapshot(RUN_KEY)
        unchanged = run_during is not None and run_before == run_during == run_after
        count = lambda snapshot: len(snapshot["values"]) if snapshot is not None else None
        actual = {"unchanged": unchanged, "value_count_before": count(run_before),
                  "value_count_while_running": count(run_during), "value_count_after": count(run_after)}
        record(report, "真实 Run 键", "启动前、常驻中和退出后的 Run 键值和最后写入时间一致",
               "只读比较整个 Run 键值及最后写入时间，不记录已有值数据",
               actual, "PASS" if unchanged else ("BLOCKED" if run_during is None else "FAIL"),
               "需要完成启动才能采集常驻期间的读数" if run_during is None else None)

        serialized = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
        args.evidence.write_text(serialized, encoding="utf-8")
        print(serialized, end="")
    statuses = {item["结论"] for item in report["结果"]}
    return 1 if "FAIL" in statuses else (2 if "BLOCKED" in statuses else 0)


if __name__ == "__main__":
    raise SystemExit(main())
