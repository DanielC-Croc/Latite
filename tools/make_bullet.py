"""Rebuilds the brand bullet: the user's Caliber cartridge facing right with the
word "Caliber" baked into the casing in a bold, scratchy cartoon face.

Font: Rubik Mono One (SIL Open Font License 1.1, Copyright 2015 The Rubik Project
Authors, https://github.com/googlefonts/rubik). The face is a heavy monospaced
grotesque with slightly irregular strokes, which reads scratchy at small sizes
without losing the cartoon weight.
"""
import os
import urllib.request

from PIL import Image, ImageDraw, ImageFont, ImageFilter

SRC = "assets/caliber_raw.png"
DST = "assets/caliber.png"
FONT_DIR = "assets/fonts"
FONT = os.path.join(FONT_DIR, "RubikMonoOne-Regular.ttf")
FONT_URL = "https://raw.githubusercontent.com/google/fonts/main/ofl/rubikmonoone/RubikMonoOne-Regular.ttf"
FALLBACK_URL = FONT_URL

SS = 3  # supersampling

os.makedirs(FONT_DIR, exist_ok=True)
if not os.path.exists(FONT):
    for url in (FONT_URL, FALLBACK_URL):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
            with urllib.request.urlopen(req, timeout=30) as r:
                data = r.read()
            if len(data) > 20000:
                open(FONT, "wb").write(data)
                print("downloaded", url, len(data))
                break
        except Exception as e:  # noqa: BLE001
            print("failed", url, e)
assert os.path.exists(FONT), "font download failed"

# The drawing points up, so a clockwise turn makes the bullet fly right.
rot = Image.open(SRC).convert("RGBA").rotate(-90, expand=True)
BW, BH = rot.size
W, H = BW + 24, BH + 24  # small margin for the outline
S = SS

base = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
base.alpha_composite(rot.resize((BW * S, BH * S), Image.LANCZOS))

# Detect the casing interior: opaque pixels in the middle band, excluding the
# dark outline so the lettering sits on the olive body.
rgb = base.convert("RGB")
px = rgb.load()
interior_min_x, interior_max_x = BW * S, 0
mid_y = H * S // 2
for y in (mid_y - 40 * S, mid_y, mid_y + 40 * S):
    for x in range(BW * S):
        r, g, b = px[x + 12 * S, y]
        if max(r, g, b) > 90:  # olive body, not the near-black outline
            interior_min_x = min(interior_min_x, x)
            interior_max_x = max(interior_max_x, x)
span = interior_max_x - interior_min_x
print("interior x", interior_min_x, interior_max_x, "span", span)

text = "CALIBER"
# Size the word to 86% of the usable casing width.
target_w = int(span * 0.86)
size = 10
while size < 2000:
    font = ImageFont.truetype(FONT, size * S)
    l, t, r, b = font.getbbox(text)
    if (r - l) > target_w:
        break
    size += 1
font = ImageFont.truetype(FONT, (size - 1) * S)
l, t, r, b = font.getbbox(text)
tw, th = r - l, b - t
# Centre the glyphs themselves: getbbox() includes the font's ascent padding.
x0 = 12 * S + interior_min_x + (span - tw) // 2 - l
y0 = ((H * S) - th) // 2 - t + int(H * S * 0.03)

# Cartoon lettering: dark outline, cream face, soft drop shadow, slight tilt.
shadow = Image.new("RGBA", base.size, (0, 0, 0, 0))
sd = ImageDraw.Draw(shadow)
sd.text((x0 + 3 * S, y0 + 5 * S), text, font=font, fill=(0, 0, 0, 140))
shadow = shadow.filter(ImageFilter.GaussianBlur(2 * S))

outline = Image.new("RGBA", base.size, (0, 0, 0, 0))
od = ImageDraw.Draw(outline)
od.text((x0, y0), text, font=font, fill=(26, 30, 18, 255), stroke_width=0)
grown = Image.new("RGBA", base.size, (0, 0, 0, 0))
gd = ImageDraw.Draw(grown)
gd.text((x0, y0), text, font=font, fill=(26, 30, 18, 255), stroke_width=5 * S)
grown = grown.filter(ImageFilter.MaxFilter(3))  # round the corners of the stroke

face = Image.new("RGBA", base.size, (0, 0, 0, 0))
fd = ImageDraw.Draw(face)
fd.text((x0, y0), text, font=font, fill=(242, 238, 214, 255))

# Crisp shadow of the lettering, classic cartoon depth.
hard = Image.new("RGBA", base.size, (0, 0, 0, 0))
hd = ImageDraw.Draw(hard)
hd.text((x0 + 4 * S, y0 + 6 * S), text, font=font, fill=(26, 30, 18, 255), stroke_width=5 * S)
hard = hard.filter(ImageFilter.MaxFilter(3))

base.alpha_composite(hard)
base.alpha_composite(grown)
base.alpha_composite(face)

final = base.resize((W, H), Image.LANCZOS)
final.save(DST)
print("saved", DST, final.size, "font size", size)
