"""Drive the actual Release windows and controls using Win32 messages."""

import ctypes as C
from enum import IntEnum
import time

import win32 as w


class Action(IntEnum):
    DESIGN = 1
    REFERENCE = 2
    DELETE = 3
    MOVE = 4
    ADD = 5
    UNDO = 6
    FINISH = 7
    BLANK_ADD = 8
    REFERENCE_ADD = 9


def check(condition, actual):
    if not condition:
        raise AssertionError(actual)


def wait_for(predicate, description, seconds=3):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        w.pump()
        result = predicate()
        if result:
            return result
        time.sleep(0.015)
    raise AssertionError(f"未观察到{description}（等待 {seconds} 秒）")


def hwnd_class(window):
    buffer = C.create_unicode_buffer(260)
    w.GetClassName(window, buffer, len(buffer))
    return buffer.value


def hwnd_pid(window):
    pid = w.W.DWORD()
    w.GetWindowThreadProcessId(window, C.byref(pid))
    return pid.value


def windows_on(desktop):
    result = []

    @w.ENUMPROC
    def visit(window, _):
        result.append(window)
        return True

    w.EnumDesktopWindows(desktop, visit, 0)
    return result


def children_of(window):
    result = []

    @w.ENUMPROC
    def visit(child, _):
        result.append(child)
        return True

    w.EnumChildWindows(window, visit, 0)
    return result


def packed(point):
    x, y = point
    return (x & 0xFFFF) | ((y & 0xFFFF) << 16)


def unpacked(value):
    return C.c_int16(value).value, C.c_int16(value >> 16).value


def send(window, message, param=0, data=0):
    result = w.UINT_PTR()
    w.require(w.SendMessageTimeout(window, message, param, data, 2, 2000, C.byref(result)),
              f"SendMessageTimeoutW({hwnd_class(window)}, 0x{message:04x})")
    return w.LONG_PTR(result.value).value


def post(window, message, param=0, data=0):
    w.require(w.PostMessage(window, message, param, data), f"PostMessageW(0x{message:04x})")


def key(window, vk):
    # Post into the tested UI thread's queue so the app message pump sees Esc.
    post(window, 0x0100, vk, 1)


def drag(window, begin, end, release=True):
    send(window, 0x0200, 0, packed(begin))
    send(window, 0x0201, 1, packed(begin))
    middle = ((begin[0] + end[0]) // 2, (begin[1] + end[1]) // 2)
    send(window, 0x0200, 1, packed(middle))
    send(window, 0x0200, 1, packed(end))
    if release:
        send(window, 0x0202, 0, packed(end))


def click(window, point):
    send(window, 0x0200, 0, packed(point))
    send(window, 0x0201, 1, packed(point))
    send(window, 0x0202, 0, packed(point))


class App:
    MAIN = "ImgLabel.MainWindow"
    OVERLAY = "ImgLabel.Overlay"
    SETTINGS = "ImgLabel.HotkeySettings"

    def __init__(self, desktop, process, *, vk=ord("X")):
        self.desktop = desktop
        self.process = process
        self.vk = vk
        self.main = wait_for(lambda: self.window(self.MAIN), "ImgLabel 后台窗口", seconds=6)
        wait_for(lambda: w.GetProp(self.main, "ImgLabel.TestSurface") == 1,
                 "Release 的专用截图和成图接收区确认属性，截图命令仍被阻止")

    def windows(self):
        return [window for window in windows_on(self.desktop) if hwnd_pid(window) == self.process.dwProcessId]

    def window(self, name):
        return next((window for window in self.windows() if hwnd_class(window) == name), None)

    def command(self, command):
        return send(self.main, 0x0111, command)

    def hotkey(self, vk=None):
        identifier = w.GetProp(self.main, "ImgLabel.HotkeyId")
        check(identifier, "未发现已注册的唤醒快捷键")
        post(self.main, 0x0312, identifier, packed((0x0003, self.vk if vk is None else vk)))

    def wake(self, hotkey=False):
        check(not self.window(self.OVERLAY), "唤醒前存在残留截图窗口")
        if hotkey:
            self.hotkey()
        else:
            # WM_COMMAND is the target action of the tray's Immediate Capture item.
            post(self.main, 0x0111, 1001)
        return wait_for(lambda: self.window(self.OVERLAY), "截图窗口")

    def settings(self):
        send(self.main, 0x0111, 1002)
        return wait_for(lambda: self.window(self.SETTINGS), "快捷键设置窗口")

    def cancel(self):
        overlay = self.window(self.OVERLAY)
        if overlay:
            edit = self.edit(overlay)
            key(edit or overlay, 0x1B)
            self.wait_closed(overlay)

    @staticmethod
    def wait_closed(window):
        wait_for(lambda: not w.IsWindow(window), "窗口销毁")

    @staticmethod
    def button(overlay, action):
        point = send(overlay, 0x8000 + 210, int(action))
        check(point not in (0, -1), f"未找到按钮 {action.name}")
        return unpacked(point)

    def tool(self, overlay, action):
        click(overlay, self.button(overlay, action))

    @staticmethod
    def count(overlay, expected):
        actual = send(overlay, 0x8000 + 212)
        check(actual == expected, f"框数{actual}，预期{expected}")
        return actual

    @staticmethod
    def label(overlay, index):
        point = send(overlay, 0x8000 + 211, index)
        check(point not in (0, -1), f"未找到标签 {index}")
        return unpacked(point)

    @staticmethod
    def edit(overlay):
        return next((child for child in children_of(overlay) if hwnd_class(child).casefold() == "edit"), None)

    def edit_label(self, overlay, index):
        point = self.label(overlay, index)
        click(overlay, point)
        send(overlay, 0x0203, 1, packed(point))
        return wait_for(lambda: self.edit(overlay), "标签编辑控件")

    def input_note(self, overlay, note, *, commit=True):
        edit = wait_for(lambda: self.edit(overlay), "说明输入控件")
        buffer = C.create_unicode_buffer(note)
        check(send(edit, 0x000C, 0, C.addressof(buffer)) == 1, "编辑控件拒绝设置输入文字")
        if commit:
            click(overlay, (1110, 475))
            wait_for(lambda: not self.edit(overlay), "提交后的编辑控件销毁")

    def right_click(self, overlay, point):
        send(overlay, 0x0204, 2, packed(point))
        send(overlay, 0x0205, 0, packed(point))
