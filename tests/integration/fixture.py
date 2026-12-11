"""Synthetic pixels, in-memory copy sink, and image assertions for ImgLabel."""

import ctypes as C
from contextlib import contextmanager
import mmap
import struct
import zlib

from driver import check
import win32 as w


WIDTH = 2560
HEIGHT = 1600
SELECTION = (60, 55, 1215, 620)
DESIGN_BOXES = ((85, 105, 290, 156), (322, 105, 515, 156))
REFERENCE_ONE = ((85, 220, 220, 255), *[(x, 220, x + 130, 255) for x in (250, 405, 560, 715)])
REFERENCE_TWO = ((85, 300, 220, 335), (250, 300, 380, 335))
DELETE_BOX = (85, 390, 235, 430)
MOVE_BOXES = ((275, 390, 430, 430), (475, 390, 625, 430))
ADD_BLANK = (85, 510, 285, 555)
ADD_REFERENCE_BOXES = ((355, 510, 485, 555), (780, 510, 915, 555))
EDGE_BOX = (1040, 570, 1208, 613)
HEADER = struct.Struct("<8I")


def color(value):
    return int.from_bytes(bytes.fromhex(value), "little")


def source_pixels(*, english=False):
    dc = w.require(w.CreateCompatibleDC(None), "CreateCompatibleDC(synthetic)")
    header = w.BITMAPINFOHEADER(biSize=40, biWidth=WIDTH, biHeight=-HEIGHT, biPlanes=1, biBitCount=32)
    bits = C.c_void_p()
    bitmap = w.require(w.CreateDIBSection(dc, C.byref(header), 0, C.byref(bits), None, 0), "CreateDIBSection(synthetic)")
    old_bitmap = w.SelectObject(dc, bitmap)
    family = "Segoe UI" if english else "Microsoft YaHei UI"
    size = -17 if english else -19
    font = w.require(w.CreateFont(size, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 4, 0, family), "CreateFontW(synthetic)")
    old_font = w.SelectObject(dc, font)

    def fill(rect, rgb):
        brush = w.require(w.CreateSolidBrush(color(rgb)), "CreateSolidBrush(synthetic)")
        try:
            w.require(w.FillRect(dc, C.byref(w.W.RECT(*rect)), brush), "FillRect(synthetic)")
        finally:
            w.DeleteObject(brush)

    def label(rect, text, *, button=False):
        if button:
            left, top, right, bottom = rect
            fill((left + 4, top + 4, right - 4, bottom - 4), "e0e9f3")
        bounds = w.W.RECT(*rect)
        w.SetBkMode(dc, 1)
        w.SetTextColor(dc, color("213a54"))
        w.DrawText(dc, text, -1, C.byref(bounds), 1 | 4 | 32 | 2048)

    try:
        fill((0, 0, WIDTH, HEIGHT), "b1c9de")
        fill((60, 55, 1215, 620), "f5f8fb")
        fill((65, 60, 1210, 89), "e7eef6")
        label((68, 61, 365, 89), "Project Management · QA Demo" if english else "项目管理 · 合成验收界面")
        design = ("Project Overview", "Task Progress") if english else ("项目概览", "任务进度")
        buttons = ("Standard Button", "New", "Drafts", "Export", "Archive") if english else ("标准按钮", "新建", "草稿", "导出", "归档")
        filters = ("Standard Filter", "Status Filter") if english else ("标准筛选", "按状态筛选")
        for rect, text in zip(DESIGN_BOXES, design):
            label(rect, text, button=True)
        for rect, text in zip(REFERENCE_ONE, buttons):
            label(rect, text, button=True)
        for rect, text in zip(REFERENCE_TWO, filters):
            label(rect, text, button=True)
        label(DELETE_BOX, "Legacy Portal" if english else "旧版入口", button=True)
        label(MOVE_BOXES[0], "View Details" if english else "查看详情", button=True)
        label(ADD_REFERENCE_BOXES[0], "Save" if english else "保存", button=True)
        label(EDGE_BOX, "Edge Settings" if english else "边缘设置", button=True)
        fill((900, 100, 1175, 420), "e9f0f7")
        label((905, 145, 1170, 225), "16 tasks this week" if english else "本周 16 项任务")
        label((905, 245, 1170, 325), "12 completed" if english else "已完成 12 项")
        w.GdiFlush()
        pixels = bytearray(C.string_at(bits, WIDTH * HEIGHT * 4))
        pixels[3::4] = b"\xff" * (WIDTH * HEIGHT)
        return bytes(pixels)
    finally:
        w.SelectObject(dc, old_font)
        w.SelectObject(dc, old_bitmap)
        w.DeleteObject(font)
        w.DeleteObject(bitmap)
        w.DeleteDC(dc)


class Surface:
    def __init__(self, profile, *, english=False):
        self.offset = HEADER.size + WIDTH * HEIGHT * 4
        self.memory = mmap.mmap(-1, 64 * 1024 * 1024, tagname="Local\\ImgLabel.Fixture." + profile)
        HEADER.pack_into(self.memory, 0, 0x31474D49, WIDTH, HEIGHT, 0, 0, 0, 0, 0)
        try:
            self.set_source(english=english)
        except BaseException:
            self.memory.close()
            raise

    def set_source(self, *, english):
        self.source = source_pixels(english=english)
        self.memory[HEADER.size:self.offset] = self.source

    def close(self):
        self.memory.close()

    def busy(self, busy):
        struct.pack_into("<I", self.memory, 12, int(busy))

    def snapshot(self):
        _, _, _, _, sequence, dib_size, png_size, _ = HEADER.unpack_from(self.memory)
        check(self.offset + dib_size + png_size <= len(self.memory), "成图缓冲区长度越界")
        split = self.offset + dib_size
        return sequence, self.memory[self.offset:split], self.memory[split:split + png_size]

    def baseline_crop(self):
        left, top, right, bottom = SELECTION
        return b"".join(self.source[4 * (WIDTH * y + left):4 * (WIDTH * y + right)] for y in range(top, bottom))

    @contextmanager
    def change_source_pixel(self, x, y):
        offset = HEADER.size + 4 * (y * WIDTH + x)
        original = self.memory[offset:offset + 4]
        self.memory[offset:offset + 4] = b"\xff\x00\xff\xff"
        try:
            yield
        finally:
            self.memory[offset:offset + 4] = original


def decode_dib(data):
    check(len(data) >= 40, f"CF_DIB 长度为 {len(data)}")
    header, width, height, planes, depth, compression = struct.unpack_from("<IiiHHI", data)
    check((width, abs(height)) == (SELECTION[2] - SELECTION[0], SELECTION[3] - SELECTION[1]),
          f"CF_DIB 选区尺寸为 {width}×{abs(height)}")
    check((planes, depth, compression) == (1, 32, 0), f"CF_DIB 格式异常 {(planes, depth, compression)}")
    stride = width * 4
    check(len(data) >= header + stride * abs(height), "CF_DIB 缺少像素")
    rows = range(height - 1, -1, -1) if height > 0 else range(-height)
    return b"".join(data[header + stride * row:header + stride * (row + 1)] for row in rows)


def png_chunks(data):
    check(data[:8] == b"\x89PNG\r\n\x1a\n", "PNG 签名无效")
    offset = 8
    while offset + 12 <= len(data):
        length, kind = struct.unpack_from(">I4s", data, offset)
        end = offset + 8 + length
        check(end + 4 <= len(data), "PNG 数据不完整")
        content = data[offset + 8:end]
        checksum = struct.unpack_from(">I", data, end)[0]
        check(zlib.crc32(content, zlib.crc32(kind)) == checksum, f"PNG {kind!r} CRC 错误")
        yield kind, content
        if kind == b"IEND":
            return
        offset = end + 4
    raise AssertionError("PNG 缺少 IEND")


def check_png(data, expected_bgra=None):
    chunks = list(png_chunks(data))
    check(chunks[0][0] == b"IHDR", "PNG 缺少 IHDR")
    width, height, depth, color_type, compression, filtering, interlace = struct.unpack(">IIBBBBB", chunks[0][1])
    check((width, height) == (SELECTION[2] - SELECTION[0], SELECTION[3] - SELECTION[1]),
          f"PNG 选区尺寸为 {width}×{height}")
    check((depth, compression, filtering, interlace) == (8, 0, 0, 0) and color_type in (2, 6),
          f"PNG 图像格式异常 {(depth, color_type, compression, filtering, interlace)}")
    raw = zlib.decompress(b"".join(content for kind, content in chunks if kind == b"IDAT"))
    channels = 4 if color_type == 6 else 3
    step = 1 + channels * width
    check(len(raw) == step * height and all(value <= 4 for value in raw[::step]), "PNG 像素数据损坏")
    if expected_bgra is None:
        return

    def paeth(left, above, diagonal):
        estimate = left + above - diagonal
        dl, da, dd = (abs(estimate - value) for value in (left, above, diagonal))
        if dl <= da and dl <= dd:
            return left
        return above if da <= dd else diagonal

    previous = bytearray(channels * width)
    for row_index in range(height):
        offset = row_index * step
        kind = raw[offset]
        row = bytearray(raw[offset + 1:offset + step])
        if kind == 1:
            for column in range(channels, len(row)):
                row[column] = (row[column] + row[column - channels]) & 255
        elif kind == 2:
            row = bytearray((byte + above) & 255 for byte, above in zip(row, previous))
        elif kind in (3, 4):
            for column in range(len(row)):
                left = row[column - channels] if column >= channels else 0
                above = previous[column]
                diagonal = previous[column - channels] if column >= channels else 0
                predictor = (left + above) // 2 if kind == 3 else paeth(left, above, diagonal)
                row[column] = (row[column] + predictor) & 255
        start = row_index * width * 4
        dib_row = expected_bgra[start:start + width * 4]
        positions = (2, 1, 0, 3) if channels == 4 else (2, 1, 0)
        check(all(row[index::channels] == dib_row[position::4] for index, position in enumerate(positions)),
              f"PNG 与 CF_DIB 的第 {row_index + 1} 行像素不同")
        previous = row


def grayscale_png(pixels):
    width = SELECTION[2] - SELECTION[0]
    height = SELECTION[3] - SELECTION[1]
    samples = bytes((29 * b + 150 * g + 77 * r + 128) >> 8 for b, g, r in zip(pixels[0::4], pixels[1::4], pixels[2::4]))
    data = b"".join(b"\0" + samples[row * width:(row + 1) * width] for row in range(height))

    def chunk(kind, content):
        return struct.pack(">I", len(content)) + kind + content + struct.pack(">I", zlib.crc32(content, zlib.crc32(kind)))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(data)) + chunk(b"IEND", b""))


def changed_in(current, original, rectangle):
    left, top, right, bottom = rectangle
    sel_left, sel_top, sel_right, _ = SELECTION
    width = sel_right - sel_left
    indices = ((row - sel_top) * width for row in range(top, bottom))
    return sum(current[4 * (index + left - sel_left):4 * (index + right - sel_left)] !=
               original[4 * (index + left - sel_left):4 * (index + right - sel_left)] for index in indices)
