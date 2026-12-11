#include <cstdio>
#include <string_view>
#include "main.cpp"

int captureCount{};
bool overlay{};
bool captureAvailable = true;
bool StartOverlay(HWND, imglable::Language, imglable::Language) {
    ++captureCount;
    overlay = captureAvailable;
    return overlay;
}
bool OverlayActive() { return overlay; }
void CancelOverlay() { overlay = false; }
bool HandleOverlayMessage(MSG&) { return false; }

int wmain(int argc, wchar_t** argv) {
    int failures{};
    const auto check = [&](bool ok, const char* text) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", text);
        if (!ok) ++failures;
    };
    Hotkey initial{};
    if (argc == 2) {
        const std::wstring_view key(argv[1]);
        if (key == L"F10") initial.key = VK_F10;
        else if (key == L"F11") initial.key = VK_F11;
        else if (key != L"X") return 2;
    }
    const std::wstring profile = L"shell-check-" + std::to_wstring(GetCurrentProcessId()) +
                                 L"-" + std::to_wstring(GetTickCount64());
    const std::wstring registry = L"Software\\ImgLabelTest\\" + profile;
    HKEY existingProfile{};
    const LSTATUS profileStatus = RegOpenKeyExW(HKEY_CURRENT_USER, registry.c_str(), 0,
                                               KEY_READ, &existingProfile);
    if (profileStatus != ERROR_FILE_NOT_FOUND) {
        if (existingProfile) RegCloseKey(existingProfile);
        std::puts("Could not verify a fresh test profile");
        return 2;
    }
    const std::wstring desktopName = L"ImgLabelDesktop-" + profile;
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::printf("Private desktop unavailable: %lu\n", GetLastError());
        if (desktop) CloseDesktop(desktop);
        return 2;
    }
    SetEnvironmentVariableW(L"IMGLABEL_TEST_PROFILE", profile.c_str());
    SetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", L"1");
    check(TestProfile() == profile, "isolated settings name");
    {
        Preferences preferences(profile);
        check(!preferences.StartupEnabled(), "empty isolated profile");
        if (!(initial == Hotkey{})) check(preferences.SaveHotkey(initial), "temporary alternate hotkey saved");
        // Pass the generated profile directly so running this harness cannot select HKCU Run.
        App app(GetModuleHandleW(nullptr), profile);
        check(app.Initialize(), "initialization on private desktop");
        HWND window = FindWindowW(kMainClass, nullptr);
        check(window && !IsWindowVisible(window), "hidden shell window");
        check(GetPropW(window, kTestSurfaceProperty) == reinterpret_cast<HANDLE>(1), "test surface advertised");
        check(app.HotkeyRegistered() && app.CurrentHotkey() == initial, "configured hotkey registration");
        check(preferences.StartupEnabled(), "startup enabled by default");
        const std::wstring stale = L"\"D:\\old location\\ShellHarness.exe\"";
        RegSetKeyValueW(HKEY_CURRENT_USER, registry.c_str(), L"StartupCommand", REG_SZ, stale.c_str(),
                        static_cast<DWORD>((stale.size() + 1) * sizeof(wchar_t)));
        preferences.InitializeStartup();
        wchar_t command[1024]{};
        DWORD commandSize = sizeof(command);
        RegGetValueW(HKEY_CURRENT_USER, registry.c_str(), L"StartupCommand", RRF_RT_REG_SZ, nullptr,
                     command, &commandSize);
        check(QuotedExecutable() == command, "moved executable updates enabled Run path");
        SendMessageW(window, WM_COMMAND, kStartupCommand, 0);
        preferences.InitializeStartup();
        check(!preferences.StartupEnabled(), "disabled startup remains disabled");
        SendMessageW(window, WM_COMMAND, kStartupCommand, 0);
        check(preferences.StartupEnabled(), "startup may be enabled again");

        const int initialId = static_cast<int>(reinterpret_cast<UINT_PTR>(GetPropW(window, kHotkeyIdProperty)));
        SendMessageW(window, WM_HOTKEY, initialId, MAKELPARAM(initial.modifiers, initial.key));
        SendMessageW(window, WM_HOTKEY, initialId, MAKELPARAM(initial.modifiers, initial.key));
        check(captureCount == 1 && GetPropW(window, kResponseProperty), "duplicate hotkey ignored during capture");
        CancelOverlay();
        const HANDLE priorResponse = GetPropW(window, kResponseProperty);
        captureAvailable = false;
        SendMessageW(window, WM_HOTKEY, initialId, MAKELPARAM(initial.modifiers, initial.key));
        check(captureCount == 2 && !OverlayActive() && GetPropW(window, kResponseProperty) == priorResponse,
              "failed capture leaves the isolated shell ready to retry");
        captureAvailable = true;

        SendMessageW(window, WM_COMMAND, kSettingsCommand, 0);
        HWND settings = FindWindowW(kSettingsClass, nullptr);
        check(settings && IsWindowVisible(settings) && GetDlgItem(settings, kRecordButton),
              "settings opens with native capture control");
        check(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kIconResource)) != nullptr,
              "icon resource loads");
        check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(settings),
                                           DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2),
              "settings window uses per-monitor v2");
        const Hotkey replacement{MOD_CONTROL | MOD_ALT, VK_F9};
        HWND record = GetDlgItem(settings, kRecordButton);
        SendMessageW(settings, WM_COMMAND, kRecordButton, 0);
        BYTE keys[256]{};
        GetKeyboardState(keys);
        keys[VK_CONTROL] = keys[VK_MENU] = 0x80;
        SetKeyboardState(keys);
        SendMessageW(record, WM_KEYDOWN, replacement.key, 0);
        keys[VK_CONTROL] = keys[VK_MENU] = 0;
        SetKeyboardState(keys);
        wchar_t recorded[128]{};
        GetWindowTextW(record, recorded, static_cast<int>(std::size(recorded)));
        check(HotkeyText(replacement) == recorded && IsWindowEnabled(GetDlgItem(settings, IDOK)),
              "settings capture enables Save for the chosen combination");
        check(RegisterHotKey(nullptr, 41, replacement.modifiers, replacement.key) != FALSE,
              "other registration claims candidate");
        SendMessageW(settings, WM_COMMAND, IDOK, 0);
        check(app.CurrentHotkey() == initial &&
              preferences.LoadHotkey() == initial, "conflict preserves old registered key and settings");
        UnregisterHotKey(nullptr, 41);
        SendMessageW(settings, WM_COMMAND, IDOK, 0);
        check(app.CurrentHotkey() == replacement &&
              preferences.LoadHotkey() == replacement, "new key registers and persists");
        SendMessageW(settings, WM_CLOSE, 0, 0);
        check(!IsWindow(settings) && app.HotkeyRegistered(), "settings close preserves hotkey");
        check(RegisterHotKey(nullptr, 41, initial.modifiers, initial.key) != FALSE, "old key released");
        UnregisterHotKey(nullptr, 41);
        SendMessageW(window, WM_COMMAND, kQuitCommand, 0);
        check(!IsWindow(window) && RegisterHotKey(nullptr, 41, replacement.modifiers, replacement.key) != FALSE,
              "tray exit releases window and key");
        UnregisterHotKey(nullptr, 41);
    }
    const LSTATUS cleanup = RegDeleteTreeW(HKEY_CURRENT_USER, registry.c_str());
    check(cleanup == ERROR_SUCCESS || cleanup == ERROR_FILE_NOT_FOUND, "isolated profile removed");
    check(SetThreadDesktop(original) && CloseDesktop(desktop), "private desktop closed");
    return failures ? 1 : 0;
}
