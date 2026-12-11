#include "capture.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <iostream>
#include <vector>

namespace {

constexpr UINT kPngFormat = 0xc123;
const Frame kSample{2, 1, {0xff010203u, 0xff040506u}};
const auto kOwner = reinterpret_cast<HWND>(1);

enum class Call { Register, Open, Empty, Dib, Png, Close };

struct Scenario {
    const char* name;
    bool opens;
    bool empties;
    bool acceptsDib;
    bool acceptsPng;
    bool succeeds;
    std::initializer_list<Call> calls;
};

struct Clipboard {
    const Scenario* scenario = nullptr;
    std::vector<Call> calls;
    bool valid = true;
    HGLOBAL dib = nullptr;
    HGLOBAL png = nullptr;
} clipboard;

bool ValidDib(const unsigned char* bytes, SIZE_T size) {
    BITMAPINFOHEADER header{};
    const auto pixelBytes = kSample.pixels.size() * sizeof(std::uint32_t);
    if (size < sizeof(header) + pixelBytes) return false;
    std::memcpy(&header, bytes, sizeof(header));
    return header.biSize == sizeof(header) && header.biWidth == kSample.width &&
           header.biHeight == kSample.height && header.biBitCount == 32 && header.biCompression == BI_RGB &&
           std::memcmp(bytes + sizeof(header), kSample.pixels.data(), pixelBytes) == 0;
}

bool ValidPng(const unsigned char* bytes, SIZE_T size) {
    const unsigned char signature[]{0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    return size >= sizeof(signature) && std::memcmp(bytes, signature, sizeof(signature)) == 0;
}

UINT MockRegisterClipboardFormat(LPCWSTR format) {
    clipboard.calls.push_back(Call::Register);
    clipboard.valid &= std::wcscmp(format, L"PNG") == 0;
    return kPngFormat;
}

BOOL MockOpenClipboard(HWND owner) {
    clipboard.calls.push_back(Call::Open);
    clipboard.valid &= owner == kOwner;
    return clipboard.scenario->opens;
}

BOOL MockEmptyClipboard() {
    clipboard.calls.push_back(Call::Empty);
    return clipboard.scenario->empties;
}

HANDLE MockSetClipboardData(UINT format, HANDLE memory) {
    if (format != CF_DIB && format != kPngFormat) {
        clipboard.valid = false;
        return nullptr;
    }

    const bool isDib = format == CF_DIB;
    clipboard.calls.push_back(isDib ? Call::Dib : Call::Png);
    auto& handle = isDib ? clipboard.dib : clipboard.png;
    handle = static_cast<HGLOBAL>(memory);
    const auto* bytes = static_cast<const unsigned char*>(GlobalLock(handle));
    const auto size = GlobalSize(handle);
    clipboard.valid &= bytes && (isDib ? ValidDib(bytes, size) : ValidPng(bytes, size));
    if (bytes) GlobalUnlock(handle);
    return (isDib ? clipboard.scenario->acceptsDib : clipboard.scenario->acceptsPng) ? memory : nullptr;
}

BOOL MockCloseClipboard() {
    clipboard.calls.push_back(Call::Close);
    return TRUE;
}

}  // namespace

// Compile the production implementation with only its Clipboard API names replaced.
#define RegisterClipboardFormatW MockRegisterClipboardFormat
#define OpenClipboard MockOpenClipboard
#define EmptyClipboard MockEmptyClipboard
#define SetClipboardData MockSetClipboardData
#define CloseClipboard MockCloseClipboard
#include "capture.cpp"
#undef CloseClipboard
#undef SetClipboardData
#undef EmptyClipboard
#undef OpenClipboard
#undef RegisterClipboardFormatW

namespace {

bool IsTransferred(HGLOBAL handle) {
    const bool stillAllocated = handle && GlobalSize(handle) > 0;
    if (stillAllocated) GlobalFree(handle);
    return stillAllocated;
}

bool Run(const Scenario& scenario) {
    clipboard = Clipboard{};
    clipboard.scenario = &scenario;
    const bool copied = CopyFrame(kOwner, kSample);
    const bool dibTransferred = IsTransferred(clipboard.dib);
    const bool pngTransferred = IsTransferred(clipboard.png);
    const bool matchesCalls = std::equal(clipboard.calls.begin(), clipboard.calls.end(),
                                         scenario.calls.begin(), scenario.calls.end());
    const bool matchesResult = copied == scenario.succeeds;
    const bool matchesOwnership = dibTransferred == scenario.acceptsDib && pngTransferred == scenario.acceptsPng;
    const bool passed = clipboard.valid && matchesCalls && matchesResult && matchesOwnership;
    std::cout << (passed ? "PASS " : "FAIL ") << scenario.name << '\n';
    if (!passed) {
        std::cerr << "  calls=" << matchesCalls << " result=" << matchesResult
                  << " ownership=" << matchesOwnership << " payloads=" << clipboard.valid << '\n';
    }
    return passed;
}

}  // namespace

int main() {
    if (!SetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", L"0")) {
        std::cerr << "Unable to disable the test surface for the harness process\n";
        return 1;
    }

    const auto registerPng = Call::Register;
    const auto open = Call::Open;
    const auto empty = Call::Empty;
    const auto dib = Call::Dib;
    const auto png = Call::Png;
    const auto close = Call::Close;
    const Scenario scenarios[]{
        {"both formats submitted", true, true, true, true, true, {registerPng, open, empty, dib, png, close}},
        {"DIB submitted and PNG write fails", true, true, true, false, true, {registerPng, open, empty, dib, png, close}},
        {"PNG submitted after DIB write fails", true, true, false, true, true, {registerPng, open, empty, dib, png, close}},
        {"both format writes fail", true, true, false, false, false, {registerPng, open, empty, dib, png, close}},
        {"opening clipboard fails", false, false, false, false, false, {registerPng, open}},
        {"emptying clipboard fails", true, false, false, false, false, {registerPng, open, empty, close}},
    };
    bool passed = true;
    for (const auto& scenario : scenarios) passed &= Run(scenario);
    return passed ? 0 : 1;
}
