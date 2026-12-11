#include "capture_fixture.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <new>
#include <utility>

namespace {

constexpr wchar_t kPrefix[] = L"Local\\ImgLabel.Fixture.";
constexpr std::size_t kMappingBytes = 64u * 1024u * 1024u;
constexpr std::uint32_t kMagic = 0x31474d49u;

struct FixtureHeader {
    std::uint32_t magic;
    std::uint32_t width;
    std::uint32_t height;
    volatile std::uint32_t busy;
    volatile LONG sequence;
    std::uint32_t dibBytes;
    std::uint32_t pngBytes;
    std::uint32_t reserved;
};

static_assert(sizeof(FixtureHeader) == 32);
// The header is followed by source BGRA pixels, a packed DIB, then PNG bytes.
constexpr std::size_t kPayloadBytes = kMappingBytes - sizeof(FixtureHeader);

class FixtureMapping {
public:
    FixtureMapping(const wchar_t* name, DWORD access) {
        if (!*name) return;
        handle_ = OpenFileMappingW(access, FALSE, name);
        if (!handle_) return;
        view_ = MapViewOfFile(handle_, access, 0, 0, 0);
        if (!view_) return;
        MEMORY_BASIC_INFORMATION memory{};
        if (!VirtualQuery(view_, &memory, sizeof(memory)) || memory.RegionSize != kMappingBytes) return;
        const auto* header = Header();
        const auto width = header->width;
        const auto height = header->height;
        if (header->magic != kMagic || width == 0 || height == 0 ||
            width > kPayloadBytes / sizeof(std::uint32_t) / height) return;

        const auto bytes = static_cast<std::size_t>(width) * height * sizeof(std::uint32_t);
        const auto outputBytes = kPayloadBytes - bytes;
        const auto dibBytes = header->dibBytes;
        const auto pngBytes = header->pngBytes;
        if (dibBytes > outputBytes || pngBytes > outputBytes - dibBytes) return;
        width_ = static_cast<int>(width);
        height_ = static_cast<int>(height);
        pixelBytes_ = bytes;
    }

    ~FixtureMapping() {
        if (view_) UnmapViewOfFile(view_);
        if (handle_) CloseHandle(handle_);
    }

    FixtureMapping(const FixtureMapping&) = delete;
    FixtureMapping& operator=(const FixtureMapping&) = delete;

    FixtureHeader* Header() const { return static_cast<FixtureHeader*>(view_); }
    unsigned char* Pixels() const { return reinterpret_cast<unsigned char*>(Header() + 1); }
    std::size_t PixelBytes() const { return pixelBytes_; }
    int Width() const { return width_; }
    int Height() const { return height_; }

private:
    HANDLE handle_ = nullptr;
    void* view_ = nullptr;
    std::size_t pixelBytes_ = 0;
    int width_ = 0;
    int height_ = 0;
};

}  // namespace

CaptureFixture::CaptureFixture() {
    wchar_t surface[2]{};
    if (GetEnvironmentVariableW(L"IMGLABEL_TEST_SURFACE", surface, 2) != 1 || surface[0] != L'1') return;

    constexpr auto prefixSize = std::size(kPrefix) - 1;
    constexpr auto profileCapacity = static_cast<DWORD>(MAX_PATH - prefixSize);
    const auto length = GetEnvironmentVariableW(L"IMGLABEL_TEST_PROFILE", name_ + prefixSize, profileCapacity);
    enabled_ = length != 0;
    if (enabled_ && length < profileCapacity) std::copy_n(kPrefix, prefixSize, name_);
}

bool CaptureFixture::Read(Frame& out, RECT& desktop) const {
    const FixtureMapping mapping(name_, FILE_MAP_READ);
    if (mapping.PixelBytes() == 0) return false;

    Frame frame;
    frame.width = mapping.Width();
    frame.height = mapping.Height();
    try {
        frame.pixels.resize(mapping.PixelBytes() / sizeof(std::uint32_t));
    } catch (const std::bad_alloc&) {
        return false;
    }
    std::memcpy(frame.pixels.data(), mapping.Pixels(), mapping.PixelBytes());
    if (std::any_of(frame.pixels.begin(), frame.pixels.end(),
                    [](std::uint32_t pixel) { return pixel >> 24 != 255; })) return false;

    desktop = RECT{0, 0, frame.width, frame.height};
    out = std::move(frame);
    return true;
}

bool CaptureFixture::Write(HGLOBAL dib, std::size_t dibBytes, HGLOBAL png, std::size_t pngBytes) const {
    if (!dib || !png || dibBytes == 0 || pngBytes == 0 || dibBytes > GlobalSize(dib) ||
        pngBytes > GlobalSize(png)) return false;
    const FixtureMapping mapping(name_, FILE_MAP_WRITE);
    if (mapping.PixelBytes() == 0 || mapping.Header()->busy != 0) return false;

    const auto outputBytes = kPayloadBytes - mapping.PixelBytes();
    if (dibBytes > outputBytes || pngBytes > outputBytes - dibBytes) return false;
    const auto* dibData = GlobalLock(dib);
    if (!dibData) return false;
    const auto* pngData = GlobalLock(png);
    if (!pngData) {
        GlobalUnlock(dib);
        return false;
    }

    auto* output = mapping.Pixels() + mapping.PixelBytes();
    std::memcpy(output, dibData, dibBytes);
    std::memcpy(output + dibBytes, pngData, pngBytes);
    auto* header = mapping.Header();
    header->dibBytes = static_cast<std::uint32_t>(dibBytes);
    header->pngBytes = static_cast<std::uint32_t>(pngBytes);
    InterlockedIncrement(&header->sequence);
    GlobalUnlock(png);
    GlobalUnlock(dib);
    return true;
}
