"""A 1600 x 1600 test picture: colour gradients to judge the dither, and an
"OBEN" arrow so a wrongly turned Crop is obvious. Writes a PNG and raw RGBA.
A label, if given, goes above the arrow to tell several pictures apart."""
import colorsys, sys
from PIL import Image, ImageDraw, ImageFont
N = 1600
img = Image.new("RGB", (N, N))
px = img.load()
for y in range(N):
    for x in range(N):
        r, g, b = colorsys.hls_to_rgb(x / N, 0.15 + 0.7 * y / N, 0.9)
        px[x, y] = (int(r * 255), int(g * 255), int(b * 255))
d = ImageDraw.Draw(img)
f = ImageFont.truetype(sys.argv[1], 150)
d.rectangle((560, 560, 1040, 1040), fill="white", outline="black", width=12)
d.polygon([(800, 600), (700, 760), (900, 760)], fill="black")
d.rectangle((770, 760, 830, 900), fill="black")
d.text((800, 990), "OBEN", font=f, fill="black", anchor="ms")
if len(sys.argv) > 4:
    d.text((800, 540), sys.argv[4], font=f, fill="black", anchor="ms",
           stroke_width=12, stroke_fill="white")
img.convert("RGBA").save(sys.argv[2])
open(sys.argv[3], "wb").write(img.convert("RGBA").tobytes())
