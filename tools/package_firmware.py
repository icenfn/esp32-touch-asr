"""Run inside GitHub Actions after the IDF build; never compiles anything.

Packages the factory image, bootloader, partition table, license files and
checksums into dist/ for the release. Mirrors tools/package_firmware.py from
the esp-touch-mp3 project.
"""
import hashlib
import json
import os
import shutil
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
build = root / "build"
out = root / "dist"
out.mkdir(exist_ok=True)

# 1. Factory image (already merged by the workflow) and build outputs.
for name in ["esp32-touch-asr.bin", "esp32-touch-asr-factory.bin",
             "bootloader/bootloader.bin", "partition_table/partition-table.bin",
             "flasher_args.json", "flash_args"]:
    source = build / name
    if source.is_file():
        dest = out / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, dest)

shutil.copyfile(root / "sdkconfig", out / "sdkconfig")
shutil.copyfile(root / "partitions.csv", out / "partitions.csv")
shutil.copyfile(root / "docs" / "FLASHING.md", out / "FLASHING.md")
for filename in ["LICENSE", "NOTICE", "THIRD_PARTY.md", "THIRD_PARTY_FONTS.md"]:
    shutil.copyfile(root / filename, out / filename)

# 2. Font license and LingASR license package.
font_license = root / "licenses" / "NotoSansCJKsc-OFL.txt"
if font_license.is_file():
    dest = out / "licenses" / font_license.name
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(font_license, dest)

# 3. Collect every LICENSE / NOTICE / COPYING from vendored components and
#    managed components (build-time dependencies).
for dirname in ["components", "managed_components"]:
    d = root / dirname
    if not d.is_dir():
        continue
    for source in d.rglob("*"):
        if source.is_file() and source.name.upper().startswith(("LICENSE", "NOTICE", "COPYING")):
            dest = out / "licenses" / source.relative_to(root)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, dest)

# 4. ESP-IDF root notices.
idf = os.environ.get("IDF_PATH")
if idf:
    idf = Path(idf)
    for filename in ["LICENSE", "COPYRIGHT"]:
        if (idf / filename).is_file():
            dest = out / "licenses" / "esp-idf" / filename
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(idf / filename, dest)

# 4b. Bundle the license tree into a single zip. GitHub release asset names
# must be unique, and the tree contains many files called LICENSE / NOTICE,
# so the release ships the zip instead of the bare files. dist/licenses/ is
# still kept for the CI artifact.
license_zip = out / "esp32-touch-asr-licenses.zip"
with zipfile.ZipFile(license_zip, "w", zipfile.ZIP_DEFLATED) as zf:
    for path in sorted((out / "licenses").rglob("*")):
        if path.is_file():
            zf.write(path, path.relative_to(out))

# 5. Checksums. Cover the top-level release files (licenses are inside the zip).
(out / "SHA256SUMS").write_text("".join(
    f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n"
    for path in sorted(out.iterdir()) if path.is_file() and path.name != "SHA256SUMS"
))

# 6. Print the flash offsets for the release body.
args_path = build / "flasher_args.json"
if args_path.is_file():
    args = json.loads(args_path.read_text())
    print("Flash offsets:", args.get("flash_files", {}))
