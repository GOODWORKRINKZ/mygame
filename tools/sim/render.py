"""Запись симулятора -> картинки.

    python tools/sim/render.py кадры.bin --gif игра.gif [--from 2 --to 10] [--fps 25] [--width 480]
    python tools/sim/render.py кадры.bin --sheet лист.png [--count 12 --cols 4]
    python tools/sim/render.py кадры.bin --png кадр.png --at 5.5

Консоль рисуется в новом корпусе (skin.png снят с модели FreeCAD):
плитки светятся тем, что ушло на светодиоды после гаммы и ограничителя
тока, экран — байтами, которые дошли до SSD1306 по I2C. Над корпусом —
тот же экран крупно. Нужны numpy и pillow.
"""
import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
RECORD = 1132

# ---- шкурка: 4 px/мм, левый верхний угол в мм от центра матрицы ----
PPM = 4.0
LEFT, TOP = -105.8, 57.0
EXPOSURE = 3.6 / 255.0                 # ШИМ 70 — уже полная яркость на снимке

OLED_YELLOW = np.array([255, 214, 64])
OLED_BLUE = np.array([120, 214, 255])


def led_positions():
    """Физический номер -> центр плитки в мм. Раскладка как в led_map.h."""
    centres = {}
    matrix = [[8, 9, 10, 11], [15, 14, 13, 12], [16, 17, 18, 19], [23, 22, 21, 20]]
    for row, line in enumerate(matrix):
        for column, index in enumerate(line):
            centres[index] = ((column - 1.5) * 8.0, (1.5 - row) * 8.0, 3.45)
    for i in range(8):
        centres[7 - i] = (-(19.375 + i * 6.75), 12.0, 2.85)      # рукав синего
        centres[31 - i] = (19.375 + i * 6.75, -12.0, 2.85)       # рукав зелёного
    return centres


CENTRES = led_positions()


class Frame:
    def __init__(self, raw):
        self.ms = struct.unpack_from("<I", raw, 0)[0]
        self.led = np.frombuffer(raw, np.uint8, 96, 4).reshape(32, 3).astype(float)
        self.oled = np.frombuffer(raw, np.uint8, 1024, 100)
        self.buttons, self.vibro = raw[1124], raw[1125]
        self.tone = struct.unpack_from("<H", raw, 1126)[0]
        self.duty = raw[1128]
        self.ma = struct.unpack_from("<H", raw, 1130)[0]


def read_frames(path):
    data = Path(path).read_bytes()
    assert data[:4] == b"ARC1", "это не запись симулятора"
    count = (len(data) - 4) // RECORD
    return [Frame(data[4 + i * RECORD:4 + (i + 1) * RECORD]) for i in range(count)]


def oled_bits(frame):
    pages = frame.oled.reshape(8, 128)
    bits = np.unpackbits(pages[:, None, :], axis=1, bitorder="little").reshape(64, 128)
    return bits if frame.buttons & 8 else np.zeros_like(bits)


def oled_image(frame, scale):
    """Экран крупно: пиксели с зазором, верхняя четверть жёлтая."""
    bits = oled_bits(frame)
    picture = np.zeros((64, 128, 3), np.uint8)
    picture[:] = (8, 11, 18)
    picture[:16][bits[:16] == 1] = OLED_YELLOW
    picture[16:][bits[16:] == 1] = OLED_BLUE
    big = np.repeat(np.repeat(picture, scale, 0), scale, 1)
    if scale >= 3:
        big[scale - 1::scale] = big[scale - 1::scale] // 2
        big[:, scale - 1::scale] = big[:, scale - 1::scale] // 2
    return Image.fromarray(big)


_skin = None


def console_image(frame, width=846):
    global _skin
    if _skin is None:
        _skin = Image.open(HERE / "skin.png").convert("RGBA")
    skin = _skin
    w, h = skin.size
    base = np.asarray(skin, float) / 255.0
    linear = base[..., :3] ** 2.2

    # ---- плитки и свет вокруг них ----
    glow = Image.new("RGB", (w // 4, h // 4))
    painter = ImageDraw.Draw(glow)
    tiles = Image.new("RGB", (w, h))
    tile_painter = ImageDraw.Draw(tiles)
    for index, (x, y, half) in CENTRES.items():
        emit = np.clip(frame.led[index] * EXPOSURE, 0, 1)
        if emit.max() <= 0.002:
            continue
        rgb = tuple(int(v * 255) for v in emit)
        cx, cy = (x - LEFT) * PPM, (TOP - y) * PPM
        box = [cx - half * PPM, cy - 3.45 * PPM, cx + half * PPM, cy + 3.45 * PPM]
        tile_painter.rectangle(box, fill=rgb)
        painter.rectangle([v / 4 for v in box], fill=rgb)
    tile_layer = np.asarray(tiles.filter(ImageFilter.GaussianBlur(1.2)), float) / 255.0
    near = np.asarray(glow.filter(ImageFilter.GaussianBlur(4)).resize((w, h), Image.BILINEAR), float) / 255.0
    far = np.asarray(glow.filter(ImageFilter.GaussianBlur(14)).resize((w, h), Image.BILINEAR), float) / 255.0
    linear = linear + tile_layer * 0.95 + (near * 1.5 + far * 1.6) * (linear + 0.015)
    # пересвет уходит в белый, как на живых диодах
    linear = linear + np.clip(linear.max(axis=2, keepdims=True) - 0.85, 0, 1) * 0.35

    rgb = np.clip(linear, 0, 1) ** (1 / 2.2)
    picture = Image.fromarray((rgb * 255).astype(np.uint8))

    # ---- экран в окне: активная зона 21.74 x 10.88 мм ----
    screen = oled_image(frame, 1).resize((87, 44), Image.BILINEAR)
    cx, cy = (0 - LEFT) * PPM, (TOP - 33.1) * PPM
    picture.paste(screen, (int(cx - 43.5), int(cy - 22)))

    # ---- нажатые кнопки ----
    shade = Image.new("L", (w, h), 0)
    marks = ImageDraw.Draw(shade)
    for bit, x, y, radius in ((1, 82, 0, 5.9), (2, -82, 0, 5.9), (4, 0, -23.2, 1.7)):
        if frame.buttons & bit:
            px, py = (x - LEFT) * PPM, (TOP - y) * PPM
            r = radius * PPM
            marks.ellipse([px - r, py - r, px + r, py + r], fill=255)
    if shade.getbbox():
        lit = Image.blend(picture, Image.new("RGB", (w, h), (255, 255, 255)), 0.45)
        picture.paste(lit, (0, 0), shade.filter(ImageFilter.GaussianBlur(1)))

    out = Image.new("RGBA", (w, h))
    out.paste(picture, (0, 0), skin.getchannel("A"))
    return out if width == w else out.resize((width, h * width // w), Image.LANCZOS)


def card(frame, width=640, background=(24, 26, 31), title=None):
    """Крупный экран сверху, консоль снизу."""
    scale = max(2, int(width * 0.62) // 128)
    zoom = oled_image(frame, scale)
    console = console_image(frame, width)
    pad = max(6, width // 60)
    head = pad * 2 if not title else pad * 4
    canvas = Image.new("RGB", (width, head + zoom.height + pad + console.height), background)
    x = (width - zoom.width) // 2
    draw = ImageDraw.Draw(canvas)
    draw.rounded_rectangle([x - 5, head - 5, x + zoom.width + 4, head + zoom.height + 4], 6, fill=(8, 11, 18), outline=(60, 64, 74))
    canvas.paste(zoom, (x, head))
    canvas.paste(console, (0, head + zoom.height + pad), console)
    return canvas


def pick(frames, start, stop):
    t0 = frames[0].ms
    return [f for f in frames if start * 1000 <= f.ms - t0 <= stop * 1000]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("record")
    parser.add_argument("--gif")
    parser.add_argument("--sheet")
    parser.add_argument("--png")
    parser.add_argument("--at", type=float, default=0)
    parser.add_argument("--from", dest="start", type=float, default=0)
    parser.add_argument("--to", dest="stop", type=float, default=1e9)
    parser.add_argument("--fps", type=int, default=25)
    parser.add_argument("--width", type=int, default=480)
    parser.add_argument("--count", type=int, default=12)
    parser.add_argument("--cols", type=int, default=4)
    options = parser.parse_args()
    frames = pick(read_frames(options.record), options.start, options.stop)
    if options.png:
        t0 = frames[0].ms
        best = min(frames, key=lambda f: abs(f.ms - t0 - options.at * 1000))
        card(best, options.width).save(options.png)
    if options.sheet:
        chosen = [frames[i * (len(frames) - 1) // max(1, options.count - 1)] for i in range(options.count)]
        cards = [card(f, options.width) for f in chosen]
        rows = (len(cards) + options.cols - 1) // options.cols
        w, h = cards[0].size
        sheet = Image.new("RGB", (w * options.cols, h * rows), (24, 26, 31))
        for i, picture in enumerate(cards):
            sheet.paste(picture, (i % options.cols * w, i // options.cols * h))
        sheet.save(options.sheet)
    if options.gif:
        step = max(1, round(50 / options.fps))
        pictures = [card(f, options.width).quantize(96, dither=Image.Dither.NONE) for f in frames[::step]]
        pictures[0].save(options.gif, save_all=True, append_images=pictures[1:], duration=step * 20, loop=0, optimize=True)


if __name__ == "__main__":
    main()
