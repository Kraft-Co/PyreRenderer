"""Generates the decoder test files in tests/data. Run once; the output is committed.

    python tools/gen_fixtures.py
    powershell -File tools/decode_jpeg_refs.ps1

PNG and HDR expectations are the exact source pixels. The JPEG references are made by the
second command, which decodes each file with Windows' own codec (GDI+), so the decoder
under test is compared against an independent implementation.
"""
import math
import os
import struct
import zlib

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tests", "data")
W, H = 37, 29  # deliberately not a multiple of 8 or 16


def write(name, data):
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(data)


# ---------------------------------------------------------------- PNG

def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def filtered(rows, bpp):
    out, above = bytearray(), None
    for y, row in enumerate(rows):
        kind = y % 5  # exercise every filter type
        out.append(kind)
        for i, v in enumerate(row):
            a = row[i - bpp] if i >= bpp else 0
            b = above[i] if above else 0
            c = above[i - bpp] if above and i >= bpp else 0
            out.append((v - [0, a, b, (a + b) // 2, paeth(a, b, c)][kind]) & 255)
        above = row
    return bytes(out)


def pack(values, depth):
    if depth == 8:
        return bytes(values)
    if depth == 16:
        return b"".join(struct.pack(">H", v) for v in values)
    out = bytearray((len(values) * depth + 7) // 8)
    for i, v in enumerate(values):
        out[i * depth // 8] |= v << (8 - depth - (i * depth) % 8)
    return bytes(out)


def png_case(name, color_type, depth, interlace=False, transparency=False, level=6):
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color_type]
    top = (1 << depth) - 1
    palette_size = min(1 << depth, 40) if color_type == 3 else 0
    palette = [((i * 67) % 256, (i * 29) % 256, (255 - i * 11) % 256) for i in range(palette_size)]
    alphas = [(i * 53) % 256 for i in range(palette_size // 2)]
    modulo = palette_size if color_type == 3 else top + 1
    pixels = [[[((x * 7 + y * 3 + c * 11) * (1 if depth <= 8 else 1543) + (x * y) // 5) % modulo
                for c in range(channels)] for x in range(W)] for y in range(H)]
    key = pixels[3][4] if transparency and color_type in (0, 2) else None

    def to8(v):
        return (v * 255 + 32895) >> 16 if depth == 16 else v * 255 // top

    expected = bytearray()
    for y in range(H):
        for x in range(W):
            s = pixels[y][x]
            if color_type == 3:
                rgba = list(palette[s[0]]) + [alphas[s[0]] if transparency and s[0] < len(alphas) else 255]
            else:
                gray = color_type in (0, 4)
                rgba = [to8(s[0 if gray else c]) for c in range(3)]
                rgba.append(to8(s[1]) if color_type == 4 else to8(s[3]) if color_type == 6 else 255)
                if key is not None and s == key:
                    rgba[3] = 0
            expected += bytes(rgba)

    passes = [(0, 0, 1, 1)] if not interlace else [
        (0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]
    raw = b""
    for x0, y0, dx, dy in passes:
        rows = [pack([v for x in range(x0, W, dx) for v in pixels[y][x]], depth) for y in range(y0, H, dy)]
        if rows and rows[0]:
            raw += filtered(rows, max(channels * depth // 8, 1))
    body = chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, depth, color_type, 0, 0, int(interlace)))
    if palette:
        body += chunk(b"PLTE", bytes(v for p in palette for v in p))
        if transparency:
            body += chunk(b"tRNS", bytes(alphas))
    if key is not None:
        body += chunk(b"tRNS", b"".join(struct.pack(">H", v) for v in key))
    z = zlib.compress(raw, level)
    half = len(z) // 2  # split across two IDAT chunks
    body += chunk(b"IDAT", z[:half]) + chunk(b"IDAT", z[half:]) + chunk(b"IEND", b"")
    write(name + ".png", b"\x89PNG\r\n\x1a\n" + body)
    write(name + ".rgba", bytes(expected))


# ---------------------------------------------------------------- JPEG

ZIGZAG = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,
          7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31,
          39, 46, 53, 60, 61, 54, 47, 55, 62, 63]
QUANT = [4 + (u + v) * 2 for v in range(8) for u in range(8)]
DC_SYMBOLS = list(range(12))
AC_SYMBOLS = [r << 4 for r in range(16)] + [(r << 4) | s for r in range(16) for s in range(1, 11)]
DC_LENGTH, AC_LENGTH = 4, 8  # simple fixed length Huffman codes


class Bits:
    def __init__(self):
        self.out, self.acc, self.n = bytearray(), 0, 0

    def put(self, value, length):
        for i in range(length - 1, -1, -1):
            self.acc = (self.acc << 1) | ((value >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                if self.acc == 0xFF:
                    self.out.append(0)
                self.acc, self.n = 0, 0

    def flush(self):
        if self.n:
            self.put(0x7F, 8 - self.n)

    def dc(self, symbol):
        self.put(DC_SYMBOLS.index(symbol), DC_LENGTH)

    def ac(self, symbol):
        self.put(AC_SYMBOLS.index(symbol), AC_LENGTH)

    def value(self, v):
        size = abs(v).bit_length()
        self.put(v if v >= 0 else v + (1 << size) - 1, size)


def forward_dct(block):
    out = []
    for v in range(8):
        for u in range(8):
            s = sum(block[y * 8 + x] * math.cos((2 * x + 1) * u * math.pi / 16) *
                    math.cos((2 * y + 1) * v * math.pi / 16) for y in range(8) for x in range(8))
            cu = math.sqrt(0.5) if u == 0 else 1
            cv = math.sqrt(0.5) if v == 0 else 1
            out.append(int(round(0.25 * cu * cv * s / QUANT[v * 8 + u])))
    return out


def test_image():
    def pixel(x, y):
        inside = (x - 18) ** 2 + (y - 14) ** 2 < 90
        r = 230 if inside else x * 6
        g = 60 if inside else y * 8
        b = 40 if inside else 255 - x * 3 - y * 2
        return (min(r, 255), min(g, 255), max(b, 0))

    return [[pixel(x, y) for x in range(W)] for y in range(H)]


def planes(gray, sampling):
    img = test_image()
    full = [[[0.299 * r + 0.587 * g + 0.114 * b for r, g, b in row] for row in img]]
    if not gray:
        full.append([[128 - 0.168736 * r - 0.331264 * g + 0.5 * b for r, g, b in row] for row in img])
        full.append([[128 + 0.5 * r - 0.418688 * g - 0.081312 * b for r, g, b in row] for row in img])
    hmax, vmax = sampling
    comps = []
    for i, p in enumerate(full):
        h, v = sampling if i == 0 else (1, 1)
        fx, fy = (hmax // h, vmax // v) if not gray else (1, 1)
        if gray:
            h, v = 1, 1
        w, ht = math.ceil(W / fx), math.ceil(H / fy)
        small = [[sum(p[min(y * fy + j, H - 1)][min(x * fx + k, W - 1)] for j in range(fy) for k in range(fx))
                  / (fx * fy) for x in range(w)] for y in range(ht)]
        mw = math.ceil(W / (8 * (1 if gray else hmax)))
        mh = math.ceil(H / (8 * (1 if gray else vmax)))
        bw, bh = mw * h, mh * v
        blocks = [[forward_dct([small[min(by * 8 + y, ht - 1)][min(bx * 8 + x, w - 1)] - 128
                                for y in range(8) for x in range(8)]) for bx in range(bw)] for by in range(bh)]
        comps.append({"h": h, "v": v, "blocks": blocks, "w": w, "ht": ht})
    return comps


def segment(marker, data):
    return struct.pack(">BBH", 0xFF, marker, len(data) + 2) + data


def headers(comps, progressive, restart):
    out = b"\xff\xd8" + segment(0xDB, bytes([0]) + bytes(QUANT[z] for z in ZIGZAG))
    frame = struct.pack(">BHHB", 8, H, W, len(comps))
    for i, c in enumerate(comps):
        frame += bytes([i + 1, (c["h"] << 4) | c["v"], 0])
    out += segment(0xC2 if progressive else 0xC0, frame)
    for table, symbols, length in ((0x00, DC_SYMBOLS, DC_LENGTH), (0x10, AC_SYMBOLS, AC_LENGTH)):
        counts = [len(symbols) if i + 1 == length else 0 for i in range(16)]
        out += segment(0xC4, bytes([table]) + bytes(counts) + bytes(symbols))
    if restart:
        out += segment(0xDD, struct.pack(">H", restart))
    return out


def scan_header(ids, ss, se, ah, al):
    data = bytes([len(ids)]) + b"".join(bytes([i + 1, 0]) for i in ids) + bytes([ss, se, (ah << 4) | al])
    return segment(0xDA, data)


def mcus(comps, ids):
    """Yields lists of (component index, block) per MCU, in scan order."""
    if len(ids) == 1:
        c = comps[ids[0]]
        for y in range(math.ceil(c["ht"] / 8)):
            for x in range(math.ceil(c["w"] / 8)):
                yield [(ids[0], c["blocks"][y][x])]
        return
    c = comps[0]
    for my in range(len(c["blocks"]) // c["v"]):
        for mx in range(len(c["blocks"][0]) // c["h"]):
            yield [(i, comps[i]["blocks"][my * comps[i]["v"] + y][mx * comps[i]["h"] + x])
                   for i in ids for y in range(comps[i]["v"]) for x in range(comps[i]["h"])]


def baseline(comps, restart=0):
    bits = Bits()
    data = bytearray()
    pred = [0] * len(comps)
    for n, mcu in enumerate(mcus(comps, list(range(len(comps))))):
        if restart and n and n % restart == 0:
            bits.flush()
            bits.out += bytes([0xFF, 0xD0 + (n // restart - 1) % 8])
            pred = [0] * len(comps)
        for i, block in mcu:
            diff = block[0] - pred[i]
            pred[i] = block[0]
            bits.dc(abs(diff).bit_length())
            bits.value(diff)
            run = 0
            for k in range(1, 64):
                v = block[ZIGZAG[k]]
                if v == 0:
                    run += 1
                    continue
                while run > 15:
                    bits.ac(0xF0)
                    run -= 16
                bits.ac((run << 4) | abs(v).bit_length())
                bits.value(v)
                run = 0
            if run:
                bits.ac(0)
    bits.flush()
    data += bits.out
    return headers(comps, False, restart) + scan_header(list(range(len(comps))), 0, 63, 0, 0) + bytes(data) + b"\xff\xd9"


def point(v, al):
    return (abs(v) >> al) * (1 if v >= 0 else -1)


def progressive(comps):
    ids = list(range(len(comps)))
    out = headers(comps, True, 0)

    bits, pred = Bits(), [0] * len(comps)  # DC, first pass
    for mcu in mcus(comps, ids):
        for i, block in mcu:
            v = block[0] >> 1
            bits.dc(abs(v - pred[i]).bit_length())
            bits.value(v - pred[i])
            pred[i] = v
    bits.flush()
    out += scan_header(ids, 0, 0, 0, 1) + bytes(bits.out)

    for i in ids:  # AC, first pass, two spectral bands
        for ss, se in ((1, 5), (6, 63)):
            bits, eob = Bits(), 0

            def end_run():
                nonlocal eob
                if eob:
                    n = eob.bit_length() - 1
                    bits.ac(n << 4)
                    bits.put(eob - (1 << n), n)
                    eob = 0

            for [(_, block)] in mcus(comps, [i]):
                run = 0
                for k in range(ss, se + 1):
                    v = point(block[ZIGZAG[k]], 1)
                    if v == 0:
                        run += 1
                        continue
                    end_run()
                    while run > 15:
                        bits.ac(0xF0)
                        run -= 16
                    bits.ac((run << 4) | abs(v).bit_length())
                    bits.value(v)
                    run = 0
                if run:
                    eob += 1
            end_run()
            bits.flush()
            out += scan_header([i], ss, se, 0, 1) + bytes(bits.out)

    bits = Bits()  # DC refinement
    for mcu in mcus(comps, ids):
        for _, block in mcu:
            bits.put(block[0] & 1, 1)
    bits.flush()
    out += scan_header(ids, 0, 0, 1, 0) + bytes(bits.out)

    for i in ids:  # AC refinement
        bits = Bits()
        for [(_, block)] in mcus(comps, [i]):
            last_new = max([k for k in range(1, 64) if abs(block[ZIGZAG[k]]) == 1], default=0)
            run, pending = 0, []
            for k in range(1, 64):
                v = block[ZIGZAG[k]]
                if v == 0:
                    run += 1
                    continue
                while run > 15 and k <= last_new:
                    bits.ac(0xF0)
                    run -= 16
                    for b in pending:
                        bits.put(b, 1)
                    pending = []
                if abs(v) > 1:
                    pending.append(abs(v) & 1)
                    continue
                bits.ac((run << 4) | 1)
                bits.put(1 if v > 0 else 0, 1)
                for b in pending:
                    bits.put(b, 1)
                run, pending = 0, []
            if run or pending:
                bits.ac(0)
                for b in pending:
                    bits.put(b, 1)
        bits.flush()
        out += scan_header([i], 1, 63, 1, 0) + bytes(bits.out)
    return out + b"\xff\xd9"


# ---------------------------------------------------------------- Radiance HDR

def rgbe(c):
    m = max(c)
    if m < 1e-32:
        return (0, 0, 0, 0)
    frac, e = math.frexp(m)
    s = frac * 256 / m
    return (int(c[0] * s), int(c[1] * s), int(c[2] * s), e + 128)


def hdr_case(name, rle):
    pixels = [[rgbe((x / W * 4, (y // 4) * 0.5, 100.0 if 10 < x < 20 else 0.01)) for x in range(W)] for y in range(H)]
    out = bytearray(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n" + b"-Y %d +X %d\n" % (H, W))
    expected = bytearray()
    for row in pixels:
        for p in row:
            scale = math.ldexp(1.0, p[3] - 136) if p[3] else 0.0
            expected += struct.pack("<4f", p[0] * scale, p[1] * scale, p[2] * scale, 1.0)
        if not rle:
            out += bytes(v for p in row for v in p)
            continue
        out += bytes([2, 2, W >> 8, W & 255])
        for c in range(4):
            values, x = [p[c] for p in row], 0
            while x < W:
                run = 1
                while x + run < W and run < 127 and values[x + run] == values[x]:
                    run += 1
                if run > 2:
                    out += bytes([128 + run, values[x]])
                else:
                    out += bytes([run]) + bytes(values[x:x + run])
                x += run
    write(name + ".hdr", bytes(out))
    write(name + ".f32", bytes(expected))


def main():
    os.makedirs(OUT, exist_ok=True)
    for color_type, depths in ((0, (1, 2, 4, 8, 16)), (2, (8, 16)), (3, (1, 2, 4, 8)), (4, (8, 16)), (6, (8, 16))):
        for depth in depths:
            png_case(f"png_t{color_type}_d{depth}", color_type, depth)
    png_case("png_interlaced_rgb", 2, 8, interlace=True)
    png_case("png_interlaced_pal", 3, 4, interlace=True, transparency=True)
    png_case("png_key_gray", 0, 8, transparency=True)
    png_case("png_key_rgb", 2, 16, transparency=True)
    png_case("png_stored", 6, 8, level=0)

    write("jpg_gray.jpg", baseline(planes(True, (1, 1))))
    write("jpg_444.jpg", baseline(planes(False, (1, 1))))
    write("jpg_420.jpg", baseline(planes(False, (2, 2))))
    write("jpg_422_restart.jpg", baseline(planes(False, (2, 1)), restart=2))
    write("jpg_progressive_gray.jpg", progressive(planes(True, (1, 1))))
    write("jpg_progressive_420.jpg", progressive(planes(False, (2, 2))))

    hdr_case("hdr_rle", True)
    hdr_case("hdr_flat", False)
    print("fixtures written to", OUT)


if __name__ == "__main__":
    main()
