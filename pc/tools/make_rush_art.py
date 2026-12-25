#!/usr/bin/env python3
"""Makes the launcher's pictures of San Francisco Rush and San Francisco Rush The Rock from pictures of the games' own
attract modes (25 December 2026; to be replaced by pictures of the user's own, as California Speed's were: a file of the
same name in assets/ is all it takes, see make_calspeed_art.py for the icon):

  <title.png>   the title picture while "PRESS GAS TO START" has faded out (calspeed_headless: Rush frame 1884, The Rock 3960)
      -> assets/<rush|rock>-splash.png   the loading picture: without the line of the credits, 1920 pixels wide
  <logo.png>    the title alone (Rush frame 1988, the picture behind it dark; The Rock 3888, before the bars close)
      -> assets/<rush|rock>-logo.png     the title, with transparency where the picture is dark
      -> assets/<rush|rock>.ico          its first letter, 16 to 256 pixels

Needs Pillow. Usage: python tools/make_rush_art.py <rush|rock> <title.png> <logo.png>
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFilter

assets = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")

# where the title and its first letter lie in the game's 511 x 384 picture
LOGO_BOX = {"rush": (4, 52, 446, 176), "rock": (4, 116, 507, 252)}
LETTER_BOX = {"rush": (18, 62, 130, 160), "rock": (8, 128, 88, 216)}


def with_alpha(im, low, high):
    """what is dark becomes transparent"""
    im = im.convert("RGB")
    a = Image.new("L", im.size)
    a.putdata([max(0, min(255, (max(p) - low) * 255 // (high - low))) for p in im.getdata()])
    out = im.convert("RGBA")
    out.putalpha(a.filter(ImageFilter.GaussianBlur(0.8)))
    return out


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in LOGO_BOX:
        print(__doc__)
        return 1
    game, title, logo = sys.argv[1], Image.open(sys.argv[2]).convert("RGB"), Image.open(sys.argv[3]).convert("RGB")
    splash = title.crop((0, 0, title.size[0], 346))
    splash = splash.resize((1920, round(splash.size[1] * 1920 / splash.size[0])), Image.LANCZOS)
    splash.save(os.path.join(assets, game + "-splash.png"))
    big = logo.crop(LOGO_BOX[game])
    big = big.resize((big.size[0] * 2, big.size[1] * 2), Image.LANCZOS)
    with_alpha(big, 40, 120).save(os.path.join(assets, game + "-logo.png"))
    letter = logo.crop(LETTER_BOX[game])
    side = max(letter.size)
    icon = Image.new("RGB", (side + 8, side + 8), (14, 12, 18))
    icon.paste(letter, ((side + 8 - letter.size[0]) // 2, (side + 8 - letter.size[1]) // 2))
    icon = icon.resize((256, 256), Image.LANCZOS).convert("RGBA")
    mask = Image.new("L", (1024, 1024), 0)
    ImageDraw.Draw(mask).rounded_rectangle((8, 8, 1016, 1016), 180, fill=255)
    icon.putalpha(mask.resize((256, 256), Image.LANCZOS))
    icon.save(os.path.join(assets, game + ".ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    return 0


if __name__ == "__main__":
    sys.exit(main())
