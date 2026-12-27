"""Собирает симулятор: настоящая прошивка + заглушки железа.

    python tools/sim/build.py [--san] [--clean]

Нужен компилятор C++17: берётся первый найденный из
g++, clang++, "python -m ziglang c++" (pip install ziglang).
Библиотека Adafruit GFX берётся из .pio/libdeps (появляется после
первой сборки прошивки: pio run).
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUT = HERE / "build"


def find_compiler():
    for name in ("g++", "clang++"):
        path = shutil.which(name)
        if path:
            return [path]
    candidates = [sys.executable, shutil.which("python"), shutil.which("python3")]
    for python in candidates:
        if not python or not Path(python).exists():
            continue
        probe = subprocess.run([python, "-c", "import ziglang"], capture_output=True)
        if probe.returncode == 0:
            return [python, "-m", "ziglang", "c++"]
    sys.exit("Нет компилятора C++: поставьте g++/clang++ или 'pip install ziglang'")


def find_gfx():
    for folder in (ROOT / ".pio" / "libdeps").glob("*/Adafruit GFX Library"):
        return folder
    sys.exit("Нет Adafruit GFX: сначала соберите прошивку (pio run)")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--san", action="store_true", help="ловить выход за границы и UB")
    parser.add_argument("--clean", action="store_true")
    options = parser.parse_args()

    out = OUT / ("san" if options.san else "rel")
    if options.clean and out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True, exist_ok=True)

    gfx = find_gfx()
    bots = {path.stem: path for path in (HERE / "bots").glob("*.cpp")}
    sources = [path for path in (ROOT / "src").glob("*.cpp")]
    for path in (ROOT / "src" / "games").glob("*.cpp"):
        sources.append(bots.get(path.stem, path))
    sources += [HERE / "sim_hw.cpp", HERE / "sim_main.cpp", gfx / "Adafruit_GFX.cpp"]

    compiler = find_compiler()
    flags = [
        "-std=gnu++17", "-O1" if options.san else "-O2", "-Wall", "-Wextra",
        "-Wno-unused-parameter", "-Wno-unused-const-variable", "-Wno-unused-function",
        "-DARDUINO=10819", "-DESP32", "-DLOG_LEVEL=3",
        "-I", str(HERE / "stubs"), "-I", str(HERE), "-I", str(ROOT / "include"), "-I", str(gfx),
    ]
    if options.san:
        flags += ["-g", "-fsanitize=undefined", "-fno-sanitize-recover=undefined"]
        if "ziglang" not in compiler:
            flags += ["-fsanitize=address"]

    headers = list((ROOT / "include").glob("*.h")) + list(HERE.rglob("*.h"))
    newest_header = max(path.stat().st_mtime for path in headers)

    def compile_one(source):
        target = out / (source.parent.name + "_" + source.stem + ".o")
        stamp = max(source.stat().st_mtime, newest_header)
        if source.parent.name == "bots":
            stamp = max(stamp, (ROOT / "src" / "games" / source.name).stat().st_mtime)
        if target.exists() and target.stat().st_mtime > stamp:
            return target, 0, ""
        quiet = ["-w"] if source.name == "Adafruit_GFX.cpp" else []
        result = subprocess.run(
            compiler + flags + quiet + ["-c", str(source), "-o", str(target)],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        return target, result.returncode, result.stderr

    objects, failed = [], False
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for target, code, log in pool.map(compile_one, sources):
            if log.strip():
                print(log)
            failed |= code != 0
            objects.append(str(target))
    if failed:
        sys.exit(1)

    binary = out / ("sim.exe" if os.name == "nt" else "sim")
    link = compiler + objects + ["-o", str(binary)]
    if options.san:
        link += ["-fsanitize=undefined"] + ([] if "ziglang" in compiler else ["-fsanitize=address"])
    result = subprocess.run(link, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        print(result.stderr)
        sys.exit(1)
    print(binary)


if __name__ == "__main__":
    main()
