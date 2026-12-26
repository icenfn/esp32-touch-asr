"""Generate docs/preview.png — a design mockup (not a photo) of the device.

Drawn with Pillow only; the firmware itself is unaffected. Re-run after
changing the UI palette if you want the mockup to stay in sync:

    python3 tools/gen_preview.py
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
out = root / "docs" / "preview.png"
font_path = Path("/tmp/opencode/fontwork/NotoSansSC.ttf")

BG = (16, 19, 24)
SURFACE = (25, 28, 32)
CARD = (32, 36, 42)
HIGH = (41, 46, 53)
OUTLINE = (52, 58, 64)
ACCENT = (183, 199, 255)
ON_ACCENT = (29, 43, 77)
MUTED = (174, 181, 191)
WHITE = (242, 244, 248)
SHELL = (38, 42, 50)
SHELL_EDGE = (90, 98, 110)

W, H = 1200, 760


def font(size):
    return ImageFont.truetype(str(font_path), size)


img = Image.new("RGB", (W, H), BG)
d = ImageDraw.Draw(img)

# Soft accent glow behind the device.
for r in range(340, 0, -4):
    a = int(28 * (1 - r / 340))
    d.ellipse([600 - r, 400 - r, 600 + r, 400 + r], fill=(30 + a, 36 + a, 56 + a))

# ---- Device shell -----------------------------------------------------------
dx, dy, dw, dh = 400, 60, 400, 640  # device rect
shell_r = 64
d.rounded_rectangle(
    [dx - 10, dy - 10, dx + dw + 10, dy + dh + 10],
    radius=shell_r + 8,
    fill=SHELL,
    outline=SHELL_EDGE,
    width=2,
)
d.rounded_rectangle([dx, dy, dx + dw, dy + dh], radius=shell_r, fill=BG, outline=(24, 28, 34), width=4)
# bottom speaker slit
d.rounded_rectangle([dx + dw / 2 - 46, dy + dh - 16, dx + dw / 2 + 46, dy + dh - 11], radius=2, fill=(8, 10, 13))

# ---- Screen content (mirrors main/ui.cpp layout at 410x502) ----------------
sx, sy, sw, sh = dx + 18, dy + 18, dw - 36, dh - 36
scale = min(sw / 410, sh / 502)
vw, vh = int(410 * scale), int(502 * scale)
vx, vy = sx + (sw - vw) // 2, sy + (sh - vh) // 2
d.rounded_rectangle([vx, vy, vx + vw, vy + vh], radius=12, fill=BG)

def P(x, y):
    return (vx + x * scale, vy + y * scale)

def rect(x, y, w, h, r, fill=None, outline=None, width=1):
    d.rounded_rectangle([*P(x, y), *P(x + w, y + h)], radius=int(r * scale), fill=fill, outline=outline, width=width)

def text(x, y, s, size, color, anchor="la"):
    d.text(P(x, y), s, font=font(int(size * scale)), fill=color, anchor=anchor)

# status bar: clock left, battery box with fill + percentage right,
# in the rounded-corner safe area (14 left / 36 right / 9 top)
text(14, 9, "09:41", 15, WHITE)
rect(320, 9, 54, 24, 7, outline=MUTED)
rect(323, 12, 36, 18, 4, fill=ACCENT)
d.text(P(341, 21), "86", font=font(int(11 * scale)), fill=WHITE, anchor="mm")
rect(372, 17, 2, 10, 1, fill=MUTED)
# title
text(20, 50, "语音速记", 22, WHITE)
text(20, 87, "LingASR 离线识别，录音仅驻留内存", 12, MUTED)
# countdown ring + record button (body starts at y=50; arc top 62, button top 83)
cx, cy = 205, 175 + 50
r_arc, r_btn = 113, 92
d.ellipse([P(cx - r_arc, cy - r_arc), P(cx + r_arc, cy + r_arc)], outline=OUTLINE, width=6)
d.arc([P(cx - r_arc, cy - r_arc), P(cx + r_arc, cy + r_arc)], 250, 290, fill=ACCENT, width=6)
d.ellipse([P(cx - r_btn, cy - r_btn), P(cx + r_btn, cy + r_btn)], fill=ACCENT)
# mic glyph inside the button
mw = 26 * scale
d.rounded_rectangle([P(cx - mw / 2, cy - 34 * scale), P(cx + mw / 2, cy + 12 * scale)], radius=int(mw / 2), fill=ON_ACCENT)
d.arc([P(cx - 24 * scale, cy - 24 * scale), P(cx + 24 * scale, cy + 24 * scale)], 0, 180, fill=ON_ACCENT, width=5)
d.line([P(cx, cy + 12 * scale), P(cx, cy + 30 * scale)], fill=ON_ACCENT, width=5)
d.line([P(cx - 13 * scale, cy + 32 * scale), P(cx + 13 * scale, cy + 32 * scale)], fill=ON_ACCENT, width=5)
# hint + sub
text(205, 296 + 50, "长按说话", 20, WHITE, anchor="ma")
text(205, 338 + 50, "松手后自动离线识别，无需联网", 12, MUTED, anchor="ma")
# settings pill
rect(130, 370 + 50, 150, 46, 23, fill=CARD, outline=OUTLINE)
text(205, 381 + 50, "设置", 14, ACCENT, anchor="ma")

# ---- Caption ---------------------------------------------------------------
tx, ty = 860, 250
d.text((tx, ty), "esp32-touch-asr", font=font(40), fill=WHITE)
d.text((tx + 2, ty + 58), "Waveshare ESP32-S3-Touch-AMOLED-2.06", font=font(18), fill=MUTED)
d.text((tx + 2, ty + 92), "离线语音速记 · LingASR 本地识别", font=font(18), fill=MUTED)
for i, line in enumerate(
    [
        "长按录音 · 松手识别 · 本地回放",
        "录音只驻留内存，不写存储卡",
        "设置 / 亮度 / 振动 / 息屏唤醒方式掉电保存",
    ]
):
    d.text((tx + 2, ty + 140 + i * 34), "· " + line, font=font(16), fill=ACCENT)
d.rounded_rectangle([tx - 2, ty + 262, tx + 316, ty + 298], radius=10, fill=(28, 32, 40), outline=OUTLINE)
d.text((tx + 14, ty + 270), "设计示意图（mockup），非实拍", font=font(16), fill=MUTED)

img.save(out)
print("wrote", out, img.size)
