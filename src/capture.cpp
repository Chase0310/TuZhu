#include "capture.h"
#include "capture_fixture.h"

#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace {

std::size_t PixelCount(int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    const auto columns = static_cast<std::size_t>(width);
    const auto rows = static_cast<std::size_t>(height);
    const auto limit = std::vector<std::uint32_t>().max_size();
    return columns <= limit / rows ? columns * rows : 0;
}

bool ValidFrame(const Frame& frame) {
    const auto count = PixelCount(frame.width, frame.height);
    return count != 0 && frame.pixels.size() == count;
}

bool AllocateFrame(int width, int height, Frame& frame) {
    const auto count = PixelCount(width, height);
    if (count == 0) return false;
    try {
        frame.pixels.resize(count);
    } catch (const std::bad_alloc&) {
        return false;
    }
    frame.width = width;
    frame.height = height;
    return true;
}

BITMAPINFOHEADER BitmapHeader(int width, int height) {
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = height;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    return header;
}

struct FreeGlobal {
    using pointer = HGLOBAL;

    void operator()(HGLOBAL handle) const { GlobalFree(handle); }
};

using GlobalMemory = std::unique_ptr<void, FreeGlobal>;

struct ClipboardMemory {
    GlobalMemory handle;
    std::size_t bytes = 0;
};

ClipboardMemory DibMemory(const Frame& frame) {
    const auto stride = static_cast<std::size_t>(frame.width) * sizeof(std::uint32_t);
    const auto header = BitmapHeader(frame.width, frame.height);
    const auto bytes = frame.pixels.size() * sizeof(std::uint32_t);
    if (bytes > std::numeric_limits<std::size_t>::max() - sizeof(header)) return {};

    GlobalMemory memory(GlobalAlloc(GMEM_MOVEABLE, sizeof(header) + bytes));
    if (!memory) return {};
    auto* dest = static_cast<unsigned char*>(GlobalLock(memory.get()));
    if (!dest) return {};

    std::memcpy(dest, &header, sizeof(header));
    dest += sizeof(header);
    // A positive DIB height uses bottom-up row order.
    for (int row = frame.height - 1; row >= 0; --row) {
        std::memcpy(dest, frame.pixels.data() + static_cast<std::size_t>(row) * frame.width, stride);
        dest += stride;
    }
    GlobalUnlock(memory.get());
    return {std::move(memory), sizeof(header) + bytes};
}

struct ComApartment {
    const HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ~ComApartment() {
        if (SUCCEEDED(status)) CoUninitialize();
    }
};

struct ReleaseCom {
    void operator()(IUnknown* object) const { object->Release(); }
};

template <class T>
using ComPtr = std::unique_ptr<T, ReleaseCom>;

ClipboardMemory ReadStream(IStream& stream) {
    STATSTG info{};
    if (FAILED(stream.Stat(&info, STATFLAG_NONAME)) || info.cbSize.QuadPart == 0 ||
        info.cbSize.QuadPart > std::numeric_limits<ULONG>::max()) return {};

    const auto size = static_cast<ULONG>(info.cbSize.QuadPart);
    if (FAILED(stream.Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr))) return {};
    GlobalMemory memory(GlobalAlloc(GMEM_MOVEABLE, size));
    if (!memory) return {};
    auto* dest = GlobalLock(memory.get());
    if (!dest) return {};

    ULONG read = 0;
    const HRESULT status = stream.Read(dest, size, &read);
    GlobalUnlock(memory.get());
    if (FAILED(status) || read != size) return {};
    return {std::move(memory), size};
}

ClipboardMemory PngMemory(const Frame& frame) {
    const auto bytes = frame.pixels.size() * sizeof(std::uint32_t);
    if (bytes > std::numeric_limits<UINT>::max()) return {};
    const auto stride = static_cast<UINT>(frame.width * sizeof(std::uint32_t));

    const ComApartment apartment;
    if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) return {};

    IWICImagingFactory* rawFactory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IWICImagingFactory, reinterpret_cast<void**>(&rawFactory)))) return {};
    ComPtr<IWICImagingFactory> factory(rawFactory);

    IStream* rawStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &rawStream))) return {};
    ComPtr<IStream> stream(rawStream);

    IWICBitmapEncoder* rawEncoder = nullptr;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &rawEncoder))) return {};
    ComPtr<IWICBitmapEncoder> encoder(rawEncoder);
    if (FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache))) return {};

    IWICBitmapFrameEncode* rawImage = nullptr;
    if (FAILED(encoder->CreateNewFrame(&rawImage, nullptr))) return {};
    ComPtr<IWICBitmapFrameEncode> image(rawImage);
    if (FAILED(image->Initialize(nullptr)) || FAILED(image->SetSize(frame.width, frame.height))) return {};

    auto format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(image->SetPixelFormat(&format)) || !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) return {};

    // WIC's input buffer is declared mutable even though the encoder reads from it.
    auto* pixels = reinterpret_cast<BYTE*>(const_cast<std::uint32_t*>(frame.pixels.data()));
    if (FAILED(image->WritePixels(frame.height, stride, static_cast<UINT>(bytes), pixels)) ||
        FAILED(image->Commit()) || FAILED(encoder->Commit())) return {};
    return ReadStream(*stream);
}

}  // namespace

bool CaptureDesktop(Frame& out, RECT& desktop) {
    const CaptureFixture fixture;
    if (fixture.IsEnabled()) return fixture.Read(out, desktop);

    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const auto right = static_cast<std::int64_t>(left) + width;
    const auto bottom = static_cast<std::int64_t>(top) + height;
    if (width <= 0 || height <= 0 || right > std::numeric_limits<LONG>::max() ||
        bottom > std::numeric_limits<LONG>::max()) return false;

    Frame frame;
    if (!AllocateFrame(width, height, frame)) return false;

    const auto releaseScreen = [](HDC dc) { ReleaseDC(nullptr, dc); };
    std::unique_ptr<std::remove_pointer_t<HDC>, decltype(releaseScreen)> screen(GetDC(nullptr), releaseScreen);
    if (!screen) return false;
    std::unique_ptr<std::remove_pointer_t<HDC>, decltype(&DeleteDC)> buffer(CreateCompatibleDC(screen.get()), DeleteDC);
    if (!buffer) return false;

    BITMAPINFO info{};
    info.bmiHeader = BitmapHeader(width, -height);
    void* bits = nullptr;
    std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)> bitmap(
        CreateDIBSection(screen.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0), DeleteObject);
    if (!bitmap || !bits) return false;

    const auto previous = SelectObject(buffer.get(), bitmap.get());
    if (!previous || previous == HGDI_ERROR) return false;
    const bool copied = BitBlt(buffer.get(), 0, 0, width, height, screen.get(), left, top, SRCCOPY | CAPTUREBLT);
    const bool flushed = GdiFlush();
    SelectObject(buffer.get(), previous);
    if (!copied || !flushed) return false;

    const auto* pixels = static_cast<const std::uint32_t*>(bits);
    std::transform(pixels, pixels + frame.pixels.size(), frame.pixels.begin(),
                   [](std::uint32_t pixel) { return pixel | 0xff000000u; });
    desktop = RECT{left, top, static_cast<LONG>(right), static_cast<LONG>(bottom)};
    out = std::move(frame);
    return true;
}

bool CropFrame(const Frame& source, RECT local, Frame& out) {
    if (!ValidFrame(source) || local.left < 0 || local.top < 0 || local.right > source.width ||
        local.bottom > source.height || local.right <= local.left || local.bottom <= local.top) return false;

    Frame frame;
    if (!AllocateFrame(local.right - local.left, local.bottom - local.top, frame)) return false;
    for (int row = 0; row < frame.height; ++row) {
        const auto offset = static_cast<std::size_t>(local.top + row) * source.width + local.left;
        const auto target = static_cast<std::size_t>(row) * frame.width;
        std::copy_n(source.pixels.data() + offset, frame.width, frame.pixels.data() + target);
    }
    out = std::move(frame);
    return true;
}

bool CopyFrame(HWND owner, const Frame& image) {
    if (!owner || !ValidFrame(image)) return false;
    const CaptureFixture fixture;
    auto dib = DibMemory(image);
    if (fixture.IsEnabled()) {
        if (!dib.handle) return false;
        auto png = PngMemory(image);
        return fixture.Write(dib.handle.get(), dib.bytes, png.handle.get(), png.bytes);
    }

    const UINT pngFormat = RegisterClipboardFormatW(L"PNG");
    auto png = pngFormat ? PngMemory(image) : ClipboardMemory{};
    if (!dib.handle && !png.handle) return false;

    if (!OpenClipboard(owner)) return false;
    bool copied = false;
    if (EmptyClipboard()) {
        if (dib.handle && SetClipboardData(CF_DIB, dib.handle.get())) {
            dib.handle.release();
            copied = true;
        }
        if (png.handle && SetClipboardData(pngFormat, png.handle.get())) {
            png.handle.release();
            copied = true;
        }
    }
    CloseClipboard();
    return copied;
}
