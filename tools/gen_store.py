"""Generate Mosaico Ideas store assets for Holiday Countdown.

    python tools/gen_store.py --font <NotoSansSC-Regular.ttf> [--utils <esp-mosaico-utils>]

Writes store/icon.png (512x512), preview.png (984x480: the countdown and the
holiday-day greeting, drawn with the device UI's layout, fonts and colours)
and the prebuilt Idea-grid presentations
store/device/<locale>/{display.json,title.mif,body.mif,icon.png} through
Espressif's shared.ideas generator. That generator shapes text with libraqm;
on Windows (no libraqm) a FreeType-only shaper with kerning is swapped in,
which is exact for the Latin and Chinese text used here.

Requires Pillow and freetype-py. The font must cover the Chinese text; Noto Sans
SC (SIL OFL 1.1, license in store/OFL-NotoSansSC.txt) is used for releases.
"""
import argparse
import random
import sys
from pathlib import Path

import freetype
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONTS = ROOT / "components" / "app_ui" / "fonts"

TEXTS = {
    "en": ("Holiday Countdown",
           "Days, hours and minutes to the next public holiday where you are, found "
           "automatically for any country and state. A small animation for each holiday "
           "and a greeting on the day. Tap for later holidays."),
    "zh-CN": ("节日倒计时",
              "自动识别所在国家和地区，显示距离下一个公共假日的天数、小时和分钟。"
              "每个节日都有专属小动画，节日当天送上祝福。轻点查看之后的假日。"),
}

# Colours from components/app_ui (app_ui.c, ui_anim.c).
TEXT = (0xf8, 0xfa, 0xfc)
MUTED = (0x94, 0xa3, 0xb8)
SNOW_BG = (0x0a, 0x18, 0x30)
SNOW_ACCENT = (0xf8, 0x71, 0x71)
LAMP_BG = (0x1a, 0x0e, 0x04)
LAMP_ACCENT = (0xfb, 0xbf, 0x24)


def font(size, bold=True):
    return ImageFont.truetype(str(FONTS / ("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf")), size)


def centered(d, y, s, f, fill, spacing=0):
    """Draw s centred horizontally with its box top at y; return the box bottom."""
    box = d.multiline_textbbox((0, 0), s, font=f, align="center", spacing=spacing)
    w = box[2] - box[0]
    d.multiline_text((240 - w / 2 - box[0], y - box[1]), s, font=f, fill=fill, align="center",
                     spacing=spacing)
    return y + box[3] - box[1]


def round_mask(img, radius=60):
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, img.width - 1, img.height - 1], radius, fill=255)
    out = Image.new("RGB", img.size, (0, 0, 0))
    out.paste(img, (0, 0), mask)
    return out


def snow(img, seed=4):
    d = ImageDraw.Draw(img, "RGBA")
    rng = random.Random(seed)
    for i in range(30):
        x, y = rng.randint(0, 470), rng.randint(0, 470)
        if i % 3 == 0:
            d.text((x, y), "❄", font=font(30 if i % 2 else 20, False), fill=(0xe0, 0xf2, 0xfe, 210))
        else:
            r = rng.randint(2, 4)
            d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 255, 255, rng.randint(150, 240)))


def lamps(img, seed=7):
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    rng = random.Random(seed)
    pts = [(rng.randint(30, 440), rng.randint(20, 460)) for _ in range(16)]
    for x, y in pts:
        g.ellipse([x - 16, y - 16, x + 16, y + 16], fill=(0xf9, 0x73, 0x16, 170))
    glow = glow.filter(ImageFilter.GaussianBlur(9))
    img.paste(glow, (0, 0), glow)
    d = ImageDraw.Draw(img, "RGBA")
    for x, y in pts:
        d.ellipse([x - 5, y - 5, x + 5, y + 5], fill=(0xfd, 0xe0, 0x47, 255))
    for _ in range(12):
        x, y = rng.randint(30, 450), rng.randint(30, 450)
        d.text((x, y), "✦", font=font(20, False), fill=(0xfc, 0xd3, 0x4d, rng.randint(90, 230)))


def screen_countdown():
    img = Image.new("RGB", (480, 480), SNOW_BG)
    snow(img)
    d = ImageDraw.Draw(img)
    centered(d, 34, "New Jersey, US", font(21, False), MUTED)
    y = 92
    y = centered(d, y, "N E X T   H O L I D A Y", font(21, False), SNOW_ACCENT) + 12
    y = centered(d, y, "Christmas Day", font(34), TEXT) + 10
    y = centered(d, y, "Friday, December 25", font(21, False), MUTED) + 6
    y = centered(d, y, "6", font(150), TEXT) + 14
    y = centered(d, y, "D A Y S", font(26), SNOW_ACCENT) + 14
    centered(d, y, "14 h  32 m", font(26), TEXT)
    return round_mask(img)


def screen_today():
    img = Image.new("RGB", (480, 480), LAMP_BG)
    lamps(img)
    d = ImageDraw.Draw(img)
    centered(d, 34, "Maharashtra, IN", font(21, False), MUTED)
    y = 150
    y = centered(d, y, "T O D A Y", font(21, False), LAMP_ACCENT) + 18
    y = centered(d, y, "Happy Diwali!", font(46), TEXT) + 18
    centered(d, y, "Friday, October 29", font(21, False), MUTED)
    centered(d, 404, "Next: Guru Nanak Jayanti in 16 days", font(21, False), MUTED)
    return round_mask(img)


def draw_icon(path, size=512):
    """A tear-off calendar page with sparkles: legible at the grid's 64 px."""
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, size - 1, size - 1], size // 5, fill=SNOW_BG)
    x0, y0, x1, y1 = 106, 118, 406, 420
    d.rounded_rectangle([x0, y0, x1, y1], 34, fill=(0xf8, 0xfa, 0xfc))
    d.rounded_rectangle([x0, y0, x1, y0 + 92], 34, fill=(0xef, 0x44, 0x44))
    d.rectangle([x0, y0 + 50, x1, y0 + 92], fill=(0xef, 0x44, 0x44))
    for x in (180, 332):
        d.rounded_rectangle([x - 12, y0 - 30, x + 12, y0 + 30], 12, fill=(0x94, 0xa3, 0xb8))
    f = font(200)
    box = d.textbbox((0, 0), "6", font=f)
    d.text(((x0 + x1) / 2 - (box[2] - box[0]) / 2 - box[0], y0 + 92 + (y1 - y0 - 92) / 2
            - (box[3] - box[1]) / 2 - box[1]), "6", font=f, fill=SNOW_BG)
    for (x, y, s) in ((430, 92, 70), (66, 412, 56), (440, 430, 40)):
        d.text((x, y), "✦", font=font(s, False), fill=LAMP_ACCENT, anchor="mm")
    img.save(path)


def install_freetype_shaper(ideas_font):
    def _init(self, path, pixels, locale):
        self.face = freetype.Face(str(path))
        self.face.set_pixel_sizes(0, pixels)
        self.pixels, self.locale = pixels, locale
        self.bitmaps = {}
        self.line_height = (self.face.size.height + 63) // 64
        self.ascender = (self.face.size.ascender + 63) // 64

    def _shape(self, text, direction=0):
        """(glyph index, x in 26.6, y, cluster byte offset) per character, left to right."""
        if not text:
            return [], 0, 0
        out, x, prev, offset = [], 0, 0, 0
        for ch in text:
            gid = self.face.get_char_index(ord(ch))
            if not gid:
                raise ValueError(f"The font does not cover {ch!r}")
            if prev:
                x += self.face.get_kerning(prev, gid).x
            out.append((gid, x, 0, offset))
            self.face.load_glyph(gid, freetype.FT_LOAD_DEFAULT)
            x += self.face.glyph.advance.x
            prev, offset = gid, offset + len(ch.encode("utf-8"))
        return out, 0, x

    ideas_font.Font.__init__ = _init
    ideas_font.Font.shape = _shape
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", required=True, type=Path)
    ap.add_argument("--utils", type=Path, default=ROOT / ".." / ".." / "submodule" / "esp-mosaico-utils")
    args = ap.parse_args()

    sys.path.insert(0, str(args.utils.resolve()))
    from shared.ideas import font as ideas_font
    from shared.ideas import generate_resources
    install_freetype_shaper(ideas_font)

    store = ROOT / "store"
    store.mkdir(exist_ok=True)
    icon = store / "icon.png"
    draw_icon(icon)
    preview = Image.new("RGB", (984, 480), (0, 0, 0))
    preview.paste(screen_countdown(), (0, 0))
    preview.paste(screen_today(), (504, 0))
    preview.save(ROOT / "preview.png")
    for locale, (name, desc) in TEXTS.items():
        res = generate_resources(name=name, description=desc, locale=locale, font=args.font, icon=icon)
        d = store / "device" / locale
        d.mkdir(parents=True, exist_ok=True)
        for f in d.iterdir():
            f.unlink()
        for fname, data in res.items():
            (d / fname).write_bytes(data)
        print(locale, {k: len(v) for k, v in res.items()})


if __name__ == "__main__":
    main()
