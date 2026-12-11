#include "capture.h"

#include <iostream>
#include <memory>
#include <thread>
#include <type_traits>

namespace {

using Window = std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)>;

Window HiddenWindow() {
    return Window(CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", nullptr, WS_POPUP,
                                  0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr),
                  DestroyWindow);
}

class ClipboardLock {
public:
    explicit ClipboardLock(HWND owner) : locked_(OpenClipboard(owner) != FALSE) {}
    ~ClipboardLock() { if (locked_) CloseClipboard(); }

    ClipboardLock(const ClipboardLock&) = delete;
    ClipboardLock& operator=(const ClipboardLock&) = delete;

    bool IsLocked() const { return locked_; }

    bool Release() {
        if (!locked_ || !CloseClipboard()) return false;
        locked_ = false;
        return true;
    }

private:
    bool locked_;
};

struct Probe {
    HWND locker = nullptr;
    DWORD lockerThread = 0;
    bool workerWindowCreated = false;
    bool workerVerifiedLock = false;
    bool ownerIsOnWorker = false;
    bool copied = false;
    bool workerOpened = false;
    DWORD openError = ERROR_SUCCESS;
    int openAttempts = 0;
    int prohibitedAttempts = 0;
} probe;

BOOL ObservedOpenClipboard(HWND owner) {
    probe.workerVerifiedLock = GetOpenClipboardWindow() == probe.locker;
    const DWORD thread = GetCurrentThreadId();
    probe.ownerIsOnWorker = thread != probe.lockerThread && GetWindowThreadProcessId(owner, nullptr) == thread;
    if (!probe.workerVerifiedLock || !probe.ownerIsOnWorker) return FALSE;

    ++probe.openAttempts;
    const BOOL opened = OpenClipboard(owner);
    probe.openError = opened ? ERROR_SUCCESS : GetLastError();
    probe.workerOpened = opened != FALSE;
    return opened;
}

BOOL ForbiddenEmptyClipboard() {
    ++probe.prohibitedAttempts;
    return FALSE;
}

HANDLE ForbiddenSetClipboardData(UINT, HANDLE) {
    ++probe.prohibitedAttempts;
    return nullptr;
}

}  // namespace

// Observe the real OpenClipboard result and replace both data-changing APIs.
#define OpenClipboard ObservedOpenClipboard
#define EmptyClipboard ForbiddenEmptyClipboard
#define SetClipboardData ForbiddenSetClipboardData
#include "capture.cpp"
#undef SetClipboardData
#undef EmptyClipboard
#undef OpenClipboard

int main() {
    if (!SetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", L"0")) {
        std::cerr << "FAIL unable to disable the mapped test surface\n";
        return 1;
    }
    const Frame sample{2, 2, {0xff010203u, 0xff040506u, 0xff070809u, 0xff0a0b0cu}};
    const auto locker = HiddenWindow();
    if (!locker || IsWindowVisible(locker.get())) {
        std::cerr << "FAIL unable to create the hidden clipboard lock window\n";
        return 1;
    }
    probe.locker = locker.get();
    probe.lockerThread = GetCurrentThreadId();
    ClipboardLock lock(locker.get());
    if (!lock.IsLocked()) {
        std::cerr << "FAIL fixture could not acquire clipboard lock (Win32 error " << GetLastError() << ")\n";
        return 1;
    }
    DWORD lockerProcess = 0;
    if (GetOpenClipboardWindow() != locker.get() ||
        GetWindowThreadProcessId(locker.get(), &lockerProcess) != probe.lockerThread ||
        lockerProcess != GetCurrentProcessId()) {
        std::cerr << "FAIL system did not identify the fixture window as the clipboard opener\n";
        return 1;
    }

    std::thread worker([&sample] {
        const auto window = HiddenWindow();
        probe.workerWindowCreated = window && !IsWindowVisible(window.get());
        if (probe.workerWindowCreated) probe.copied = CopyFrame(window.get(), sample);
    });
    worker.join();

    const bool lockHeldThroughWorker = GetOpenClipboardWindow() == locker.get();
    const bool released = lock.Release();
    const bool passed = probe.workerWindowCreated && probe.workerVerifiedLock &&
                        probe.ownerIsOnWorker && probe.openAttempts == 1 && !probe.workerOpened &&
                        !probe.copied && probe.prohibitedAttempts == 0 && lockHeldThroughWorker && released;
    std::cout << std::boolalpha
              << "Fixture window held the real clipboard lock through worker exit: " << lockHeldThroughWorker << '\n'
              << "Worker used its own hidden window and verified fixture lock: "
              << (probe.workerWindowCreated && probe.ownerIsOnWorker && probe.workerVerifiedLock) << '\n'
              << "Real OpenClipboard attempts from CopyFrame: " << probe.openAttempts << '\n'
              << "Worker OpenClipboard result: " << probe.workerOpened << ", Win32 error: " << probe.openError << '\n'
              << "CopyFrame result: " << probe.copied << '\n'
              << "EmptyClipboard or SetClipboardData sentinel calls: " << probe.prohibitedAttempts << '\n'
              << "Fixture successfully released its clipboard lock: " << released << '\n'
              << (passed ? "PASS real clipboard contention" : "FAIL real clipboard contention") << '\n';
    return passed ? 0 : 1;
}
