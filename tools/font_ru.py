"""Кириллица 5x7 для OLED: рисунок букв -> include/font_ru.h.

    python tools/font_ru.py            # пересобрать заголовок
    python tools/font_ru.py --show     # показать буквы в консоли

Поправить букву — поправить решётки ниже и запустить скрипт. Латиница и
знаки берутся из уже существующего заголовка, цифра 0 — без перечёркивания.
"""
import re
import sys
from pathlib import Path

HEADER = Path(__file__).resolve().parent.parent / "include" / "font_ru.h"
ALPHABET = "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯЁ"

ART = """
А .###. #...# #...# ##### #...# #...# #...#
Б ##### #.... #.... ####. #...# #...# ####.
В ####. #...# #...# ####. #...# #...# ####.
Г ##### #.... #.... #.... #.... #.... #....
Д ..##. .#.#. .#.#. .#.#. .#.#. ##### #...#
Е ##### #.... #.... ####. #.... #.... #####
Ж #.#.# #.#.# .###. ..#.. .###. #.#.# #.#.#
З .###. #...# ....# ..##. ....# #...# .###.
И #...# #...# #..## #.#.# ##..# #...# #...#
Й .#.#. ..#.. #...# #..## #.#.# ##..# #...#
К #...# #..#. #.#.. ##... #.#.. #..#. #...#
Л ..### .#..# .#..# .#..# .#..# .#..# #...#
М #...# ##.## #.#.# #.#.# #...# #...# #...#
Н #...# #...# #...# ##### #...# #...# #...#
О .###. #...# #...# #...# #...# #...# .###.
П ##### #...# #...# #...# #...# #...# #...#
Р ####. #...# #...# ####. #.... #.... #....
С .###. #...# #.... #.... #.... #...# .###.
Т ##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..
У #...# #...# #...# .#### ....# #...# .###.
Ф ..#.. .###. #.#.# #.#.# #.#.# .###. ..#..
Х #...# #...# .#.#. ..#.. .#.#. #...# #...#
Ц #..#. #..#. #..#. #..#. #..#. ##### ....#
Ч #...# #...# #...# .#### ....# ....# ....#
Ш #.#.# #.#.# #.#.# #.#.# #.#.# #.#.# #####
Щ #.#.# #.#.# #.#.# #.#.# #.#.# ##### ....#
Ъ ##... .#... .#... .###. .#..# .#..# .###.
Ы #...# #...# #...# ##..# #.#.# #.#.# ##..#
Ь #.... #.... #.... ####. #...# #...# ####.
Э .###. #...# ....# ..### ....# #...# .###.
Ю #..#. #.#.# #.#.# ###.# #.#.# #.#.# #..#.
Я .#### #...# #...# .#### ..#.# .#..# #...#
Ё .#.#. ##### #.... ####. #.... #.... #####
"""
ZERO = ".###. #...# #...# #...# #...# #...# .###."


def pack(rows):
    """35 бит подряд, старший бит первым, добиваем до пяти байт."""
    bits = "".join(rows).replace("#", "1").replace(".", "0").ljust(40, "0")
    return [int(bits[i:i + 8], 2) for i in range(0, 40, 8)]


def read_ascii():
    """Байты 0x21..0x7E из текущего заголовка: по пять на символ."""
    text = HEADER.read_text(encoding="utf-8")
    body = text[text.index("Bitmaps[]"):]
    body = body[body.index("{") + 1:body.index("};")]
    data = [int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]{2})", body)]
    return data[:94 * 5]


def main():
    letters = {}
    for line in ART.strip().splitlines():
        name, *rows = line.split()
        assert len(rows) == 7 and all(len(row) == 5 for row in rows), name
        letters[name] = rows
    assert sorted(letters) == sorted(ALPHABET)
    if "--show" in sys.argv:
        for start in range(0, len(ALPHABET), 11):
            for row in range(7):
                print("  ".join(letters[c][row].replace(".", " ") for c in ALPHABET[start:start + 11]))
            print()
        return

    data = read_ascii()
    zero = (ord("0") - 0x21) * 5
    data[zero:zero + 5] = pack(ZERO.split())
    for letter in ALPHABET:
        data += pack(letters[letter])

    out = [
        "// Собрано tools/font_ru.py — буквы правьте там, а не здесь.",
        "// 5x7, заглавные. ASCII 0x20-0x7E — из стандартного шрифта Adafruit_GFX,",
        "// кириллица А-Я — коды 0x80-0x9F, Ё — 0xA0. Перевод UTF-8 в эти коды",
        "// делает utf8ToFontCodes() в hardware.cpp, строчные он поднимает сам.",
        "#pragma once",
        "#include <Adafruit_GFX.h>",
        "",
        "static const uint8_t FontRu5x7Bitmaps[] PROGMEM = {",
    ]
    names = [chr(code) for code in range(0x21, 0x7F)] + list(ALPHABET)
    for i, name in enumerate(names):
        chunk = ", ".join(f"0x{value:02X}" for value in data[i * 5:i * 5 + 5])
        label = "обратный слэш" if name == "\\" else name
        out.append(f"  {chunk},  // {label}")
    out += ["};", "", "static const GFXglyph FontRu5x7Glyphs[] PROGMEM = {", "  { 0, 0, 0, 6, 0, 0 },  // пробел"]
    for i in range(94):
        out.append(f"  {{ {i * 5}, 5, 7, 6, 0, 0 }},")
    out.append("  { 0, 0, 0, 6, 0, 0 },  // 0x7F")
    for i in range(94, 94 + len(ALPHABET)):
        out.append(f"  {{ {i * 5}, 5, 7, 6, 0, 0 }},")
    out += [
        "};",
        "",
        "static const GFXfont FontRu5x7 PROGMEM = {",
        "  (uint8_t*)FontRu5x7Bitmaps, (GFXglyph*)FontRu5x7Glyphs,",
        f"  0x20, 0x{0x80 + len(ALPHABET) - 1:02X}, 8",
        "};",
        "",
    ]
    HEADER.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print("ok:", HEADER)


if __name__ == "__main__":
    main()
