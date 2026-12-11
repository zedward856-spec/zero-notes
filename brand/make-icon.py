#!/usr/bin/env python3
"""Zero Notes' logo: a white Optic pill with the red recording dot on the left and REC in black
(Play Bold, the Optic font), on the black rounded tile of the launcher's icons.
    python3 brand/make-icon.py   ->  brand/icon-100.png, store/icon-256.png"""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = os.path.join(HERE, "..", "assets", "fonts", "Play-Bold.ttf")
WHITE, BLACK, RED = (255, 255, 255, 255), (0, 0, 0, 255), (255, 59, 48, 255)


def icon(size):
    """Each shape is drawn 8x larger as a mask, shrunk, and cut at half coverage, then the shapes are
    stacked in their full colours: no pixel is a blend (no dimmer edges on the rounded corners)."""
    S = 8
    n = size * S
    pw, ph = int(n * 0.84), int(n * 0.40)   # the pill
    px, py = (n - pw) // 2, (n - ph) // 2
    r = int(ph * 0.24)                      # the red dot, on the left inside the pill
    cx, cy = px + ph // 2, py + ph // 2
    font = ImageFont.truetype(FONT, int(ph * 0.62))
    l, t, rr, b = font.getbbox("REC")
    tx0 = cx + r + int(ph * 0.16)           # the text fills the rest of the pill, centred in it
    tx1 = px + pw - int(ph * 0.30)
    x = tx0 + ((tx1 - tx0) - (rr - l)) // 2 - l
    y = cy - (b - t) // 2 - t

    def mask(draw):
        m = Image.new("L", (n, n), 0)
        draw(ImageDraw.Draw(m))
        return m.resize((size, size), Image.BOX).point(lambda v: 255 if v >= 128 else 0)

    layers = [
        (BLACK, mask(lambda d: d.rounded_rectangle((0, 0, n - 1, n - 1), radius=int(n * 0.22), fill=255))),
        (WHITE, mask(lambda d: d.rounded_rectangle((px, py, px + pw, py + ph), radius=ph // 2, fill=255))),
        (RED, mask(lambda d: d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255))),
        (BLACK, mask(lambda d: d.text((x, y), "REC", font=font, fill=255))),
    ]
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    for col, m in layers:
        im.paste(Image.new("RGBA", (size, size), col), (0, 0), m)
    return im


icon(100).save(os.path.join(HERE, "icon-100.png"))
icon(256).save(os.path.join(HERE, "..", "store", "icon-256.png"))
print("brand/icon-100.png store/icon-256.png")
