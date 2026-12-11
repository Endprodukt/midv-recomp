#!/usr/bin/env python3
"""Makes the pictures that are made from the ones the user supplied (27 November 2026):

  assets/offroad-icon-source.png   Off Road Challenge's icon, with transparency
      -> assets/offroad-icon.png   the same in a square
      -> assets/offroad.ico        the program's icon, 16 to 256 pixels
  assets/vunit-logo.png            the "V-Unit Recompiler" logo, with transparency
      -> assets/launcher-logo.png  the launcher's logo: with its transparency, and a white rim around the shapes so
                                   that the black letters can be read on the launcher's backdrop
      -> assets/launcher-icon-v.png, launcher.ico
                                   the launcher's icon: the logo's red emblem across the black V of "V-UNIT"

The loading picture, assets/offroad-splash.png, is the user's picture as it is. Needs Pillow.

Usage: python tools/make_offroad_art.py
"""
import os

from PIL import Image, ImageFilter

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
assets = os.path.join(root, "assets")


def solid(im):
    """the picture's nearly opaque pixels (alpha 250 to 254, as the pictures came) made opaque"""
    im = im.convert("RGBA")
    r, g, b, a = im.split()
    return Image.merge("RGBA", (r, g, b, a.point(lambda v: 255 if v >= 250 else v)))


def launcher_icon(im):
    """the logo's red emblem across the black V - the first letter of the logo's upper line"""
    import numpy as np
    src = np.asarray(im)
    a = src.astype(int)
    opaque = a[..., 3] > 60
    red = opaque & (a[..., 0] > 150) & (a[..., 1] < 110)
    black = opaque & (a[..., 0] < 110) & (a[..., 1] < 110) & (a[..., 2] < 110)
    ys, xs = np.nonzero(red)
    eb = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
    h, w = black.shape
    # the V: the black shape that begins farthest to the left in the upper line (the upper six tenths of the picture)
    start = None
    for x in range((eb[0] + eb[2]) // 2, w):
        col = np.nonzero(black[:h * 6 // 10, x])[0]
        if len(col):
            start = (col[0], x)
            break
    shape = np.zeros_like(black)
    shape[start] = True
    stack = [start]
    while stack:
        y, x = stack.pop()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            v, u = y + dy, x + dx
            if 0 <= v < h and 0 <= u < w and black[v, u] and not shape[v, u]:
                shape[v, u] = True
                stack.append((v, u))
    ys, xs = np.nonzero(shape)
    vb = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
    grown = np.asarray(Image.fromarray(shape.astype(np.uint8) * 255, "L").filter(ImageFilter.MaxFilter(5))) > 0
    v_px = src.copy()
    v_px[..., 3] = np.where(grown & (a[..., 0] < 140), src[..., 3], 0)
    letter = Image.fromarray(v_px, "RGBA").crop((vb[0] - 3, vb[1] - 3, vb[2] + 3, vb[3] + 3))
    e_px = src.copy()
    e_px[..., 3] = np.where(a[..., 0] > 120, src[..., 3], 0)        # (the emblem alone: no letter that reaches into its box)
    emblem = Image.fromarray(e_px, "RGBA").crop(eb)
    # The V stands behind the emblem, larger than it, and the emblem lies across it: both can be read, and neither covers
    # the other's shape. Each has a white rim, so that the black V shows on a dark taskbar and the red on the black.
    size = 1024

    def placed(img, width, cx, cy):
        height = width * img.size[1] // img.size[0]
        layer = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        layer.alpha_composite(img.resize((width, height), Image.LANCZOS), (int(cx - width / 2), int(cy - height / 2)))
        return layer

    def rim(layer, reach):
        white = Image.new("RGBA", (size, size), (255, 255, 255, 0))
        white.putalpha(layer.getchannel("A").filter(ImageFilter.MaxFilter(reach)).filter(ImageFilter.GaussianBlur(2)))
        return white

    v_layer = placed(letter, int(size * 0.84), size * 0.5, size * 0.52)
    e_layer = placed(emblem, int(size * 0.94), size * 0.5, size * 0.50)
    icon = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    for layer in (rim(v_layer, 17), v_layer, rim(e_layer, 21), e_layer):
        icon.alpha_composite(layer)
    icon.save(os.path.join(assets, "launcher-icon-v.png"))
    icon.save(os.path.join(assets, "launcher.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])


def main():
    icon = solid(Image.open(os.path.join(assets, "offroad-icon-source.png")))
    icon = icon.crop(icon.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox())
    side = max(icon.size)
    square = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    square.paste(icon, ((side - icon.size[0]) // 2, (side - icon.size[1]) // 2))
    square.save(os.path.join(assets, "offroad-icon.png"))
    square.save(os.path.join(assets, "offroad.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])

    logo = solid(Image.open(os.path.join(assets, "vunit-logo.png")))
    logo = logo.crop(logo.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox())
    pad = logo.size[1] // 12
    room = Image.new("RGBA", (logo.size[0] + 2 * pad, logo.size[1] + 2 * pad), (0, 0, 0, 0))
    room.paste(logo, (pad, pad), logo)
    width = 1200
    room = room.resize((width, room.size[1] * width // room.size[0]), Image.LANCZOS)
    rim = room.getchannel("A").filter(ImageFilter.MaxFilter(13)).filter(ImageFilter.GaussianBlur(2.5))
    flat = Image.new("RGBA", room.size, (255, 255, 255, 0))
    flat.putalpha(rim)
    flat.alpha_composite(room)
    flat.save(os.path.join(assets, "launcher-logo.png"))
    launcher_icon(Image.open(os.path.join(assets, "vunit-logo.png")).convert("RGBA"))
    print("wrote offroad-icon.png (%d x %d), offroad.ico, launcher-logo.png (%d x %d), launcher-icon-v.png, launcher.ico" % (side, side, flat.size[0], flat.size[1]))


if __name__ == "__main__":
    main()
