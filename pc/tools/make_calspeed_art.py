#!/usr/bin/env python3
"""Makes California Speed's pictures for the launcher from a picture of the game's own attract mode (17 December 2026;
since the same evening the loading picture and the logo are the user's own, since 20 December the icon's picture too; the
two placeholders below are written only with --placeholders):

  assets/calspeed-icon.png        the icon's picture (the user's), with transparency
      -> assets/calspeed.ico          the program's icon, cut to the picture, 16 to 256 pixels

  <frame.png>                     a picture of the attract mode's title over the road (calspeed_headless, frame 2730)
      -> assets/calspeed-splash.png   the loading picture: the frame without the coin texts, 1920 pixels wide
      -> assets/calspeed-logo.png     the title, with transparency where the picture is sky, road or scenery

Needs Pillow. Usage: python tools/make_calspeed_art.py [<frame.png> --placeholders]
"""
import os
import sys

from PIL import Image, ImageFilter

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
assets = os.path.join(root, "assets")

# where the title lies in the game's 511 x 384 picture
LOGO_BOX = (128, 36, 388, 118)


def title_alpha(im):
    """the title's letters: red, yellow and orange, their white rims and dark outlines (the sky behind is blue, the
    scenery green or grey); a pixel counts when it is warm or bright and not blue"""
    a = Image.new("L", im.size, 0)
    px, pa = im.load(), a.load()
    for y in range(im.size[1]):
        for x in range(im.size[0]):
            r, g, b = px[x, y][:3]
            warm = r > 120 and r > b + 50
            white = r > 200 and g > 200 and b > 200 and abs(r - b) < 40
            if warm or white:
                pa[x, y] = 255
    # the letters' dark outlines: grow the mask by a pixel and soften its edge
    a = a.filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.GaussianBlur(0.6))
    return a


def make_icon():
    im = Image.open(os.path.join(assets, "calspeed-icon.png")).convert("RGBA")
    # (the nearly invisible rest of the cutting out: it would keep the picture from being cut to its content)
    im.putalpha(im.getchannel("A").point(lambda v: 0 if v < 24 else v))
    im = im.crop(im.getbbox())
    side = max(im.size)
    icon = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    icon.paste(im, ((side - im.size[0]) // 2, (side - im.size[1]) // 2))
    icon = icon.resize((256, 256), Image.LANCZOS)
    icon.save(os.path.join(assets, "calspeed.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])


def make_placeholders(path):
    frame = Image.open(path).convert("RGB")

    splash = frame.crop((0, 0, frame.size[0], 330))
    w = 1920
    splash = splash.resize((w, round(splash.size[1] * w / splash.size[0])), Image.LANCZOS)
    splash.save(os.path.join(assets, "calspeed-splash.png"))

    logo = frame.crop(LOGO_BOX)
    logo = logo.resize((logo.size[0] * 2, logo.size[1] * 2), Image.LANCZOS)
    rgba = logo.convert("RGBA")
    rgba.putalpha(title_alpha(logo))
    rgba.save(os.path.join(assets, "calspeed-logo.png"))


def main():
    if len(sys.argv) == 3 and sys.argv[2] == "--placeholders":
        make_placeholders(sys.argv[1])
    elif len(sys.argv) != 1:
        print(__doc__)
        return 1
    make_icon()
    return 0


if __name__ == "__main__":
    sys.exit(main())
