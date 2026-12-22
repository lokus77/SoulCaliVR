"""Draws frontend/vr-controllers.png, the Controls tab's picture of a headset's controllers.

Own drawing: a pair of generic motion controllers in the flat grey of the other icons.
    python tools/make_vr_icon.py            (needs Pillow; only to change the picture)
"""
import math
import pathlib

from PIL import Image, ImageDraw

W, H, S = 480, 360, 6  # size of the file, and how much larger it is drawn


def hand():
    """The right controller's coverage, upright, in a W/2 x H cell."""
    im = Image.new("L", (W // 2 * S, H * S), 0)
    d = ImageDraw.Draw(im)

    def disc(x, y, r, v):
        d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=v)

    # Trigger, behind the head.
    d.rounded_rectangle([82 * S, 18 * S, 158 * S, 92 * S], radius=26 * S, fill=255)
    # Grip: a capsule that narrows downwards.
    for i in range(400):
        t = i / 399
        disc(122 - 6 * math.sin(t * math.pi / 2), 130 + 172 * t, 41 - 9 * t, 255)
    # A dark line round the head sets it off from both.
    disc(120, 112, 81, 0)
    disc(120, 112, 74, 255)
    # Thumbstick.
    disc(96, 94, 31, 0)
    disc(96, 94, 23, 255)
    # Two buttons and the small system one.
    disc(152, 92, 14, 0)
    disc(142, 131, 14, 0)
    disc(97, 150, 6, 0)
    return im


def main():
    right = hand().rotate(12, resample=Image.BICUBIC, center=(120 * S, 180 * S))
    mask = Image.new("L", (W * S, H * S), 0)
    mask.paste(right, (W // 2 * S, 0))
    mask.paste(right.transpose(Image.FLIP_LEFT_RIGHT), (0, 0))
    mask = mask.resize((W, H), Image.LANCZOS)
    out = Image.new("RGBA", (W, H), (0xCC, 0xCC, 0xCC, 0))
    out.putalpha(mask)
    out.save(pathlib.Path(__file__).parents[1] / "frontend" / "vr-controllers.png", optimize=True)


if __name__ == "__main__":
    main()
