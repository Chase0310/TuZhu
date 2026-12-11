#include <windows.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

#include "overlay.h"

namespace {

using imglable::Language;
using imglable::LanguagePreference;
using imglable::LocalizedText;
namespace strings = imglable::strings;

constexpr wchar_t kMainClass[] = L"ImgLabel.MainWindow";
constexpr wchar_t kSettingsClass[] = L"ImgLabel.HotkeySettings";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kHotkeyValue[] = L"Hotkey";
constexpr wchar_t kStartupInitialized[] = L"StartupInitialized";
constexpr wchar_t kUiLanguageValue[] = L"UiLanguage";
constexpr wchar_t kAnnotationLanguageValue[] = L"AnnotationLanguage";
constexpr wchar_t kHotkeyIdProperty[] = L"ImgLabel.HotkeyId";
constexpr wchar_t kResponseProperty[] = L"ImgLabel.ResponseUs";
constexpr wchar_t kTestSurfaceProperty[] = L"ImgLabel.TestSurface";
constexpr UINT kIconResource = 101;
constexpr UINT kTrayIcon = 1;
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kCaptureMessage = WM_APP + 2;
constexpr UINT kCaptureCommand = 1001;
constexpr UINT kSettingsCommand = 1002;
constexpr UINT kStartupCommand = 1003;
constexpr UINT kQuitCommand = 1004;
constexpr UINT kUiLanguageCommand = 1100;
constexpr UINT kAnnotationLanguageCommand = 1200;
constexpr UINT kLanguageChoiceCount = 3;
constexpr UINT kRecordButton = 2001;
constexpr UINT kModifiers = MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_WIN;
constexpr int kSettingsWidth = 428;
constexpr int kSettingsHeight = 287;
constexpr DWORD kSettingsStyle = WS_CAPTION | WS_SYSMENU;
constexpr DWORD kSettingsExStyle = WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT;
constexpr COLORREF kPage = RGB(244, 247, 251);
constexpr COLORREF kWhite = RGB(255, 255, 255);
constexpr COLORREF kInk = RGB(26, 39, 58);
constexpr COLORREF kMuted = RGB(73, 90, 111);
constexpr COLORREF kBorder = RGB(208, 220, 233);
constexpr COLORREF kBlue = RGB(26, 92, 179);
constexpr COLORREF kWarning = RGB(154, 41, 30);

struct Hotkey {
    UINT modifiers = MOD_CONTROL | MOD_ALT;
    UINT key = 'X';

    bool operator==(const Hotkey& other) const {
        return modifiers == other.modifiers && key == other.key;
    }
};

bool ModifierKey(UINT key) {
    return key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU ||
           (key >= VK_LSHIFT && key <= VK_RMENU) || key == VK_LWIN || key == VK_RWIN;
}

bool ValidHotkey(Hotkey hotkey) {
    return hotkey.modifiers && !(hotkey.modifiers & ~kModifiers) && hotkey.key > 0 &&
           hotkey.key < 0xff && hotkey.key != VK_ESCAPE && hotkey.key != VK_F12 &&
           !ModifierKey(hotkey.key);
}

UINT PressedModifiers() {
    const auto down = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
    return (down(VK_CONTROL) ? MOD_CONTROL : 0) | (down(VK_MENU) ? MOD_ALT : 0) |
           (down(VK_SHIFT) ? MOD_SHIFT : 0) | (down(VK_LWIN) || down(VK_RWIN) ? MOD_WIN : 0);
}

std::wstring HotkeyText(Hotkey hotkey) {
    std::wstring result;
    if (hotkey.modifiers & MOD_CONTROL) result += L"Ctrl + ";
    if (hotkey.modifiers & MOD_ALT) result += L"Alt + ";
    if (hotkey.modifiers & MOD_SHIFT) result += L"Shift + ";
    if (hotkey.modifiers & MOD_WIN) result += L"Win + ";
    if ((hotkey.key >= '0' && hotkey.key <= '9') || (hotkey.key >= 'A' && hotkey.key <= 'Z')) {
        result += static_cast<wchar_t>(hotkey.key);
        return result;
    }
    UINT scan = MapVirtualKeyW(hotkey.key, MAPVK_VK_TO_VSC_EX);
    LONG keyData = static_cast<LONG>((scan & 0xff) << 16);
    if (scan & 0xff00) keyData |= 1 << 24;
    wchar_t name[64]{};
    if (GetKeyNameTextW(keyData, name, static_cast<int>(std::size(name)))) {
        return result + name;
    }
    return result + std::to_wstring(hotkey.key);
}

std::wstring TestProfile() {
    const DWORD size = GetEnvironmentVariableW(L"IMGLABEL_TEST_PROFILE", nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(L"IMGLABEL_TEST_PROFILE", value.data(), size);
    if (!length || length >= size) return {};
    value.resize(length);

    CharLowerBuffW(value.data(), length);
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring profile;
    for (const wchar_t character : value) {
        if ((character >= L'a' && character <= L'z') || (character >= L'0' && character <= L'9') ||
            character == L'-' || character == L'_' || character == L'.') {
            profile += character;
        } else {
            const unsigned code = static_cast<unsigned>(character);
            profile += L'%';
            for (int shift = 12; shift >= 0; shift -= 4) profile += hex[(code >> shift) & 0xf];
        }
    }
    return profile;
}

std::wstring QuotedExecutable() {
    std::vector<wchar_t> path(512);
    while (path.size() < 65536) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!length) return {};
        if (length < path.size()) return L"\"" + std::wstring(path.data(), length) + L"\"";
        path.resize(path.size() * 2);
    }
    return {};
}

class Preferences {
public:
    explicit Preferences(const std::wstring& profile)
        : isolated_(!profile.empty()),
          settingsKey_(isolated_ ? L"Software\\ImgLabelTest\\" + profile : L"Software\\ImgLabel") {}

    bool Isolated() const { return isolated_; }

    Hotkey LoadHotkey() const {
        DWORD value{};
        if (!ReadDword(kHotkeyValue, value)) return {};
        const Hotkey loaded{HIWORD(value), LOWORD(value)};
        return ValidHotkey(loaded) ? loaded : Hotkey{};
    }

    bool SaveHotkey(Hotkey hotkey) const {
        return WriteDword(kHotkeyValue, MAKELONG(hotkey.key, hotkey.modifiers));
    }

    LanguagePreference LoadLanguage(const wchar_t* name) const {
        DWORD value{};
        return ReadDword(name, value) ? imglable::languagePreference(value) : LanguagePreference::Follow;
    }

    bool SaveLanguage(const wchar_t* name, LanguagePreference preference) const {
        return WriteDword(name, static_cast<DWORD>(preference));
    }

    void InitializeStartup() const {
        DWORD initialized{};
        const bool alreadyInitialized = ReadDword(kStartupInitialized, initialized) && initialized;
        if (StartupEnabled()) {
            RefreshStartupPath();
            if (!alreadyInitialized) WriteDword(kStartupInitialized, 1);
        } else if (!alreadyInitialized && WriteStartup(true)) {
            WriteDword(kStartupInitialized, 1);
        }
    }

    bool StartupEnabled() const {
        return RegGetValueW(HKEY_CURRENT_USER, StartupPath(), StartupValue(),
                            RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    }

    bool SetStartup(bool enabled) const {
        return WriteDword(kStartupInitialized, 1) && WriteStartup(enabled);
    }

private:
    const wchar_t* StartupPath() const { return isolated_ ? settingsKey_.c_str() : kRunKey; }
    const wchar_t* StartupValue() const { return isolated_ ? L"StartupCommand" : L"ImgLabel"; }

    bool ReadDword(const wchar_t* name, DWORD& value) const {
        DWORD size = sizeof(value);
        return RegGetValueW(HKEY_CURRENT_USER, settingsKey_.c_str(), name, RRF_RT_REG_DWORD,
                            nullptr, &value, &size) == ERROR_SUCCESS;
    }

    bool WriteDword(const wchar_t* name, DWORD value) const {
        return RegSetKeyValueW(HKEY_CURRENT_USER, settingsKey_.c_str(), name,
                               REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
    }

    void RefreshStartupPath() const {
        DWORD bytes{};
        if (RegGetValueW(HKEY_CURRENT_USER, StartupPath(), StartupValue(),
                         RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS || !bytes) return;
        std::wstring saved(bytes / sizeof(wchar_t), L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, StartupPath(), StartupValue(),
                         RRF_RT_REG_SZ, nullptr, saved.data(), &bytes) != ERROR_SUCCESS) return;
        saved.resize(lstrlenW(saved.c_str()));
        const std::wstring command = QuotedExecutable();
        const auto filename = command.rfind(L'\\');
        const auto savedFilename = saved.rfind(L'\\');
        if (command.empty() || saved.empty() || command.front() != saved.front() ||
            filename == std::wstring::npos || savedFilename == std::wstring::npos) return;
        if (lstrcmpiW(command.c_str(), saved.c_str()) != 0 &&
            lstrcmpiW(command.c_str() + filename, saved.c_str() + savedFilename) == 0) {
            StoreStartupCommand(command);
        }
    }

    bool WriteStartup(bool enabled) const {
        if (!enabled) {
            const LSTATUS result = RegDeleteKeyValueW(HKEY_CURRENT_USER, StartupPath(), StartupValue());
            return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
        }
        return StoreStartupCommand(QuotedExecutable());
    }

    bool StoreStartupCommand(const std::wstring& command) const {
        return !command.empty() && RegSetKeyValueW(
            HKEY_CURRENT_USER, StartupPath(), StartupValue(), REG_SZ, command.c_str(),
            static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }

    bool isolated_;
    std::wstring settingsKey_;
};

class App;

class SettingsWindow {
public:
    explicit SettingsWindow(App& app) : app_(app) {}
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    void Show(HWND owner, HINSTANCE instance);
    void RefreshLanguage();
    HWND Handle() const { return window_; }
    bool HandleRegisteredHotkey(Hotkey hotkey);

private:
    static LRESULT CALLBACK RecordProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT OnMessage(UINT, WPARAM, LPARAM);
    bool CreateControls();
    void Layout();
    RECT Bounds() const;
    void UpdateControls(LocalizedText message, bool error);
    void BeginRecording();
    void EndRecording();
    void Record(Hotkey hotkey);
    void DrawButton(const DRAWITEMSTRUCT& item) const;
    void Paint() const;
    int Scale(int value) const { return MulDiv(value, dpi_, USER_DEFAULT_SCREEN_DPI); }

    App& app_;
    HWND window_{};
    HWND title_{};
    HWND description_{};
    HWND keyLabel_{};
    HWND record_{};
    HWND status_{};
    HWND save_{};
    HWND close_{};
    WNDPROC recordProc_{};
    HFONT titleFont_{};
    HFONT uiFont_{};
    HFONT keyFont_{};
    HBRUSH pageBrush_{};
    HBRUSH cardBrush_{};
    Hotkey pending_;
    LocalizedText statusText_;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
    int descriptionExtra_ = 0;
    int statusExtra_ = 0;
    bool recording_ = false;
    bool error_ = false;
};

class App {
public:
    App(HINSTANCE instance, const std::wstring& profile)
        : instance_(instance), preferences_(profile), hotkey_(preferences_.LoadHotkey()),
          uiPreference_(preferences_.LoadLanguage(kUiLanguageValue)),
          annotationPreference_(preferences_.LoadLanguage(kAnnotationLanguageValue)), settings_(*this) {}

    bool Initialize();
    int Run();
    Hotkey CurrentHotkey() const { return hotkey_; }
    bool HotkeyRegistered() const { return hotkeyId_ != 0; }
    LocalizedText UpdateHotkey(Hotkey hotkey);
    Language UiLanguage() const {
        return imglable::resolveLanguage(uiPreference_, imglable::windowsLanguage(GetUserDefaultUILanguage()));
    }
    const wchar_t* Text(LocalizedText label) const { return label.in(UiLanguage()); }

private:
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT OnMessage(UINT, WPARAM, LPARAM);
    void Capture();
    void AddTray();
    void UpdateTray();
    void NotifyWarning(const wchar_t* title, const wchar_t* message, DWORD flags = 0,
                       UINT command = 0);
    void ShowTrayMenu(POINT position);
    void SetLanguage(bool annotation, LanguagePreference preference);
    void Command(UINT command);
    void PublishHotkeyId() const;
    NOTIFYICONDATAW TrayData() const;

    HINSTANCE instance_;
    Preferences preferences_;
    Hotkey hotkey_;
    LanguagePreference uiPreference_;
    LanguagePreference annotationPreference_;
    SettingsWindow settings_;
    HWND window_{};
    HICON icon_{};
    UINT taskbarCreated_{};
    UINT balloonCommand_{};
    int hotkeyId_{};
    bool trayAdded_ = false;
    bool modernTray_ = false;
};

RECT SettingsWindow::Bounds() const {
    RECT bounds{0, 0, Scale(kSettingsWidth), Scale(kSettingsHeight) + descriptionExtra_ + statusExtra_};
    AdjustWindowRectExForDpi(&bounds, kSettingsStyle, FALSE, kSettingsExStyle, dpi_);
    return bounds;
}

HFONT SettingsFont(int points, UINT dpi, LONG weight, Language language) {
    return CreateFontW(-MulDiv(points, dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH, imglable::fontFamily(language));
}

void FillRounded(HDC target, RECT bounds, int radius, COLORREF background, COLORREF border) {
    HBRUSH brush = CreateSolidBrush(background);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    if (brush && pen) {
        const HGDIOBJ previousBrush = SelectObject(target, brush);
        const HGDIOBJ previousPen = SelectObject(target, pen);
        RoundRect(target, bounds.left, bounds.top, bounds.right, bounds.bottom, radius, radius);
        SelectObject(target, previousPen);
        SelectObject(target, previousBrush);
    }
    if (pen) DeleteObject(pen);
    if (brush) DeleteObject(brush);
}

void SettingsWindow::Show(HWND owner, HINSTANCE instance) {
    if (window_) {
        ShowWindow(window_, SW_RESTORE);
        SetForegroundWindow(window_);
        return;
    }
    pending_ = app_.CurrentHotkey();
    POINT point{};
    GetCursorPos(&point);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY), &monitor);

    // Placing the hidden window on the target monitor gives it the correct starting DPI.
    HWND created = CreateWindowExW(kSettingsExStyle, kSettingsClass, app_.Text(strings::AppName), kSettingsStyle,
                                   monitor.rcWork.left, monitor.rcWork.top, 1, 1, owner, nullptr,
                                   instance, this);
    if (!created) return;
    const RECT bounds = Bounds();
    const LONG width = bounds.right - bounds.left;
    const LONG height = bounds.bottom - bounds.top;
    const LONG x = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2;
    const LONG y = monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2;
    SetWindowPos(created, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(created, SW_SHOW);
    SetForegroundWindow(created);
    SetFocus(record_);
}

bool SettingsWindow::CreateControls() {
    const auto create = [&](const wchar_t* type, const wchar_t* label, DWORD style, UINT id = 0) {
        return CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
                               window_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window_, GWLP_HINSTANCE)),
                               nullptr);
    };
    title_ = create(L"STATIC", app_.Text(strings::HotkeySettings), SS_LEFT);
    description_ = create(L"STATIC", app_.Text(strings::SettingsDescription), SS_LEFT);
    keyLabel_ = create(L"STATIC", app_.Text(strings::CaptureHotkey), SS_LEFT);
    record_ = create(L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, kRecordButton);
    status_ = create(L"STATIC", L"", SS_LEFT);
    save_ = create(L"BUTTON", app_.Text(strings::Save), WS_TABSTOP | BS_OWNERDRAW, IDOK);
    close_ = create(L"BUTTON", app_.Text(strings::Close), WS_TABSTOP | BS_OWNERDRAW, IDCANCEL);
    if (!title_ || !description_ || !keyLabel_ || !record_ || !status_ || !save_ || !close_) return false;
    SetWindowLongPtrW(record_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    recordProc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(record_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(RecordProc)));
    return recordProc_ != nullptr;
}

void SettingsWindow::Layout() {
    const auto font = [&](HWND item, HFONT face) {
        SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(face), TRUE);
    };
    const Language language = app_.UiLanguage();
    const HFONT titleFont = SettingsFont(19, dpi_, FW_SEMIBOLD, language);
    const HFONT uiFont = SettingsFont(10, dpi_, FW_NORMAL, language);
    const HFONT keyFont = SettingsFont(12, dpi_, FW_SEMIBOLD, language);
    font(title_, titleFont);
    font(description_, uiFont);
    font(keyLabel_, uiFont);
    font(record_, keyFont);
    font(status_, uiFont);
    font(close_, uiFont);
    font(save_, uiFont);
    if (titleFont_) DeleteObject(titleFont_);
    if (uiFont_) DeleteObject(uiFont_);
    if (keyFont_) DeleteObject(keyFont_);
    titleFont_ = titleFont;
    uiFont_ = uiFont;
    keyFont_ = keyFont;

    descriptionExtra_ = statusExtra_ = 0;
    if (HDC dc = GetDC(window_)) {
        const auto previous = SelectObject(dc, uiFont_);
        const auto height = [&](LocalizedText label, int width) {
            RECT size{0, 0, Scale(width), 0};
            DrawTextW(dc, label.in(language), -1, &size, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            return static_cast<int>(size.bottom) + Scale(2);
        };
        descriptionExtra_ = std::max(0, height(strings::SettingsDescription, 376) - Scale(22));
        for (auto message : {strings::RecordingHint, strings::RecordAgain, strings::InvalidRecordedKey,
                             strings::HotkeyEnabled, strings::SaveToApply, strings::CurrentHotkeyUnavailable,
                             strings::HotkeySaved, strings::InvalidHotkey, strings::HotkeyTaken,
                             strings::HotkeyRegistrationFailed, strings::SettingsSaveFailed}) {
            statusExtra_ = std::max(statusExtra_, height(message, 374) - Scale(41));
        }
        SelectObject(dc, previous);
        ReleaseDC(window_, dc);
    }
    const auto move = [&](HWND item, int left, int top, int width, int height,
                          int offset = 0, int extraHeight = 0) {
        MoveWindow(item, Scale(left), Scale(top) + offset, Scale(width), Scale(height) + extraHeight, TRUE);
    };
    move(title_, 25, 20, 376, 33);
    move(description_, 26, 60, 376, 22, 0, descriptionExtra_);
    move(keyLabel_, 45, 108, 338, 21, descriptionExtra_);
    move(record_, 44, 134, 340, 41, descriptionExtra_);
    move(status_, 27, 196, 374, 41, descriptionExtra_, statusExtra_);
    move(close_, 221, 242, 83, 34, descriptionExtra_ + statusExtra_);
    move(save_, 314, 242, 88, 34, descriptionExtra_ + statusExtra_);
    InvalidateRect(window_, nullptr, TRUE);
}

void SettingsWindow::RefreshLanguage() {
    if (!window_) return;
    SetWindowTextW(window_, app_.Text(strings::AppName));
    SetWindowTextW(title_, app_.Text(strings::HotkeySettings));
    SetWindowTextW(description_, app_.Text(strings::SettingsDescription));
    SetWindowTextW(keyLabel_, app_.Text(strings::CaptureHotkey));
    SetWindowTextW(save_, app_.Text(strings::Save));
    SetWindowTextW(close_, app_.Text(strings::Close));
    Layout();
    const RECT bounds = Bounds();
    SetWindowPos(window_, nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateControls(statusText_, error_);
}

void SettingsWindow::UpdateControls(LocalizedText message, bool error) {
    statusText_ = message;
    error_ = error;
    SetWindowTextW(record_, recording_ ? app_.Text(strings::PressHotkey) : HotkeyText(pending_).c_str());
    SetWindowTextW(status_, app_.Text(message));
    EnableWindow(save_, !recording_ && (!app_.HotkeyRegistered() || !(pending_ == app_.CurrentHotkey())));
    InvalidateRect(record_, nullptr, FALSE);
    InvalidateRect(status_, nullptr, TRUE);
}

void SettingsWindow::BeginRecording() {
    SetFocus(record_);
    recording_ = true;
    UpdateControls(strings::RecordingHint, false);
}

void SettingsWindow::EndRecording() {
    if (!recording_) return;
    recording_ = false;
    UpdateControls(strings::RecordAgain, false);
}

void SettingsWindow::Record(Hotkey hotkey) {
    if (ModifierKey(hotkey.key)) return;
    if (!ValidHotkey(hotkey)) {
        UpdateControls(strings::InvalidRecordedKey, true);
        return;
    }
    pending_ = hotkey;
    recording_ = false;
    UpdateControls(pending_ == app_.CurrentHotkey() && app_.HotkeyRegistered()
                   ? strings::HotkeyEnabled : strings::SaveToApply, false);
}

bool SettingsWindow::HandleRegisteredHotkey(Hotkey hotkey) {
    if (!window_ || !recording_ || GetForegroundWindow() != window_) return false;
    Record(hotkey);
    return true;
}

LRESULT CALLBACK SettingsWindow::RecordProc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* settings = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_GETDLGCODE) {
        const LRESULT code = CallWindowProcW(settings->recordProc_, window, msg, wparam, lparam);
        const auto* keyboard = reinterpret_cast<const MSG*>(lparam);
        if (keyboard && ((settings->recording_ &&
            (keyboard->wParam != VK_TAB || (PressedModifiers() & (MOD_CONTROL | MOD_ALT | MOD_WIN)))) ||
            keyboard->wParam == VK_RETURN)) {
            return code | DLGC_WANTMESSAGE;
        }
        return code;
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const auto key = static_cast<UINT>(wparam);
        if (settings->recording_) {
            if (key == VK_ESCAPE) settings->EndRecording();
            else settings->Record({PressedModifiers(), key});
            return 0;
        }
        if (key == VK_RETURN && !(lparam & (1LL << 30))) {
            settings->BeginRecording();
            return 0;
        }
    }
    if (msg == WM_SYSCHAR) return 0;
    if (msg == WM_KILLFOCUS) settings->EndRecording();
    return CallWindowProcW(settings->recordProc_, window, msg, wparam, lparam);
}

void SettingsWindow::DrawButton(const DRAWITEMSTRUCT& item) const {
    const bool isSave = item.CtlID == IDOK;
    const bool isRecord = item.CtlID == kRecordButton;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const bool focused = (item.itemState & ODS_FOCUS) != 0;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool primary = isSave && !disabled;
    FillRect(item.hDC, &item.rcItem, isRecord ? cardBrush_ : pageBrush_);
    const COLORREF tint = RGB(233, 241, 251);
    const COLORREF fill = primary ? (pressed ? RGB(19, 71, 142) : kBlue)
                                  : (isRecord || pressed ? tint : kWhite);
    FillRounded(item.hDC, item.rcItem, Scale(9), fill, primary || focused ? kBlue : kBorder);
    RECT textBounds = item.rcItem;
    wchar_t label[128]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    HGDIOBJ previous = SelectObject(item.hDC, isRecord ? keyFont_ : uiFont_);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, primary ? kWhite : (disabled ? kMuted : kInk));
    DrawTextW(item.hDC, label, -1, &textBounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(item.hDC, previous);
    if (focused && !(item.itemState & ODS_NOFOCUSRECT)) {
        InflateRect(&textBounds, -Scale(4), -Scale(4));
        DrawFocusRect(item.hDC, &textBounds);
    }
}

void SettingsWindow::Paint() const {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window_, &paint);
    FillRect(dc, &paint.rcPaint, pageBrush_);
    const RECT card{Scale(25), Scale(93) + descriptionExtra_, Scale(403), Scale(190) + descriptionExtra_};
    FillRounded(dc, card, Scale(13), kWhite, kBorder);
    EndPaint(window_, &paint);
}

LRESULT CALLBACK SettingsWindow::WindowProc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* settings = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        settings = static_cast<SettingsWindow*>(create->lpCreateParams);
        settings->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(settings));
    }
    if (!settings) return DefWindowProcW(window, msg, wparam, lparam);
    if (msg == WM_NCDESTROY) {
        const auto result = DefWindowProcW(window, msg, wparam, lparam);
        settings->window_ = nullptr;
        return result;
    }
    return settings->OnMessage(msg, wparam, lparam);
}

LRESULT SettingsWindow::OnMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_CREATE:
        dpi_ = GetDpiForWindow(window_);
        pageBrush_ = CreateSolidBrush(kPage);
        cardBrush_ = CreateSolidBrush(kWhite);
        if (!pageBrush_ || !cardBrush_ || !CreateControls()) return -1;
        Layout();
        UpdateControls(app_.HotkeyRegistered() ? strings::RecordAgain : strings::CurrentHotkeyUnavailable,
                       !app_.HotkeyRegistered());
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wparam);
        const auto& suggested = *reinterpret_cast<RECT*>(lparam);
        Layout();
        const RECT bounds = Bounds();
        SetWindowPos(window_, nullptr, suggested.left, suggested.top, bounds.right - bounds.left,
                     bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        const HWND control = reinterpret_cast<HWND>(lparam);
        const HDC dc = reinterpret_cast<HDC>(wparam);
        SetTextColor(dc, control == status_ && error_ ? kWarning : (control == title_ ? kInk : kMuted));
        SetBkMode(dc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(control == keyLabel_ ? cardBrush_ : pageBrush_);
    }
    case WM_DRAWITEM:
        DrawButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
        return TRUE;
    case WM_PAINT:
        Paint();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case kRecordButton:
            BeginRecording();
            return 0;
        case IDOK:
            if (!recording_ && IsWindowEnabled(save_)) {
                const auto error = app_.UpdateHotkey(pending_);
                UpdateControls(error ? error : strings::HotkeySaved, static_cast<bool>(error));
                if (!error) SetFocus(close_);
            }
            return 0;
        case IDCANCEL:
            DestroyWindow(window_);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(window_);
        return 0;
    case WM_DESTROY:
        recording_ = false;
        if (titleFont_) DeleteObject(titleFont_);
        if (uiFont_) DeleteObject(uiFont_);
        if (keyFont_) DeleteObject(keyFont_);
        if (pageBrush_) DeleteObject(pageBrush_);
        if (cardBrush_) DeleteObject(cardBrush_);
        titleFont_ = uiFont_ = keyFont_ = nullptr;
        pageBrush_ = cardBrush_ = nullptr;
        return 0;
    }
    return DefWindowProcW(window_, msg, wparam, lparam);
}

bool App::Initialize() {
    icon_ = LoadIconW(instance_, MAKEINTRESOURCEW(kIconResource));
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.hInstance = instance_;
    windowClass.hIcon = icon_;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kSettingsClass;
    windowClass.lpfnWndProc = SettingsWindow::WindowProc;
    if (!RegisterClassExW(&windowClass)) return false;
    windowClass.lpszClassName = kMainClass;
    windowClass.lpfnWndProc = WindowProc;
    if (!RegisterClassExW(&windowClass)) return false;
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    if (!CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kMainClass, Text(strings::AppName), WS_POPUP,
                         0, 0, 0, 0, nullptr, nullptr, instance_, this)) return false;

    preferences_.InitializeStartup();
    if (RegisterHotKey(window_, 1, hotkey_.modifiers | MOD_NOREPEAT, hotkey_.key)) hotkeyId_ = 1;
    PublishHotkeyId();
    wchar_t testSurface[2]{};
    if (preferences_.Isolated() &&
        GetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", testSurface, 2) == 1 && testSurface[0] == L'1') {
        SetPropW(window_, kTestSurfaceProperty, reinterpret_cast<HANDLE>(1));
    }
    AddTray();
    if (!HotkeyRegistered() && !preferences_.Isolated()) {
        NotifyWarning(Text(strings::HotkeyUnavailableTitle), Text(strings::HotkeyUnavailableWarning),
                      NIIF_RESPECT_QUIET_TIME, kSettingsCommand);
    }
    return true;
}

int App::Run() {
    MSG message{};
    int result{};
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        if (HandleOverlayMessage(message)) continue;
        const HWND settings = settings_.Handle();
        if (settings && (message.hwnd == settings || IsChild(settings, message.hwnd)) &&
            IsDialogMessageW(settings, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (IsWindow(window_)) DestroyWindow(window_);
    return result < 0 ? 1 : static_cast<int>(message.wParam);
}

LocalizedText App::UpdateHotkey(Hotkey hotkey) {
    if (!ValidHotkey(hotkey)) return strings::InvalidHotkey;
    if (hotkey == hotkey_ && HotkeyRegistered()) return {};
    const int newId = hotkeyId_ == 1 ? 2 : 1;
    if (!RegisterHotKey(window_, newId, hotkey.modifiers | MOD_NOREPEAT, hotkey.key)) {
        return GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED
               ? strings::HotkeyTaken : strings::HotkeyRegistrationFailed;
    }
    if (!preferences_.SaveHotkey(hotkey)) {
        UnregisterHotKey(window_, newId);
        return strings::SettingsSaveFailed;
    }
    if (hotkeyId_) UnregisterHotKey(window_, hotkeyId_);
    hotkeyId_ = newId;
    hotkey_ = hotkey;
    PublishHotkeyId();
    UpdateTray();
    return {};
}

void App::PublishHotkeyId() const {
    if (!preferences_.Isolated()) return;
    if (hotkeyId_) {
        SetPropW(window_, kHotkeyIdProperty, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(hotkeyId_)));
    } else {
        RemovePropW(window_, kHotkeyIdProperty);
    }
}

void App::Capture() {
    if (OverlayActive()) return;
    const Language uiLanguage = UiLanguage();
    const Language annotationLanguage = imglable::resolveLanguage(annotationPreference_, uiLanguage);
    if (!preferences_.Isolated()) {
        if (!StartOverlay(window_, uiLanguage, annotationLanguage)) {
            NotifyWarning(Text(strings::CaptureFailedTitle), Text(strings::CaptureFailed));
        }
        return;
    }
    LARGE_INTEGER start{}, end{}, frequency{};
    const bool timed = QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&start);
    if (!StartOverlay(window_, uiLanguage, annotationLanguage) || !timed || !QueryPerformanceCounter(&end)) return;
    const auto elapsed = static_cast<UINT_PTR>((end.QuadPart - start.QuadPart) * 1000000 / frequency.QuadPart);
    SetPropW(window_, kResponseProperty, reinterpret_cast<HANDLE>(elapsed ? elapsed : 1));
}

NOTIFYICONDATAW App::TrayData() const {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window_;
    data.uID = kTrayIcon;
    return data;
}

void App::AddTray() {
    auto data = TrayData();
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = icon_ ? icon_ : LoadIconW(nullptr, IDI_APPLICATION);
    lstrcpynW(data.szTip, Text(strings::AppName), static_cast<int>(std::size(data.szTip)));
    trayAdded_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
    modernTray_ = false;
    if (!trayAdded_) return;
    data.uVersion = NOTIFYICON_VERSION_4;
    modernTray_ = Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
    UpdateTray();
}

void App::UpdateTray() {
    if (!trayAdded_) return;
    auto data = TrayData();
    data.uFlags = NIF_TIP | NIF_SHOWTIP;
    const std::wstring tooltip = std::wstring(Text(strings::AppName)) + L"  ·  " +
        (HotkeyRegistered() ? HotkeyText(hotkey_) : Text(strings::HotkeyUnavailable));
    lstrcpynW(data.szTip, tooltip.c_str(), static_cast<int>(std::size(data.szTip)));
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void App::NotifyWarning(const wchar_t* title, const wchar_t* message, DWORD flags, UINT command) {
    if (!trayAdded_) return;
    auto data = TrayData();
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_WARNING | flags;
    lstrcpynW(data.szInfoTitle, title, static_cast<int>(std::size(data.szInfoTitle)));
    lstrcpynW(data.szInfo, message, static_cast<int>(std::size(data.szInfo)));
    if (Shell_NotifyIconW(NIM_MODIFY, &data)) balloonCommand_ = command;
}

void App::ShowTrayMenu(POINT position) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kCaptureCommand, Text(strings::CaptureNow));
    AppendMenuW(menu, MF_STRING, kSettingsCommand, Text(strings::HotkeySettings));
    AppendMenuW(menu, MF_STRING | (preferences_.StartupEnabled() ? MF_CHECKED : MF_UNCHECKED),
                kStartupCommand, Text(strings::StartAtSignIn));
    const auto appendLanguageMenu = [&](LocalizedText title, LocalizedText followLabel, UINT firstCommand,
                                        LanguagePreference preference) {
        HMENU submenu = CreatePopupMenu();
        if (!submenu) return;
        AppendMenuW(submenu, MF_STRING, firstCommand, Text(followLabel));
        AppendMenuW(submenu, MF_STRING, firstCommand + 1, L"简体中文");
        AppendMenuW(submenu, MF_STRING, firstCommand + 2, L"English");
        CheckMenuRadioItem(submenu, firstCommand, firstCommand + kLanguageChoiceCount - 1,
                           firstCommand + static_cast<UINT>(preference), MF_BYCOMMAND);
        if (!AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(submenu), Text(title))) {
            DestroyMenu(submenu);
        }
    };
    appendLanguageMenu(strings::InterfaceLanguage, strings::FollowWindows, kUiLanguageCommand, uiPreference_);
    appendLanguageMenu(strings::AnnotationLanguage, strings::FollowInterface, kAnnotationLanguageCommand,
                       annotationPreference_);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kQuitCommand, Text(strings::Exit));
    SetMenuDefaultItem(menu, kCaptureCommand, FALSE);
    SetForegroundWindow(window_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                        position.x, position.y, 0, window_, nullptr);
    DestroyMenu(menu);
    PostMessageW(window_, WM_NULL, 0, 0);
    if (command) PostMessageW(window_, WM_COMMAND, command, 0);
}

void App::SetLanguage(bool annotation, LanguagePreference preference) {
    const auto* value = annotation ? kAnnotationLanguageValue : kUiLanguageValue;
    if (!preferences_.SaveLanguage(value, preference)) {
        if (!preferences_.Isolated()) {
            MessageBoxW(window_, Text(strings::SettingsSaveFailed), Text(strings::AppName), MB_OK | MB_ICONWARNING);
        }
        return;
    }
    if (annotation) {
        annotationPreference_ = preference;
        return;
    }
    uiPreference_ = preference;
    SetWindowTextW(window_, Text(strings::AppName));
    settings_.RefreshLanguage();
    UpdateTray();
}

void App::Command(UINT command) {
    if (command >= kUiLanguageCommand && command < kUiLanguageCommand + kLanguageChoiceCount) {
        SetLanguage(false, imglable::languagePreference(command - kUiLanguageCommand));
        return;
    }
    if (command >= kAnnotationLanguageCommand && command < kAnnotationLanguageCommand + kLanguageChoiceCount) {
        SetLanguage(true, imglable::languagePreference(command - kAnnotationLanguageCommand));
        return;
    }
    switch (command) {
    case kCaptureCommand:
        PostMessageW(window_, kCaptureMessage, 0, 0);
        break;
    case kSettingsCommand:
        settings_.Show(window_, instance_);
        break;
    case kStartupCommand:
        if (!preferences_.SetStartup(!preferences_.StartupEnabled()) && !preferences_.Isolated()) {
            MessageBoxW(window_, Text(strings::StartAtSignInFailed), Text(strings::AppName), MB_OK | MB_ICONWARNING);
        }
        break;
    case kQuitCommand:
        DestroyWindow(window_);
        break;
    }
}

LRESULT CALLBACK App::WindowProc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        app = static_cast<App*>(create->lpCreateParams);
        app->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    return app ? app->OnMessage(msg, wparam, lparam) : DefWindowProcW(window, msg, wparam, lparam);
}

LRESULT App::OnMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
    if (taskbarCreated_ && msg == taskbarCreated_) {
        AddTray();
        return 0;
    }
    switch (msg) {
    case kTrayMessage: {
        const UINT event = modernTray_ ? LOWORD(lparam) : static_cast<UINT>(lparam);
        if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT ||
            event == WM_RBUTTONUP || event == WM_LBUTTONUP) {
            POINT point{};
            GetCursorPos(&point);
            if (modernTray_ && event != WM_CONTEXTMENU) {
                point.x = static_cast<short>(LOWORD(wparam));
                point.y = static_cast<short>(HIWORD(wparam));
            } else if (modernTray_ && event == WM_CONTEXTMENU) {
                NOTIFYICONIDENTIFIER identifier{sizeof(identifier), window_, kTrayIcon, {}};
                RECT iconRect{};
                if (SUCCEEDED(Shell_NotifyIconGetRect(&identifier, &iconRect))) {
                    point = {iconRect.left, iconRect.top};
                }
            }
            ShowTrayMenu(point);
        } else if (event == NIN_BALLOONUSERCLICK && balloonCommand_) {
            const UINT command = balloonCommand_;
            balloonCommand_ = 0;
            Command(command);
        }
        return 0;
    }
    case WM_HOTKEY:
        if (hotkeyId_ && wparam == static_cast<WPARAM>(hotkeyId_) &&
            (LOWORD(lparam) & kModifiers) == hotkey_.modifiers && HIWORD(lparam) == hotkey_.key) {
            if (!settings_.HandleRegisteredHotkey(hotkey_)) Capture();
        }
        return 0;
    case kCaptureMessage:
        if (!preferences_.Isolated() && !OverlayActive()) DwmFlush();
        Capture();
        return 0;
    case WM_COMMAND:
        Command(LOWORD(wparam));
        return 0;
    case WM_DESTROY:
        CancelOverlay();
        if (settings_.Handle()) DestroyWindow(settings_.Handle());
        if (hotkeyId_) UnregisterHotKey(window_, hotkeyId_);
        if (trayAdded_) {
            auto data = TrayData();
            Shell_NotifyIconW(NIM_DELETE, &data);
        }
        if (preferences_.Isolated()) {
            RemovePropW(window_, kHotkeyIdProperty);
            RemovePropW(window_, kResponseProperty);
            RemovePropW(window_, kTestSurfaceProperty);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window_, msg, wparam, lparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    const std::wstring profile = TestProfile();
    const std::wstring mutexName = profile.empty() ? L"Local\\ImgLabel"
                                                   : L"Local\\ImgLabel.Test." + profile;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    const DWORD mutexError = GetLastError();
    if (!mutex) return 1;
    if (mutexError == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = 1;
    if (SUCCEEDED(com)) {
        {
            App app(instance, profile);
            if (app.Initialize()) result = app.Run();
        }
        CoUninitialize();
    }
    CloseHandle(mutex);
    return result;
}
