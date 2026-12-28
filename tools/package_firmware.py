"""Package the IDF build on GitHub Actions. Keep notices inside the single image."""
import csv
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import zipfile

root = Path(__file__).resolve().parents[1]
build, dist = root / 'build', root / 'dist'
dist.mkdir(exist_ok=True)
for name in ('bootloader/bootloader.bin', 'partition_table/partition-table.bin',
             'esp32-touch-asr.bin', 'flash_args', 'flasher_args.json'):
    shutil.copy(build / name, dist)
for name in ('sdkconfig', 'partitions.csv', 'README.md'):
    shutil.copy(root / name, dist)

config = set((dist / 'sdkconfig').read_text().splitlines())
for setting in ('CONFIG_PM_ENABLE=y', 'CONFIG_BSP_LCD_RGB_BOUNCE_BUFFER_HEIGHT=40',
                'CONFIG_SPIRAM_USE_MALLOC=y', 'CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=256',
                'CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=65536', 'CONFIG_NVS_ALLOCATE_CACHE_IN_SPIRAM=y',
                'CONFIG_LV_DEF_REFR_PERIOD=20', 'CONFIG_LV_USE_TEXTAREA=y', 'CONFIG_LV_USE_BUTTONMATRIX=y'):
    assert setting in config, f'Build did not enable {setting}'

notices = dist / 'esp32-touch-asr-licenses.zip'
with zipfile.ZipFile(notices, 'w', zipfile.ZIP_DEFLATED) as z:
    for name in ('LICENSE', 'NOTICE', 'THIRD_PARTY.md', 'THIRD_PARTY_FONTS.md',
                 'licenses/NotoSansCJKsc-OFL.txt', 'assets/asr/LICENSE.md', 'assets/asr/NOTICE'):
        z.write(root / name, name)
    for folder in ('components', 'managed_components', 'assets/asr/licenses'):
        for path in sorted((root / folder).rglob('*')):
            if path.is_file() and ('licenses' in path.parts or
                                   path.name.upper().startswith(('LICENSE', 'NOTICE', 'COPYING'))):
                z.write(path, path.relative_to(root))
    for name in ('LICENSE', 'COPYRIGHT'):
        path = Path(os.environ['IDF_PATH']) / name
        if path.exists():
            z.write(path, f'esp-idf/{name}')

parts = {row[0].strip(): (int(row[3], 0), int(row[4], 0))
         for row in csv.reader((root / 'partitions.csv').read_text().splitlines())
         if row and not row[0].startswith('#')}
offset, capacity = parts['notices']
assert notices.stat().st_size <= capacity, 'notices partition too small'
image = dist / 'esp32-touch-asr-factory.bin'
subprocess.run(['esptool.py', '--chip', 'esp32s3', 'merge_bin', '-o', str(image),
                '--fill-flash-size', '16MB', '@flash_args', hex(offset), str(notices)],
               cwd=build, check=True)
data = image.read_bytes()
assert len(data) == 16 * 1024 * 1024
app = (dist / 'esp32-touch-asr.bin').read_bytes()
start, size = parts['factory']
assert len(app) <= size and data[start:start + len(app)] == app
assert data[offset:offset + notices.stat().st_size] == notices.read_bytes()
assert data[parts['memo'][0]:] == b'\xff' * parts['memo'][1]
for part, name in [('asr_model', 'model'), ('asr_front', 'frontend'),
                   ('asr_tokens', 'tokens'), ('asr_backend', 'decoder')]:
    asset = (root / 'assets/asr' / (name + '.bin')).read_bytes()
    start, size = parts[part]
    assert len(asset) <= size and data[start:start + len(asset)] == asset, part

(dist / 'SHA256SUMS').write_text(''.join(
    f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n'
    for p in sorted(dist.iterdir()) if p.is_file() and p.name != 'SHA256SUMS'))
with open(os.environ['GITHUB_ENV'], 'a') as env:
    print('FACTORY_SHA=' + hashlib.sha256(data).hexdigest(), file=env)
