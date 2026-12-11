"""Exercise TuZhu language preferences and save PNGs from the actual Release."""

import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import platform
from uuid import uuid4
import winreg

from driver import Action, App, check, children_of, key, packed, post, send, wait_for
from fixture import ADD_BLANK, ADD_REFERENCE_BOXES, DESIGN_BOXES, HEIGHT, Surface, WIDTH
from isolation import isolated_desktop, start_process
from run import KEY_ROOT, ROOT, Suite, close_app, control, control_text, read_key
import win32 as w


FOLLOW, CHINESE, ENGLISH = 0, 1, 2
UI, ANNOTATION = "UiLanguage", "AnnotationLanguage"
CHOICES = {UI: 1100, ANNOTATION: 1200}
OVERLAY_TITLE = {CHINESE: "截图标注", ENGLISH: "Screenshot annotation"}
SETTINGS_TEXT = {CHINESE: ("图注", "快捷键设置", "保存", "关闭"), ENGLISH: ("TuZhu", "Hotkey settings", "Save", "Close")}
MENU_TEXT = {
    CHINESE: ("立即截图", "快捷键设置", "登录时自动启动", "界面语言", "标注语言", "退出程序"),
    ENGLISH: ("Capture now", "Hotkey settings", "Start at sign-in", "Interface language", "Annotation language", "Exit"),
}
FOLLOW_TEXT = {
    CHINESE: ("跟随 Windows", "跟随界面"),
    ENGLISH: ("Follow Windows", "Follow interface"),
}
TRAY_CALLBACK = 0x8001
CONTEXT_MENU = 0x007B
MN_GETHMENU = 0x01E1
BY_POSITION = 0x0400
CHECKED = 0x0008
GetUserDefaultUILanguage = w.bind(w.KERNEL, "GetUserDefaultUILanguage", w.W.WORD)
GetMenuItemCount = w.bind(w.USER, "GetMenuItemCount", C.c_int, w.HANDLE)
GetMenuItemID = w.bind(w.USER, "GetMenuItemID", w.W.UINT, w.HANDLE, C.c_int)
GetMenuState = w.bind(w.USER, "GetMenuState", w.W.UINT, w.HANDLE, w.W.UINT, w.W.UINT)
GetMenuString = w.bind(w.USER, "GetMenuStringW", C.c_int, w.HANDLE, w.W.UINT, w.W.LPWSTR, C.c_int, w.W.UINT)
GetSubMenu = w.bind(w.USER, "GetSubMenu", w.HANDLE, w.HANDLE, C.c_int)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def menu_items(menu):
    count = GetMenuItemCount(menu)
    check(count > 0, f"原生菜单项数量为 {count}")
    items = []
    for position in range(count):
        label = C.create_unicode_buffer(100)
        GetMenuString(menu, position, label, len(label), BY_POSITION)
        if not label.value:
            continue
        submenu = GetSubMenu(menu, position)
        item = {"文字": label.value}
        if submenu:
            item["选项"] = menu_items(submenu)
        else:
            item["命令"] = GetMenuItemID(menu, position)
            item["选中"] = bool(GetMenuState(menu, position, BY_POSITION) & CHECKED)
        items.append(item)
    return items


class LanguageSuite(Suite):
    def __init__(self, app, surface, executable, evidence, profile, path, env):
        super().__init__(app, surface, executable, None, profile, path, env)
        self.output = evidence
        self.independent_pngs = None

    def choose(self, setting, choice):
        self.app.command(CHOICES[setting] + choice)
        value = read_key(self.reg_path, setting)
        check(value == (choice, winreg.REG_DWORD), f"{setting} 写入 {value!r}，预期 {choice}（REG_DWORD）")

    def settings_text(self, language):
        settings = self.app.settings()
        try:
            caption, heading, save, close = SETTINGS_TEXT[language]
            actual = (control_text(settings), control_text(control(settings, 1)), control_text(control(settings, 2)))
            check(actual == (caption, save, close), f"设置的标题、保存和关闭文案为 {actual!r}")
            child_text = [control_text(child) for child in children_of(settings)]
            check(heading in child_text, f"设置窗内部标题为 {child_text!r}")
            return actual
        finally:
            send(settings, 0x0111, 2)
            self.app.wait_closed(settings)

    def tray(self, language, ui_choice, annotation_choice):
        post(self.app.main, TRAY_CALLBACK, packed((100, 100)), CONTEXT_MENU)
        popup = wait_for(lambda: self.app.window("#32768"), "TuZhu 的原生托盘菜单")
        try:
            menu = send(popup, MN_GETHMENU)
            items = menu_items(menu)
            check(tuple(item["文字"] for item in items) == MENU_TEXT[language], f"托盘菜单为 {items!r}")
            commands = [item["命令"] for item in items if "命令" in item]
            check(commands == [1001, 1002, 1003, 1004], f"托盘原有命令变为 {commands!r}")
            for item, setting, choice, follow in zip(items[3:5], CHOICES, (ui_choice, annotation_choice), FOLLOW_TEXT[language]):
                expected = [{"文字": label, "命令": CHOICES[setting] + index, "选中": index == choice}
                            for index, label in enumerate((follow, "简体中文", "English"))]
                check(item.get("选项") == expected, f"{setting} 的菜单文案、命令或状态为 {item!r}")
            return items
        finally:
            key(popup, 0x1B)
            self.app.wait_closed(popup)

    def overlay_title(self, overlay, language):
        actual = control_text(overlay)
        check(actual == OVERLAY_TITLE[language], f"截图窗口标题为 {actual!r}")
        return actual

    def small_image(self, language):
        overlay = self.select()
        self.overlay_title(overlay, language)
        self.box(overlay, DESIGN_BOXES[0], 1)
        note = "保留 Open 入口"
        self.app.edit_label(overlay, 0)
        self.app.input_note(overlay, note)
        edited = self.app.edit_label(overlay, 0)
        check(control_text(edited) == note, "保存并重开后，混合语言说明发生变化")
        pixels, _, _ = self.finish(overlay)
        self.outline(pixels, DESIGN_BOXES[0])
        return self.surface.snapshot()[2]

    def default_and_tray(self):
        ui_language = GetUserDefaultUILanguage()
        language = CHINESE if (ui_language & 0x3FF) == 4 else ENGLISH
        check(read_key(self.reg_path, UI) is None and read_key(self.reg_path, ANNOTATION) is None,
              "首次启动的测试 profile 已有显式语言设置")
        first_settings = self.settings_text(language)
        first_menu = self.tray(language, FOLLOW, FOLLOW)
        first_image = self.small_image(language)
        self.choose(UI, language)
        self.choose(ANNOTATION, language)
        check(self.small_image(language) == first_image, "首次默认成图与显式设置为同语言的成图不同")
        self.choose(UI, CHINESE)
        self.choose(ANNOTATION, ENGLISH)
        chinese_menu = self.tray(CHINESE, CHINESE, ENGLISH)
        self.choose(UI, ENGLISH)
        self.choose(ANNOTATION, CHINESE)
        english_menu = self.tray(ENGLISH, ENGLISH, CHINESE)
        return {"Windows UI LANGID": f"0x{ui_language:04X}", "首次打开设置": first_settings,
                "初始菜单": first_menu, "显式中文菜单": chinese_menu, "显式英文菜单": english_menu,
                "首次默认与同语言显式配置 PNG SHA-256": digest(first_image)}

    def independent(self):
        self.choose(UI, CHINESE)
        self.choose(ANNOTATION, CHINESE)
        zh_settings = self.settings_text(CHINESE)
        zh_png = self.small_image(CHINESE)
        self.choose(ANNOTATION, ENGLISH)
        split_english = self.small_image(CHINESE)
        check(self.settings_text(CHINESE) == zh_settings, "切换标注语言改动了设置窗语言")
        check(split_english != zh_png, "切换标注语言后成图字节相同")
        self.choose(UI, ENGLISH)
        en_settings = self.settings_text(ENGLISH)
        en_png = self.small_image(ENGLISH)
        check(en_png == split_english, "保持英文标注，仅切换界面语言却改动了成图")
        self.choose(ANNOTATION, CHINESE)
        split_chinese = self.small_image(ENGLISH)
        check(split_chinese == zh_png, "保持中文标注，英文界面下成图与中文界面下的成图不同")
        check(self.settings_text(ENGLISH) == en_settings, "切换标注语言改动了设置窗语言")
        self.choose(ANNOTATION, FOLLOW)
        check(self.small_image(ENGLISH) == en_png, "跟随模式的成图与显式英文成图不同")
        self.choose(UI, CHINESE)
        check(self.small_image(CHINESE) == zh_png, "切换界面后跟随模式的成图与显式中文成图不同")
        self.independent_pngs = {CHINESE: zh_png, ENGLISH: en_png}
        return {"中文界面标题和按钮": zh_settings, "英文界面标题和按钮": en_settings,
                "各语言成图 SHA-256": {"中文": digest(zh_png), "English": digest(en_png)},
                "跨界面比较": "两种标注各自的 PNG 在两种界面下逐字节相同，输入“保留 Open 入口”保持原样"}

    def english_tools(self):
        self.choose(UI, ENGLISH)
        self.choose(ANNOTATION, ENGLISH)
        overlay = self.select()
        self.overlay_title(overlay, ENGLISH)
        actions = (Action.DESIGN, Action.REFERENCE, Action.DELETE, Action.MOVE, Action.ADD, Action.UNDO, Action.FINISH)
        points = {action.name: self.app.button(overlay, action) for action in actions}
        check(len(set(points.values())) == len(actions), "英文工具按钮位置有重叠")
        check(all(0 < x < WIDTH and 0 < y < HEIGHT for x, y in points.values()), f"英文工具按钮超出窗口 {points!r}")
        self.app.tool(overlay, Action.ADD)
        mode_points = {action.name: self.app.button(overlay, action) for action in (Action.BLANK_ADD, Action.REFERENCE_ADD)}
        check(len(set(mode_points.values())) == 2 and all(0 < x < WIDTH and 0 < y < HEIGHT for x, y in mode_points.values()),
              f"英文增加子模式位置重叠或超出窗口 {mode_points!r}")
        self.app.tool(overlay, Action.BLANK_ADD)
        self.box(overlay, ADD_BLANK, 1)
        self.app.input_note(overlay, "Add a search box.")
        self.app.tool(overlay, Action.UNDO)
        self.app.count(overlay, 1)
        self.app.tool(overlay, Action.UNDO)
        self.app.count(overlay, 0)
        self.app.tool(overlay, Action.REFERENCE_ADD)
        self.box(overlay, ADD_REFERENCE_BOXES[0], 1)
        self.box(overlay, ADD_REFERENCE_BOXES[1], 2)
        drag_target = self.app.label(overlay, 1)
        check(0 < drag_target[0] < WIDTH and 0 < drag_target[1] < HEIGHT, f"增加的标签位置 {drag_target!r}")
        self.app.edit_label(overlay, 1)
        self.app.input_note(overlay, "Save as", commit=False)
        pixels, dib_size, png_size = self.finish(overlay, compare_formats=True)
        for box in ADD_REFERENCE_BOXES:
            self.outline(pixels, box)
        return {"主工具栏按钮": points, "增加子模式按钮": mode_points, "CF_DIB bytes": dib_size, "PNG bytes": png_size}

    def sample(self, language, scenario):
        english = language == ENGLISH
        self.choose(UI, language)
        self.choose(ANNOTATION, language)
        self.surface.set_source(english=english)
        if scenario == "mixed":
            notes = {"font_note": "Set font size to 24 px", "search_note": "Add a search box. Placeholder: ‘Search projects’."} if english else {}
            actual = self.mixed(**notes)
        else:
            actual = self.references(stable_positions=not english)
        _, dib, png = self.surface.snapshot()
        name = f"{scenario}-{'en' if english else 'zh-CN'}.png"
        if self.output:
            (self.output / name).write_bytes(png)
        return {"用例读数": actual, "文件": name, "PNG SHA-256": digest(png), "CF_DIB bytes": len(dib), "PNG bytes": len(png)}

    def prepare_restart(self):
        self.choose(UI, ENGLISH)
        self.choose(ANNOTATION, CHINESE)
        self.surface.set_source(english=True)
        before = self.small_image(ENGLISH)
        pid = self.app.process.dwProcessId
        close_app(self.app)
        return {"退出进程": pid, "PNG SHA-256": digest(before)}, before

    def restart(self, before):
        check(read_key(self.reg_path, UI) == (ENGLISH, winreg.REG_DWORD), "重启后缺少独立的英文界面配置")
        check(read_key(self.reg_path, ANNOTATION) == (CHINESE, winreg.REG_DWORD), "重启后缺少独立的中文标注配置")
        settings = self.settings_text(ENGLISH)
        menu = self.tray(ENGLISH, ENGLISH, CHINESE)
        after = self.small_image(ENGLISH)
        check(after == before, "重启前后成图不同")
        if self.independent_pngs is not None:
            check(after == self.independent_pngs[CHINESE], "重启后成图与此前独立验证的中文成图不同")
        return {"重启进程": self.app.process.dwProcessId, "重启设置": settings, "重启菜单": menu,
                "重启前后 PNG SHA-256": digest(after)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "dist" / "ImgLabel.exe")
    parser.add_argument("--evidence", type=Path, help="Write language results and four sample PNGs to this directory")
    args = parser.parse_args()
    executable = args.exe.resolve(strict=True)
    evidence = args.evidence.resolve() if args.evidence else None
    if evidence:
        evidence.mkdir(parents=True, exist_ok=True)
    w.SetProcessDpiAwarenessContext(C.c_void_p(-4))
    profile = "languages" + uuid4().hex
    env = dict(os.environ, IMGLABEL_TEST_PROFILE=profile, IMGLABEL_TEST_SURFACE="1")
    metadata = {"Windows": platform.version(), "Release SHA-256": digest(executable.read_bytes()),
                "Primary DPI": w.GetDpiForSystem(), "剪贴板序号前": w.GetClipboardSequenceNumber()}
    results = []
    try:
        with isolated_desktop(private_station=False) as (path, desktop, _):
            surface = Surface(profile, english=True)
            try:
                with start_process([executable], path, env) as process:
                    suite = LanguageSuite(App(desktop, process), surface, executable, evidence, profile, path, env)
                    results = suite.results
                    suite.attempt("默认跟随与托盘", "界面默认跟随 Windows，标注默认跟随界面，托盘显示并勾选实际配置",
                                  "读取全新配置的实际菜单，切换中英并核对原生菜单项及选中状态",
                                  suite.default_and_tray, cleanup=True)
                    suite.attempt("两种语言独立切换", "界面与标注语言可独立切换，显式标注保留自身语言，用户说明保持原样",
                                  "在同一合成原图及相同笔迹下依次切换界面与标注，验证 PNG 字节及用户输入",
                                  suite.independent, cleanup=True)
                    suite.attempt("英文工具栏", "英文界面可操作工具栏及增加子模式，两种图像格式像素一致",
                                  "查询按钮位置，点击增加子模式，撤销、编辑及完成，逐像素对比 PNG 和 CF_DIB",
                                  suite.english_tools, cleanup=True)
                    for language, scenario in ((ENGLISH, "mixed"), (ENGLISH, "references"), (CHINESE, "mixed"), (CHINESE, "references")):
                        suite.attempt(f"{'英文' if language == ENGLISH else '中文'}成图 · {scenario}",
                                      "可在指定语言下完成场景，成图含标注框且保留框内原始像素",
                                      "操作工具按钮并框选合成界面，验证框内像素与生成 PNG",
                                      lambda language=language, scenario=scenario: suite.sample(language, scenario), cleanup=True)

                    before = []

                    def prepare_restart():
                        report, png = suite.prepare_restart()
                        before.append(png)
                        return report

                    suite.attempt("重启前状态", "可保存英文界面与中文标注的组合并完成成图",
                                  "设置英文界面及中文标注并退出进程",
                                  prepare_restart)
                    close_app(suite.app)
                if before:
                    with start_process([executable], path, env) as process:
                        suite.app = App(desktop, process)
                        suite.attempt("重启后状态", "重启恢复界面和标注语言，原生菜单选中状态和成图与重启前一致",
                                      "用同一隔离配置启动新进程，核对原生设置、托盘及 PNG",
                                      lambda: suite.restart(before[0]), cleanup=True)
                        close_app(suite.app)
                else:
                    suite.result("重启后状态", "重启恢复界面和标注语言，成图与重启前一致", "以切换后成图为基线重启",
                                 "重启前用例未取得成图基线，需先解决该用例", "BLOCKED")
            finally:
                surface.close()
    finally:
        try:
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, KEY_ROOT + "\\" + profile)
        except FileNotFoundError:
            pass
        metadata["剪贴板序号后"] = w.GetClipboardSequenceNumber()
        if evidence:
            report = {"环境": metadata, "结果": results}
            (evidence / "language-results.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return int(any(item["结论"] != "PASS" for item in results))


if __name__ == "__main__":
    raise SystemExit(main())
