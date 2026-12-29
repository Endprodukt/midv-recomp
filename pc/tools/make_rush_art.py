#!/usr/bin/env python3
"""Makes the icons of San Francisco Rush and San Francisco Rush The Rock (25 December 2026) from their pictures:

  assets/rush-icon.png, assets/rock-icon.png    with transparency: the letter R of the game's logo and the car of its
                                                loading picture, both cut out of the user's pictures
  assets/rush2049-icon.png                      San Francisco Rush 2049's: the emblem and the letter R of its logo
  assets/cartfury-icon.png                      CART Fury's: the user's picture (28 December 2026)
      -> assets/rush.ico, assets/rock.ico, assets/rush2049.ico, assets/cartfury.ico   16 to 256 pixels

The other pictures are the user's own: <rush|rock|rush2049|cartfury>-splash.png the loading picture, <...>-logo.png the logo (scaled
down). A file of the same name in assets/ replaces any of them.

Needs Pillow. Usage: python tools/make_rush_art.py
"""
import os

from PIL import Image

assets = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")

for game in ("rush", "rock", "rush2049", "cartfury"):
    icon = Image.open(os.path.join(assets, game + "-icon.png")).convert("RGBA").resize((256, 256), Image.LANCZOS)
    icon.save(os.path.join(assets, game + ".ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
