"""Lightweight source/config consistency checks; no local compilation.

Validates the 16 MiB partition layout, that every source referenced in the
CMake build exists, and that every non-ASCII character used in the UI source
is present in the generated font C sources.
"""
from pathlib import Path
import csv
import re

root = Path(__file__).resolve().parents[1]
FLASH_BYTES = 16 * 1024 * 1024

config = (root / "sdkconfig.defaults").read_text()
assert "CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y" in config, "expected 16 MiB flash"
assert "CONFIG_SPIRAM_MODE_OCT=y" in config, "expected octal PSRAM"

previous_end = 0
for row in csv.reader((root / "partitions.csv").read_text().splitlines()):
    if not row or row[0].lstrip().startswith("#"):
        continue
    name, kind, subtype, offset, size = [v.strip() for v in row[:5]]
    start, length = int(offset, 0), int(size, 0)
    assert start >= previous_end, f"{name}: overlaps previous partition"
    assert start + length <= FLASH_BYTES, f"{name}: ends past 16 MiB"
    if kind == "app":
        assert start % 0x10000 == 0, f"{name}: app partition must be 64 KiB aligned"
    previous_end = start + length

cmake = (root / "main/CMakeLists.txt").read_text()
for source in re.findall(r'"([^"]+\.(?:cpp|c))"', cmake):
    assert (root / "main" / source).is_file(), f"missing source {source}"

for doc in ["README.md", "NOTICE", "THIRD_PARTY.md", "THIRD_PARTY_FONTS.md",
            "LICENSE", "docs/preview.png", "docs/FLASHING.md", "docs/TEST_PLAN.md",
            "licenses/NotoSansCJKsc-OFL.txt"]:
    assert (root / doc).is_file(), f"missing {doc}"

# Every non-ASCII character used in the UI source must be present as a glyph
# in the generated font C sources.
ui_chars = {ord(ch) for path in (root / "main").glob("*.cpp")
            for ch in path.read_text(encoding="utf-8") if ord(ch) > 0x7E}
for size in (14, 16, 20, 24):
    font = root / f"main/fonts/font_sc_{size}.c"
    assert font.is_file() and font.stat().st_size > 100_000, f"{font.name} too small"
    codepoints = {int(value, 16) for value in re.findall(r"/\* U\+([0-9A-Fa-f]+)", font.read_text(encoding="utf-8"))}
    missing = sorted(ui_chars - codepoints)
    assert not missing, f"missing glyphs in {font.name}: {''.join(map(chr, missing))}"

print("Project consistency checks passed")
