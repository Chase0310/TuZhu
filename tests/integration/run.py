"""Run the Release Win32 integration checks on a desktop which never receives input."""

import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import platform
import time
from uuid import uuid4
import winreg

from driver import Action, App, check, children_of, drag, key, packed, post, send, wait_for
from fixture import (ADD_BLANK, ADD_REFERENCE_BOXES, DELETE_BOX, DESIGN_BOXES, EDGE_BOX,
                     MOVE_BOXES, REFERENCE_ONE, REFERENCE_TWO, SELECTION, Surface,
                     changed_in, check_png, decode_dib, grayscale_png)
from isolation import isolated_desktop, start_process
import win32 as w


ROOT = Path(__file__).resolve().parents[2]
KEY_ROOT = r"Software\ImgLabelTest"
CTRL_ALT = 3


def read_key(path, name):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as handle:
            return winreg.QueryValueEx(handle, name)
    except FileNotFoundError:
        return None


def write_dword(path, name, value):
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, path) as handle:
        winreg.SetValueEx(handle, name, 0, winreg.REG_DWORD, value)


def close_app(app):
    if w.WaitForSingleObject(app.process.hProcess, 0) == 0:
        return
    post(app.main, 0x0111, 1004)
    check(w.WaitForSingleObject(app.process.hProcess, 4000) == 0, "退出程序命令后常驻进程仍在")
    exit_code = w.W.DWORD()
    w.require(w.GetExitCodeProcess(app.process.hProcess, C.byref(exit_code)), "GetExitCodeProcess")
    check(exit_code.value == 0, f"退出进程返回 {exit_code.value}")


def control_text(window):
    buffer = C.create_unicode_buffer(300)
    send(window, 0x000D, len(buffer), C.addressof(buffer))
    return buffer.value


def control(window, identifier):
    return wait_for(lambda: next((child for child in children_of(window) if w.GetDlgCtrlID(child) == identifier), None),
                    f"控件 ID {identifier}")


class Blocked(RuntimeError):
    pass


class Suite:
    def __init__(self, app, surface, artifact, evidence, profile, path, env):
        self.app = app
        self.surface = surface
        self.artifact = artifact
        self.evidence = evidence
        self.path = path
        self.env = env
        self.reg_path = KEY_ROOT + "\\" + profile
        self.results = []

    def result(self, name, basis, steps, actual, status):
        item = {"用例": name, "依据": basis, "步骤": steps, "实测": actual, "结论": status}
        self.results.append(item)
        print(json.dumps(item, ensure_ascii=False), flush=True)

    def attempt(self, name, basis, steps, callback, *, cleanup=False):
        try:
            actual = callback()
        except Blocked as error:
            self.result(name, basis, steps, str(error), "BLOCKED")
        except (AssertionError, OSError) as error:
            self.result(name, basis, steps, str(error), "FAIL")
        else:
            self.result(name, basis, steps, actual, "PASS")
        finally:
            if cleanup:
                self.surface.busy(False)
                if w.IsWindow(self.app.main):
                    try:
                        self.app.cancel()
                    except (AssertionError, OSError):
                        overlay = self.app.window(self.app.OVERLAY)
                        if overlay:
                            self.result(name + " · 清理", "一次 Esc 关闭截图窗口", "Esc 关闭测试截图窗口",
                                        "Esc 后窗口仍在，发送关闭消息以继续独立场景", "FAIL")
                            post(overlay, 0x0010)
                            self.app.wait_closed(overlay)

    def select(self, hotkey=False):
        overlay = self.app.wake(hotkey=hotkey)
        self.app.count(overlay, -1)
        left, top, right, bottom = SELECTION
        drag(overlay, (left, top), (right, bottom))
        self.app.count(overlay, 0)
        return overlay

    def box(self, overlay, rectangle, count, *, upper_corner=False):
        x1, y1, x2, y2 = rectangle
        begin, end = ((x2, y1), (x1, y2)) if upper_corner else ((x2, y2), (x1, y1))
        drag(overlay, begin, end)
        try:
            self.app.count(overlay, count)
        except AssertionError as error:
            visible = [self.app.label(overlay, i) for i in range(max(0, send(overlay, 0x8000 + 212)))]
            raise AssertionError(f"框选 {rectangle} 后{error}，现有标签中心 {visible}") from error

    def finish(self, overlay, name=None, *, compare_formats=False):
        previous, _, _ = self.surface.snapshot()
        self.app.tool(overlay, Action.FINISH)
        self.app.wait_closed(overlay)
        sequence, dib, png = self.surface.snapshot()
        check(sequence == previous + 1, f"复制提交序号 {previous} → {sequence}，应增加 1")
        pixels = decode_dib(dib)
        check_png(png, pixels if compare_formats else None)
        if name and self.evidence:
            (self.evidence / f"integration-{name}.png").write_bytes(png)
        return pixels, len(dib), len(png)

    def outline(self, pixels, box):
        left, top, right, bottom = box
        reference = self.surface.baseline_crop()
        check(changed_in(pixels, reference, (left, top, left + 7, bottom)) > 3,
              f"成图缺少区域 {box} 的左侧描边")
        check(not changed_in(pixels, reference, (left + 8, top + 8, right - 8, bottom - 8)),
              f"区域 {box} 内部像素被覆盖")

    def background(self):
        app = self.app
        visible = [hwnd for hwnd in app.windows() if w.IsWindowVisible(hwnd)]
        check(not visible, f"首次启动存在可见窗口 {visible}")
        flags = w.GetWindowLong(app.main, -20)
        check(flags & 0x80 and flags & 0x08000000, f"后台窗口扩展样式 0x{flags:x} 缺少工具窗口/不激活标志")
        check(not app.window(app.OVERLAY), "空闲时存在截图窗口")
        key(app.main, 0x1B)
        time.sleep(0.06)
        check(w.IsWindow(app.main) and not app.window(app.OVERLAY), "后台 Esc 改变了应用状态")
        return f"后台窗口不可见，扩展样式 0x{flags:x}，未创建截图窗口，后台 Esc 检查后进程仍常驻"

    def startup(self):
        expected = (f'"{self.artifact}"', winreg.REG_SZ)
        check(read_key(self.reg_path, "StartupCommand") == expected, "首次启动未写入带引号的测试自启动命令")
        self.app.command(1003)
        check(read_key(self.reg_path, "StartupCommand") is None, "关闭自启动后测试项仍在")
        self.app.command(1003)
        check(read_key(self.reg_path, "StartupCommand") == expected, "恢复自启动后测试项错误")
        return "初次启用、停用删除、重新启用三步均与测试注册表一致"

    def singleton(self):
        with start_process([self.artifact], self.path, self.env) as duplicate:
            check(w.WaitForSingleObject(duplicate.hProcess, 3000) == 0, "重复进程等待 3 秒后未退出")
            status = w.W.DWORD()
            w.require(w.GetExitCodeProcess(duplicate.hProcess, C.byref(status)), "GetExitCodeProcess(duplicate)")
            check(status.value == 0 and w.IsWindow(self.app.main), f"重复进程退出码 {status.value} 或首进程已退出")
        return "同一 profile 的第二进程以 0 退出，首进程保持常驻"

    def settings_close(self):
        settings = self.app.settings()
        record = control(settings, 2001)
        configured = "X" if self.app.vk == ord("X") else f"F{self.app.vk - 0x6F}"
        check(control_text(record) == f"Ctrl + Alt + {configured}", f"设置显示 {control_text(record)!r}")
        send(settings, 0x0111, 2)
        self.app.wait_closed(settings)
        overlay = self.app.wake(hotkey=True)
        self.app.count(overlay, -1)
        self.app.cancel()
        return f"关闭设置后收到已注册的 Ctrl + Alt + {configured} 消息，成功显示全新截图窗口"

    def capture(self):
        overlay = self.select(hotkey=True)
        undo = self.app.button(overlay, Action.UNDO)
        finish = self.app.button(overlay, Action.FINISH)
        toolbar_scale = (finish[0] - undo[0]) / 63.5
        grip = (finish[0] - round(492.5 * toolbar_scale), finish[1])
        drag(overlay, grip, (grip[0], 365))
        moved_finish = self.app.button(overlay, Action.FINISH)
        check(moved_finish[1] == 365, f"工具栏移动后的完成按钮坐标为 {moved_finish}")
        pixels, dib, png = self.finish(overlay, compare_formats=True)
        check(pixels == self.surface.baseline_crop(), "无标注成图和原图裁剪的像素不同")
        overlay = self.select(hotkey=True)
        self.box(overlay, DESIGN_BOXES[0], 1)
        pixels, dib, png = self.finish(overlay)
        self.outline(pixels, DESIGN_BOXES[0])
        check(not changed_in(pixels, self.surface.baseline_crop(), (900, 100, 1175, 420)), "选区内的无标注关键内容发生变化")
        return f"工具栏拖入选区后无标注 CF_DIB 与 PNG 仍逐像素匹配原图，带一处标注时获得 1155×565 的 CF_DIB（{dib} bytes）和 PNG（{png} bytes），完成后关闭覆盖窗口"

    def design(self):
        overlay = self.select()
        self.app.tool(overlay, Action.DESIGN)
        for count, box in enumerate(DESIGN_BOXES, 1):
            self.box(overlay, box, count)
            check(not self.app.edit(overlay), "设计不符框选时强制打开了说明输入框")
        pixels, _, _ = self.finish(overlay, "02-design")
        for box in DESIGN_BOXES:
            self.outline(pixels, box)
        return "连续框选两处，框数 0→1→2，无编辑控件，成图显示两处不同编号的设计不符"

    def references(self, *, stable_positions=True):
        overlay = self.select()
        self.app.tool(overlay, Action.REFERENCE)
        for count, box in enumerate(REFERENCE_ONE, 1):
            self.box(overlay, box, count, upper_corner=(count == 3))
        self.app.right_click(overlay, (860, 285))
        for count, box in enumerate(REFERENCE_TWO, 6):
            self.box(overlay, box, count)
        original_labels = [self.app.label(overlay, i) for i in range(7)]
        self.app.tool(overlay, Action.UNDO)
        self.app.count(overlay, 6)
        remaining_labels = [self.app.label(overlay, i) for i in range(6)]
        if stable_positions:
            check(remaining_labels[:5] == original_labels[:5], "撤销第二组末框影响第一组标签位置")
        saved = self.surface.snapshot()
        self.app.tool(overlay, Action.FINISH)
        check(w.IsWindow(overlay) and self.surface.snapshot() == saved, "仅参照时允许复制")
        self.box(overlay, REFERENCE_TWO[1], 7)
        check([self.app.label(overlay, i) for i in range(7)] == original_labels, "补齐末框后未恢复七个标签位置")
        pixels, _, _ = self.finish(overlay, "03-references", compare_formats=True)
        for box in (*REFERENCE_ONE, *REFERENCE_TWO):
            self.outline(pixels, box)
        return {"结果": "两组框数分别 5 和 2；撤销末框后剩余 6 个标签，缺待修改对象时无法完成，补齐后七个框及坐标均恢复",
                "撤销前第一组标签中心": original_labels[:5], "撤销后第一组标签中心": remaining_labels[:5]}

    def delete_and_move(self):
        overlay = self.select()
        self.app.tool(overlay, Action.DELETE)
        self.box(overlay, DELETE_BOX, 1)
        self.app.tool(overlay, Action.MOVE)
        self.box(overlay, MOVE_BOXES[0], 2)
        saved = self.surface.snapshot()
        self.app.tool(overlay, Action.FINISH)
        check(w.IsWindow(overlay) and self.surface.snapshot() == saved, "仅有移动起点时允许复制")
        self.box(overlay, MOVE_BOXES[1], 3)
        pixels, _, _ = self.finish(overlay, "04-delete-move")
        for box in (DELETE_BOX, *MOVE_BOXES):
            self.outline(pixels, box)
        return "三个框分别覆盖旧版入口、查看详情、目标空位；缺移动终点时完整保留当前标注，原对象的框内像素不变"

    def additions(self):
        overlay = self.select()
        self.app.tool(overlay, Action.ADD)
        self.app.tool(overlay, Action.BLANK_ADD)
        self.box(overlay, ADD_BLANK, 1)
        self.app.input_note(overlay, "增加搜索框，提示文字为搜索项目")
        self.app.tool(overlay, Action.REFERENCE_ADD)
        self.box(overlay, ADD_REFERENCE_BOXES[0], 2)
        self.box(overlay, ADD_REFERENCE_BOXES[1], 3)
        self.app.edit_label(overlay, 2)
        self.app.input_note(overlay, "另存为", commit=False)
        pixels, _, _ = self.finish(overlay, "05-additions")
        for box in (ADD_BLANK, *ADD_REFERENCE_BOXES):
            self.outline(pixels, box)
        return "框选凭空增加区域即打开编辑控件；搜索框说明、保存参照和另存为目标均进入成图"

    def mixed(self, *, font_note="字号改为 24 px", search_note="增加搜索框，提示文字为搜索项目"):
        overlay = self.select()
        self.app.tool(overlay, Action.DESIGN)
        self.box(overlay, EDGE_BOX, 1)
        original = self.app.label(overlay, 0)
        self.app.edit_label(overlay, 0)
        self.app.input_note(overlay, font_note)
        start = self.app.label(overlay, 0)
        drag(overlay, start, (start[0] - 140, start[1] - 25))
        after = self.app.label(overlay, 0)
        check(abs(start[0] - after[0]) >= 100, f"标签拖动坐标 {start} → {after}")
        left, top, right, bottom = SELECTION
        check(left <= after[0] < right and top <= after[1] < bottom, f"标签中心 {after} 越过选区")
        self.app.tool(overlay, Action.REFERENCE)
        self.box(overlay, REFERENCE_ONE[0], 2)
        self.box(overlay, REFERENCE_ONE[1], 3)
        self.app.tool(overlay, Action.DELETE)
        self.box(overlay, DELETE_BOX, 4)
        self.app.tool(overlay, Action.MOVE)
        self.box(overlay, MOVE_BOXES[0], 5)
        self.box(overlay, MOVE_BOXES[1], 6)
        self.app.tool(overlay, Action.ADD)
        self.box(overlay, ADD_BLANK, 7)
        self.app.input_note(overlay, search_note)
        finish = self.app.button(overlay, Action.FINISH)
        pixels, dib, png = self.finish(overlay, "06-mixed", compare_formats=True)
        for box in (EDGE_BOX, *REFERENCE_ONE[:2], DELETE_BOX, *MOVE_BOXES, ADD_BLANK):
            self.outline(pixels, box)
        check(not changed_in(pixels, self.surface.baseline_crop(), (900, 100, 1175, 420)), "原图关键内容发生像素变化")
        if self.evidence:
            (self.evidence / "integration-06-mixed-gray.png").write_bytes(grayscale_png(pixels))
        return f"同图五种工具七个框；边缘标签编辑前 {original}，拖动 {start}→{after}；关键内容像素保持；已校验 CF_DIB {dib} bytes 与 PNG {png} bytes；完成按钮坐标 {finish}"

    def copy_retry(self):
        overlay = self.select()
        self.box(overlay, DESIGN_BOXES[0], 1)
        before = self.surface.snapshot()
        self.surface.busy(True)
        self.app.tool(overlay, Action.FINISH)
        check(w.IsWindow(overlay) and self.surface.snapshot() == before, "模拟占用时窗口或剪贴板内容发生变化")
        self.app.count(overlay, 1)
        self.surface.busy(False)
        self.finish(overlay)
        return "模拟剪贴板占用时保留窗口、1 个框与上次图片；解除占用后同一截图重试成功"

    def repeat_hotkey(self):
        overlay = self.select(hotkey=True)
        self.box(overlay, DESIGN_BOXES[0], 1)
        label = self.app.label(overlay, 0)
        frozen = w.GetProp(self.app.main, "ImgLabel.ResponseUs")
        with self.surface.change_source_pixel(1140, 400):
            for _ in range(4):
                self.app.hotkey()
            time.sleep(0.15)
            check(self.app.window(self.app.OVERLAY) == overlay, "连续唤醒替换了当前覆盖窗口")
            self.app.count(overlay, 1)
            check(self.app.label(overlay, 0) == label and w.GetProp(self.app.main, "ImgLabel.ResponseUs") == frozen,
                  "连续唤醒改变了标签位置或捕获记录")
            pixels, _, _ = self.finish(overlay)
            check(not changed_in(pixels, self.surface.baseline_crop(), (1140, 400, 1141, 401)), "成图读取了唤醒后修改的原图像素")
        return "4 次连续投递已注册组合键消息，覆盖窗口、1 个标注及捕获记录均保持，完成时仍使用唤醒前的原图像素"

    def escape(self, stage):
        before = self.surface.snapshot()
        if not before[0]:
            raise Blocked("没有成功复制的图片可作为保留断言的基线")
        if stage in ("未框选", "框选拖动中"):
            overlay = self.app.wake()
            self.app.count(overlay, -1)
            if stage == "框选拖动中":
                drag(overlay, (60, 55), (800, 620), release=False)
        else:
            overlay = self.select()
            if stage == "仅参照":
                self.app.tool(overlay, Action.REFERENCE)
                self.box(overlay, REFERENCE_ONE[0], 1)
            elif stage == "仅移动起点":
                self.app.tool(overlay, Action.MOVE)
                self.box(overlay, MOVE_BOXES[0], 1)
            elif stage == "文字编辑中":
                self.box(overlay, DESIGN_BOXES[0], 1)
                edit = self.app.edit_label(overlay, 0)
                note = C.create_unicode_buffer("尚未提交的说明")
                send(edit, 0x000C, 0, C.addressof(note))
        started = time.monotonic()
        self.app.cancel()
        elapsed_ms = round((time.monotonic() - started) * 1000)
        check(not w.IsWindow(overlay) and self.surface.snapshot() == before, "Esc 未销毁截图窗口或改写了上一张图片")
        reentered = self.select()
        self.app.count(reentered, 0)
        self.app.cancel()
        return f"一次 Esc 后约 {elapsed_ms} ms 检测到截图窗口销毁，前一图片序号及两种格式的字节相同，再唤醒后 0 个框"

    def shutdown(self):
        hotkey_id = w.GetProp(self.app.main, "ImgLabel.HotkeyId")
        check(hotkey_id, "退出前没有已注册的测试快捷键")
        before = self.surface.snapshot()
        C.set_last_error(0)
        if w.RegisterHotKey(None, 7001, CTRL_ALT | 0x4000, self.app.vk):
            w.UnregisterHotKey(None, 7001)
            raise AssertionError("运行期可再次注册同一个测试快捷键")
        check(C.get_last_error() == 1409, f"运行期同键注册失败代码 {C.get_last_error()}，预期 1409")
        close_app(self.app)
        w.require(w.RegisterHotKey(None, 7001, CTRL_ALT | 0x4000, self.app.vk), "RegisterHotKey after exit")
        try:
            check(self.surface.snapshot() == before, "进程退出后成图缓冲发生变化")
        finally:
            w.UnregisterHotKey(None, 7001)
        return "运行期再次注册同键返回 1409，退出命令后进程以 0 结束且同一组合键可重新注册，成图缓冲保持"

    def hotkey_conflict(self):
        w.require(w.RegisterHotKey(None, 7002, CTRL_ALT | 0x4000, self.app.vk), "RegisterHotKey conflict owner")
        try:
            with start_process([self.artifact], self.path, self.env) as process:
                app = App(self.app.desktop, process)
                check(w.GetProp(app.main, "ImgLabel.TestSurface"), "新进程未启用测试图像/剪贴板管道")
                check(not w.GetProp(app.main, "ImgLabel.HotkeyId"), "被占用的组合键被报告为已注册")
                settings = app.settings()
                labels = [control_text(child) for child in children_of(settings)]
                check(any("当前组合键不可用" in label for label in labels), f"未显示冲突提示，设置文案 {labels!r}")
                send(settings, 0x0111, 2)
                overlay = app.wake()
                app.count(overlay, -1)
                app.cancel()
                close_app(app)
        finally:
            w.UnregisterHotKey(None, 7002)
        return "测试线程预先注册测试组合键，同键启动失败且设置显示冲突提示，立即截图窗口仍可打开"

    def record_combo(self, settings, vk):
        record = control(settings, 2001)
        w.pump()
        current = w.GetCurrentThreadId()
        target = w.GetWindowThreadProcessId(settings, None)
        if not w.AttachThreadInput(current, target, True):
            raise Blocked(f"非输入桌面不能在本桌面两个测试线程间附加排队键状态（Win32 {C.get_last_error()}）")
        state = (w.W.BYTE * 256)()
        old_state = (w.W.BYTE * 256)()
        try:
            w.require(w.GetKeyboardState(old_state), "GetKeyboardState(test thread)")
            send(settings, 0x0111, 2001)
            state[0x11] = state[0x12] = 0x80
            w.require(w.SetKeyboardState(state), "SetKeyboardState(test thread)")
            send(record, 0x0100, vk, 1)
            if "请按下" in control_text(record):
                raise Blocked("非输入桌面注入的排队修饰键状态对设置控件不可见，需在独立交互会话按真实组合键验证")
            check(control_text(record).startswith("Ctrl + Alt + "), f"录入后的热键 {control_text(record)!r}")
        finally:
            w.SetKeyboardState(old_state)
            w.AttachThreadInput(current, target, False)

    def change_hotkey(self):
        with start_process([self.artifact], self.path, self.env) as process:
            app = App(self.app.desktop, process)
            check(w.GetProp(app.main, "ImgLabel.TestSurface"), "新进程未启用测试图像/剪贴板管道")
            settings = app.settings()
            self.record_combo(settings, 0x78)
            reserve = 7010
            w.require(w.RegisterHotKey(None, reserve, CTRL_ALT | 0x4000, 0x78), "RegisterHotKey reserve F9")
            try:
                send(settings, 0x0111, 1)
                labels = [control_text(child) for child in children_of(settings)]
                check(any("已被占用" in label for label in labels), f"保存冲突未提示，设置文案 {labels!r}")
                initial = None if self.app.vk == ord("X") else (packed((self.app.vk, CTRL_ALT)), winreg.REG_DWORD)
                check(read_key(self.reg_path, "Hotkey") == initial, "冲突保存修改了注册表")
            finally:
                w.UnregisterHotKey(None, reserve)
            send(settings, 0x0111, 1)
            check(read_key(self.reg_path, "Hotkey") == (packed((0x78, CTRL_ALT)), winreg.REG_DWORD),
                  "修改后的 Ctrl + Alt + F9 未持久化")
            send(settings, 0x0111, 2)
            app.hotkey(vk=0x78)
            wait_for(lambda: app.window(app.OVERLAY), "新快捷键消息打开截图")
            app.cancel()
            close_app(app)
        with start_process([self.artifact], self.path, self.env) as process:
            app = App(self.app.desktop, process)
            check(w.GetProp(app.main, "ImgLabel.TestSurface"), "重启进程未启用测试图像/剪贴板管道")
            settings = app.settings()
            check(control_text(control(settings, 2001)) == "Ctrl + Alt + F9", "重启后设置没有加载新组合键")
            close_app(app)
        return "F9 被占用时拒绝保存，释放后保存并验证新键唤醒，重启设置显示 Ctrl + Alt + F9"

    def run(self):
        self.attempt("静默常驻", "启动后无可见窗口，后台 Esc 保持进程常驻",
                     "启动 Release，枚举所属顶级窗口并投递后台 Esc", self.background)
        self.attempt("自启动设置", "首次启用自启动，切换后更新隔离配置中的启动命令",
                     "检查测试配置项，连续切换两次启动项", self.startup)
        self.attempt("重复实例", "同一配置只保留一个常驻进程",
                     "在同一测试 profile 启动第二进程", self.singleton)
        self.attempt("关闭设置", "关闭快捷键设置后仍可通过已注册热键唤醒截图",
                     "打开设置、关闭、投递快捷键消息", self.settings_close, cleanup=True)
        cases = (
            ("1 原地截图", "成图保留选区原始像素，并叠加标注而不嵌入工具栏",
             "无标注像素对照，一处标注后完成并解析两种图像格式", self.capture),
            ("2 有设计稿", "设计不符可连续框选，说明可省略",
             "同工具连续框选两个对象，无附加说明即完成", self.design),
            ("3 多组参照", "撤销仅移除末框，缺待修改对象时保留当前标注，补齐后可完成",
             "分别建立 5 框和 2 框组，撤销最后一框、尝试完成后补齐", self.references),
            ("4 删除与移动", "删除标注保留对象像素，移动需要起点和终点",
             "删除旧版入口，移动查看详情，移动只选起点时尝试完成", self.delete_and_move),
            ("5 两种增加", "凭空增加可填写说明，参照增加可标出参照和目标",
             "凭空增加搜索框，在保存参照旁增加另存为并编辑说明", self.additions),
            ("6 混合与可读性", "五种工具可用于同一选区，标签可编辑及移动，关键内容像素保留",
             "混用五工具，双击编辑边缘标签并拖动，导出彩图和灰度图", self.mixed),
            ("7 重复唤醒", "标注期间重复唤醒保留冻结原图和已有标注",
             "进入标注后连续四次发送已注册组合键的消息", self.repeat_hotkey),
        )
        for name, basis, steps, callback in cases:
            self.attempt(name, basis, steps, callback, cleanup=True)
        for stage in ("未框选", "框选拖动中", "仅参照", "仅移动起点", "文字编辑中"):
            self.attempt("7 Esc · " + stage, "一次 Esc 关闭截图且保留上一张图片，再次唤醒时标注为空",
                         "进入阶段，按一次 Esc 并再次唤醒",
                         lambda stage=stage: self.escape(stage), cleanup=True)
        self.attempt("剪贴板占用重试", "提交失败保留窗口、标注和上一张图，剪贴板可用后可以重试",
                     "模拟剪贴板被占用，失败后解除占用并重试", self.copy_retry, cleanup=True)
        self.attempt("退出及热键释放", "退出后可注册相同快捷键，上一张成图保持不变",
                     "发出退出命令后实际注册同一组合键", self.shutdown)
        self.attempt("启动时快捷键冲突", "快捷键被占用时仍可打开设置和立即截图",
                     "预先注册测试组合键，启动，打开设置及立即截图", self.hotkey_conflict)
        self.attempt("改键、冲突提示、持久化", "冲突时提示并保持原配置，空闲的新快捷键可保存并在重启后加载",
                     "录入 Ctrl + Alt + F9，触发一次占用，释放后保存并重启", self.change_hotkey)
        return self.results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "dist" / "ImgLabel.exe")
    parser.add_argument("--evidence", type=Path, help="Write evidence as integration-* files in this directory")
    parser.add_argument("--hotkey", choices=("X", "F10", "F11"), default="X",
                        help="Use an alternate Ctrl+Alt shortcut if the system already owns Ctrl+Alt+X")
    args = parser.parse_args()
    executable = args.exe.resolve(strict=True)
    evidence = args.evidence.resolve() if args.evidence else None
    if evidence is not None:
        evidence.mkdir(parents=True, exist_ok=True)
    w.SetProcessDpiAwarenessContext(C.c_void_p(-4))
    profile = "integration" + uuid4().hex
    reg_path = KEY_ROOT + "\\" + profile
    vk = ord("X") if args.hotkey == "X" else 0x6F + int(args.hotkey[1:])
    env = dict(os.environ, IMGLABEL_TEST_PROFILE=profile, IMGLABEL_TEST_SURFACE="1")
    metadata = {"windows": platform.version(), "release_sha256": hashlib.sha256(executable.read_bytes()).hexdigest(),
                "release_size_bytes": executable.stat().st_size, "display_system_metrics": [w.GetSystemMetrics(78), w.GetSystemMetrics(79)],
                "display_count": w.GetSystemMetrics(80), "primary_dpi": w.GetDpiForSystem(), "hotkey": f"Ctrl + Alt + {args.hotkey}",
                "initial_system_clipboard_sequence": w.GetClipboardSequenceNumber()}
    print(json.dumps(metadata, ensure_ascii=False), flush=True)
    results = []
    try:
        write_dword(reg_path, "UiLanguage", 1)
        if args.hotkey != "X":
            write_dword(reg_path, "Hotkey", packed((vk, CTRL_ALT)))
        with isolated_desktop(private_station=False) as (path, desktop, _):
            surface = Surface(profile)
            try:
                with start_process([executable], path, env) as process:
                    app = App(desktop, process, vk=vk)
                    check(w.GetProp(app.main, "ImgLabel.TestSurface") == 1,
                          "Release 未确认专用截图和成图接收区，禁止在共享剪贴板的窗口站发截图命令")
                    results = Suite(app, surface, executable, evidence, profile, path, env).run()
                    close_app(app)
            finally:
                surface.close()
    finally:
        try:
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, reg_path)
        except FileNotFoundError:
            pass
        metadata["final_system_clipboard_sequence"] = w.GetClipboardSequenceNumber()
        print(json.dumps(metadata, ensure_ascii=False), flush=True)
        if evidence:
            report = {"环境": metadata, "结果": results}
            (evidence / "integration-results.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return int(any(result["结论"] == "FAIL" for result in results))


if __name__ == "__main__":
    raise SystemExit(main())
