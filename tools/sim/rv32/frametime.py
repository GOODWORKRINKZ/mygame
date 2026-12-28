"""Сколько миллисекунд стоит кадр на ESP32-C3 — без платы.

    python tools/sim/rv32/frametime.py [игра ...] [--sec 32] [--bot random] [--cpu 9]

Собирает ту же прошивку под RV32IMC с программной плавающей точкой (как у
C3) и гоняет её в эмуляторе с моделью тактов, см. rv32emu.cpp. Печатает то
же, что прошивка пишет в лог строкой HB: среднее и худшее время кадра.
Бюджет — 16 мс. Нужен "pip install ziglang": в нём есть готовая цель
riscv32-linux-musl.
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SIM = HERE.parent
ROOT = SIM.parent.parent
OUT = SIM / "build" / "rv32"
ZIG = [sys.executable, "-m", "ziglang", "c++"]
TARGET = ["-target", "riscv32-linux-musl", "-mcpu=generic_rv32+m+a+c"]


def run(command):
    result = subprocess.run(
        [str(part) for part in command],
        capture_output=True, text=True, encoding="utf-8", errors="replace",
    )
    if result.returncode:
        sys.exit(result.stderr[-3000:])


def newer(source, target):
    return not target.exists() or source.stat().st_mtime > target.stat().st_mtime


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    emulator = OUT / ("rv32emu.exe" if os.name == "nt" else "rv32emu")
    if newer(HERE / "rv32emu.cpp", emulator):
        run([*ZIG, "-O2", "-std=c++17", HERE / "rv32emu.cpp", "-o", emulator])

    libraries = list((ROOT / ".pio" / "libdeps").glob("*/Adafruit GFX Library"))
    if not libraries:
        sys.exit("Нет Adafruit GFX: сначала соберите прошивку (pio run)")
    gfx = libraries[0]
    bots = {path.stem: path for path in (SIM / "bots").glob("*.cpp")}
    sources = list((ROOT / "src").glob("*.cpp"))
    sources += [bots.get(path.stem, path) for path in (ROOT / "src" / "games").glob("*.cpp")]
    sources += [SIM / "sim_hw.cpp", SIM / "sim_main.cpp", gfx / "Adafruit_GFX.cpp"]
    headers = list((ROOT / "include").glob("*.h")) + list(SIM.glob("*.h")) + list((SIM / "stubs").rglob("*.h"))
    newest_header = max(path.stat().st_mtime for path in headers)
    flags = [
        *TARGET, "-std=gnu++17", "-Os", "-w", "-ffunction-sections", "-fdata-sections",
        "-DARDUINO=10819", "-DESP32", "-DLOG_LEVEL=1",
        "-I", SIM / "stubs", "-I", SIM, "-I", ROOT / "include", "-I", gfx,
    ]

    def compile_one(source):
        target = OUT / f"{source.parent.name}_{source.stem}.o"
        stamp = max(source.stat().st_mtime, newest_header)
        if source.parent.name == "bots":
            stamp = max(stamp, (ROOT / "src" / "games" / source.name).stat().st_mtime)
        if not target.exists() or target.stat().st_mtime < stamp:
            run([*ZIG, *flags, "-c", source, "-o", target])
        return target

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objects = list(pool.map(compile_one, sources))
    binary = OUT / "sim.elf"
    run([*ZIG, *TARGET, "-static", "-s", "-Wl,--gc-sections", *objects, "-o", binary])
    return emulator, binary


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("games", nargs="*")
    parser.add_argument("--sec", type=int, default=32)
    parser.add_argument("--bot", default="random", help="smart считает свои ходы тоже за счёт кадра")
    parser.add_argument("--cpu", help="уровень соперника-консоли в играх на двоих: его мысли — часть кадра")
    options = parser.parse_args()
    emulator, binary = build()

    listing = subprocess.run([emulator, binary, "list"], capture_output=True, text=True, encoding="utf-8")
    known = [line.split("\t")[0] for line in listing.stdout.splitlines()]
    games = options.games or [name for name in known if name != "setup"]

    def measure(name):
        result = subprocess.run(
            [
                emulator, binary, "run", name, "--sec", str(options.sec), "--bot", options.bot, "--log",
                *(["--cpu", options.cpu] if options.cpu else []),
            ],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        beats = re.findall(r"frame avg=(\d+) max=(\d+) us, (\d+) fps", result.stderr)
        return name, beats[1:] or beats                      # первый отрезок — с заставкой

    print("игра       среднее  худшее, мс   кадров/с")
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for name, beats in pool.map(measure, games):
            if not beats:
                print(f"{name:10s} нет данных: мало --sec")
                continue
            average = sum(int(beat[0]) for beat in beats) / len(beats) / 1000
            worst = max(int(beat[1]) for beat in beats) / 1000
            print(f"{name:10s} {average:7.1f} {worst:8.1f} {beats[-1][2]:>12s}")


if __name__ == "__main__":
    main()
