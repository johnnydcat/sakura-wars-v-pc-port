#!/usr/bin/env python3
"""make_icon.py: draws installer/win/app.ico, the icon of the port's Windows programs (the setup program, the
installer and the game). An original drawing made here from shapes (a five-petal blossom on a dark tile): nothing
of the game's art. Needs Pillow; run again only to change the icon (the .ico is committed)."""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw


def draw(n):
    s = 8  # supersampling
    w = n * s
    im = Image.new("RGBA", (w, w), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, w - 1, w - 1), radius=w * 0.2, fill=(34, 30, 48, 255))
    c = w / 2
    for k in range(5):  # petals: ellipses turned round the centre, each with a notch at its tip
        ang = math.radians(-90 + 72 * k)
        petal = Image.new("RGBA", (w, w), (0, 0, 0, 0))
        pd = ImageDraw.Draw(petal)
        pd.ellipse((c - w * 0.15, c - w * 0.42, c + w * 0.15, c - w * 0.04), fill=(246, 168, 196, 255))
        pd.polygon([(c - w * 0.035, c - w * 0.43), (c + w * 0.035, c - w * 0.43), (c, c - w * 0.35)], fill=(0, 0, 0, 0))
        petal = petal.rotate(-math.degrees(ang) - 90, resample=Image.BICUBIC, center=(c, c))
        im.alpha_composite(petal)
    d = ImageDraw.Draw(im)
    d.ellipse((c - w * 0.07, c - w * 0.07, c + w * 0.07, c + w * 0.07), fill=(214, 84, 132, 255))
    return im.resize((n, n), Image.LANCZOS)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).with_name("app.ico")
    sizes = [16, 24, 32, 48, 64, 256]
    draw(256).save(out, format="ICO", sizes=[(n, n) for n in sizes])
    print(out, out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
