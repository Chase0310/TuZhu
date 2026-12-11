#pragma once

#include <cstdint>
#ifdef _WIN32
#include <windows.h>
#endif

namespace imglable {

enum class Language { SimplifiedChinese, English };
enum class LanguagePreference : std::uint32_t { Follow = 0, SimplifiedChinese = 1, English = 2 };

inline constexpr LanguagePreference languagePreference(std::uint32_t value) {
    return value <= static_cast<std::uint32_t>(LanguagePreference::English)
        ? static_cast<LanguagePreference>(value) : LanguagePreference::Follow;
}

#ifdef _WIN32
inline constexpr Language windowsLanguage(LANGID uiLanguage) {
    return PRIMARYLANGID(uiLanguage) == LANG_CHINESE ? Language::SimplifiedChinese : Language::English;
}
#endif

inline constexpr Language resolveLanguage(LanguagePreference preference, Language fallback) {
    switch (preference) {
    case LanguagePreference::SimplifiedChinese: return Language::SimplifiedChinese;
    case LanguagePreference::English: return Language::English;
    case LanguagePreference::Follow: return fallback;
    }
    return fallback;
}

inline constexpr const wchar_t* fontFamily(Language language) {
    return language == Language::SimplifiedChinese ? L"Microsoft YaHei UI" : L"Segoe UI";
}

inline constexpr const wchar_t* localeName(Language language) {
    return language == Language::SimplifiedChinese ? L"zh-CN" : L"en-US";
}

struct LocalizedText {
    const wchar_t* chinese = nullptr;
    const wchar_t* english = nullptr;

    constexpr explicit operator bool() const { return chinese != nullptr; }
    constexpr const wchar_t* in(Language language) const {
        return language == Language::SimplifiedChinese ? chinese : english;
    }
};

namespace strings {

inline constexpr LocalizedText AppName{L"图注", L"TuZhu"};
inline constexpr LocalizedText CaptureNow{L"立即截图", L"Capture now"};
inline constexpr LocalizedText HotkeySettings{L"快捷键设置", L"Hotkey settings"};
inline constexpr LocalizedText StartAtSignIn{L"登录时自动启动", L"Start at sign-in"};
inline constexpr LocalizedText Exit{L"退出程序", L"Exit"};
inline constexpr LocalizedText InterfaceLanguage{L"界面语言", L"Interface language"};
inline constexpr LocalizedText AnnotationLanguage{L"标注语言", L"Annotation language"};
inline constexpr LocalizedText FollowWindows{L"跟随 Windows", L"Follow Windows"};
inline constexpr LocalizedText FollowInterface{L"跟随界面", L"Follow interface"};
inline constexpr LocalizedText SettingsDescription{
    L"在任意应用中按下组合键，开始截图。", L"Press the keyboard shortcut in any app to take a screenshot."};
inline constexpr LocalizedText CaptureHotkey{L"截图快捷键", L"Screenshot shortcut"};
inline constexpr LocalizedText Save{L"保存", L"Save"};
inline constexpr LocalizedText Close{L"关闭", L"Close"};
inline constexpr LocalizedText PressHotkey{L"请按下新的组合键…", L"Press a new shortcut…"};
inline constexpr LocalizedText RecordingHint{
    L"请同时按下修饰键和主键。按 Esc 可取消录入。", L"Press a modifier and a main key together. Press Esc to cancel."};
inline constexpr LocalizedText RecordAgain{L"点击组合键可重新录入。", L"Click the shortcut to record it again."};
inline constexpr LocalizedText InvalidRecordedKey{
    L"请选择含 Ctrl、Alt、Shift 或 Win 的组合键。Esc 和 F12 不可用。",
    L"Use a shortcut with Ctrl, Alt, Shift, or Win. Esc and F12 are unavailable."};
inline constexpr LocalizedText HotkeyEnabled{
    L"此组合键已启用。点击可重新录入。", L"This shortcut is active. Click it to record it again."};
inline constexpr LocalizedText SaveToApply{L"点击保存后生效。", L"Click Save to apply the shortcut."};
inline constexpr LocalizedText CurrentHotkeyUnavailable{
    L"当前组合键不可用。请重新录入，或从托盘立即截图。",
    L"This shortcut is unavailable. Record a new one or choose Capture now from the tray menu."};
inline constexpr LocalizedText HotkeySaved{
    L"已保存。当前组合键已启用。", L"Saved. The shortcut is now active."};
inline constexpr LocalizedText InvalidHotkey{
    L"请选择有效的截图组合键。", L"Choose a valid screenshot shortcut."};
inline constexpr LocalizedText HotkeyTaken{
    L"此组合键已被占用，请尝试其他组合键。", L"This shortcut is already in use. Try a different one."};
inline constexpr LocalizedText HotkeyRegistrationFailed{
    L"此组合键无法注册，请尝试其他组合键。", L"This shortcut could not be registered. Try a different one."};
inline constexpr LocalizedText SettingsSaveFailed{
    L"无法保存设置，请重试。", L"Could not save the settings. Try again."};
inline constexpr LocalizedText HotkeyUnavailableTitle{
    L"图注快捷键不可用", L"TuZhu shortcut unavailable"};
inline constexpr LocalizedText HotkeyUnavailableWarning{
    L"请在托盘的快捷键设置中重新选键。也可从托盘立即截图。",
    L"Choose a new shortcut in Hotkey settings or choose Capture now from the tray menu."};
inline constexpr LocalizedText HotkeyUnavailable{L"快捷键不可用", L"Shortcut unavailable"};
inline constexpr LocalizedText CaptureFailedTitle{
    L"图注无法截取当前桌面", L"TuZhu could not capture the desktop"};
inline constexpr LocalizedText CaptureFailed{
    L"请确认当前桌面可用，再试一次。", L"Make sure the current desktop is available and try again."};
inline constexpr LocalizedText StartAtSignInFailed{
    L"无法更新登录时自动启动设置。", L"Could not update the start at sign-in setting."};
inline constexpr LocalizedText ScreenshotAnnotation{L"截图标注", L"Screenshot annotation"};

inline constexpr LocalizedText DesignMismatch{L"设计不符", L"Design mismatch"};
inline constexpr LocalizedText ReferenceTool{L"参照修改", L"Match reference"};
inline constexpr LocalizedText Delete{L"删除", L"Delete"};
inline constexpr LocalizedText Move{L"移动", L"Move"};
inline constexpr LocalizedText Add{L"增加", L"Add"};
inline constexpr LocalizedText Undo{L"撤销", L"Undo"};
inline constexpr LocalizedText Finish{L"完成", L"Finish"};
inline constexpr LocalizedText BlankAdd{L"凭空增加", L"Add from scratch"};
inline constexpr LocalizedText ReferenceAdd{L"参照增加", L"Add from reference"};
inline constexpr LocalizedText ReferenceKeep{L"参照，保持不变", L"Reference (keep as is)"};
inline constexpr LocalizedText Modify{L"待修改", L"Modify"};
inline constexpr LocalizedText MoveSource{L"原位置", L"Original position"};
inline constexpr LocalizedText MoveTarget{L"移到这里", L"Move here"};
inline constexpr LocalizedText AddTarget{L"在此增加", L"Add here"};
inline constexpr LocalizedText ReferenceMarker{L"参照", L"Reference"};

inline constexpr LocalizedText MissingNote{
    L"双击「在此增加」标签，说明增加什么，或撤销。",
    L"Double-click the new annotation's label to describe what to add, or choose Undo."};
inline constexpr LocalizedText MissingNoteEnglishLabel{
    L"双击新增区域的标签，说明增加什么，或撤销。", MissingNote.english};
inline constexpr LocalizedText SelectMismatch{
    L"框选与设计不符的区域。", L"Draw a box around the area that differs from the design."};
inline constexpr LocalizedText SelectReference{
    L"先框选参照对象。", L"First, draw a box around the reference item."};
inline constexpr LocalizedText SelectModifyTarget{
    L"框选至少一个待修改对象，或撤销。", L"Draw a box around at least one item to modify, or choose Undo."};
inline constexpr LocalizedText CompleteReferenceGroup{
    L"继续框选待修改对象，或右键结束本组。", L"Box more items to modify, or right-click to finish this group."};
inline constexpr LocalizedText SelectDelete{
    L"框选要删除的对象。", L"Draw a box around the item to delete."};
inline constexpr LocalizedText SelectMoveTarget{
    L"框选移动目标，或撤销。", L"Box the destination, or choose Undo."};
inline constexpr LocalizedText SelectMoveSource{
    L"先框选要移动的对象。", L"First, draw a box around the item to move."};
inline constexpr LocalizedText SelectBlankAddTarget{
    L"框选新增区域，再说明增加什么。", L"Box the new area, then describe what to add."};
inline constexpr LocalizedText SelectReferenceAddTarget{
    L"框选新增区域，或撤销。", L"Box the new area, or choose Undo."};
inline constexpr LocalizedText SelectAddReference{
    L"先框选已有的参照对象。", L"First, draw a box around the existing reference item."};
inline constexpr LocalizedText LabelLayoutProblem{
    L"请拖开重叠标签、缩短说明或撤销，确保文字完整显示。",
    L"Move overlapping labels apart, shorten the notes, or choose Undo so all the text fits."};
inline constexpr LocalizedText ComposeFailed{
    L"无法合成截图。请重试，或按 Esc 退出。", L"Could not create the annotated image. Try again or press Esc to exit."};
inline constexpr LocalizedText ClipboardFailed{
    L"无法写入剪贴板。请再次点击完成，或按 Esc 退出。",
    L"Could not copy to the clipboard. Click Finish again or press Esc to exit."};
inline constexpr LocalizedText EditorFailed{
    L"无法打开文字输入框。请重试。", L"Could not open the note editor. Try again."};
inline constexpr LocalizedText OverlayDisplayFailed{
    L"无法显示截图标注，按 Esc 退出后重试。", L"Could not display the screenshot annotations. Press Esc to exit and try again."};

}  // namespace strings
}  // namespace imglable
