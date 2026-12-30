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
parts = {}
for row in csv.reader((root / "partitions.csv").read_text().splitlines()):
    if not row or row[0].lstrip().startswith("#"):
        continue
    name, kind, subtype, offset, size = [v.strip() for v in row[:5]]
    start, length = int(offset, 0), int(size, 0)
    assert name not in parts and length > 0 and start % 4096 == length % 4096 == 0
    parts[name] = (subtype, start, length)
    assert start >= previous_end, f"{name}: overlaps previous partition"
    assert start + length <= FLASH_BYTES, f"{name}: ends past 16 MiB"
    if kind == "app":
        assert start % 0x10000 == 0, f"{name}: app partition must be 64 KiB aligned"
    previous_end = start + length
assert parts['notices'] == ('0x50', 0xF84000, 0x20000)
assert parts['memo'] == ('nvs', 0xFA4000, 0x5C000) and previous_end == FLASH_BYTES

cmake = (root / "main/CMakeLists.txt").read_text()
sources = re.findall(r'"([^"]+\.(?:cpp|c))"', cmake)
for source in sources:
    assert (root / "main" / source).is_file(), f"missing source {source}"
for path in (root / 'main').glob('ui*.cpp'):
    assert sources.count(path.name) == 1, f'{path.name} must appear once in main/CMakeLists.txt'

for doc in ["README.md", "NOTICE", "THIRD_PARTY.md", "THIRD_PARTY_FONTS.md",
            "LICENSE", "assets/asr/LICENSE.md", "assets/asr/licenses/chinese-dictionary-MIT.txt",
            "licenses/NotoSansCJKsc-OFL.txt"]:
    assert (root / doc).is_file(), f"missing {doc}"

entries = re.findall(r'\{"([a-z0-9]+)", "([^"]+)"\}', (root / 'main/ime_dict.cpp').read_text())
keys = [key for key, _ in entries]
assert keys == sorted(set(keys)), 'IME lookup requires unique, sorted keys'
words = {key: set(text.split()) for key, text in entries}
t9 = str.maketrans('abcdefghijklmnopqrstuvwxyz', '22233344455566677778889999')
for key, group in words.items():
    assert len(key) <= 12 and all(len(word) <= 3 for word in group)
    if key.isalpha():
        assert group <= words[key.translate(t9)], key
for key, word in [('nihao', '你好'), ('beiwanglu', '备忘录'), ('zhongguo', '中国'), ('nv', '女')]:
    assert word in words[key], key

workflow = (root / '.github/workflows/build.yml').read_text()
assert re.findall(r'^ +files: (.*)$', workflow, re.M) == ['dist/esp32-touch-asr-factory.bin']

ui_chars = set(range(0x20, 0x7F)) | {ord(ch) for path in (root / "main").glob("*.cpp")
                                  for ch in path.read_text(encoding="utf-8") if ord(ch) > 0x7E}
for size in (14, 16, 20, 24):
    font = root / f"main/fonts/font_sc_{size}.c"
    assert font.is_file() and font.stat().st_size > 100_000, f"{font.name} too small"
    codepoints = {int(value, 16) for value in re.findall(r"/\* U\+([0-9A-Fa-f]+)", font.read_text(encoding="utf-8"))}
    missing = sorted(ui_chars - codepoints)
    assert not missing, f"missing glyphs in {font.name}: {''.join(map(chr, missing))}"

print("Project consistency checks passed")
