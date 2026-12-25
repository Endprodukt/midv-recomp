#!/usr/bin/env python3
"""Makes the icons of San Francisco Rush and San Francisco Rush The Rock (25 December 2026) from their pictures:

  assets/rush-icon.png, assets/rock-icon.png    with transparency: the letter R of the game's logo and the car of its
                                                loading picture, both cut out of the user's pictures
      -> assets/rush.ico, assets/rock.ico           16 to 256 pixels

The other pictures are the user's own: <rush|rock>-splash.png the loading picture, <rush|rock>-logo.png the logo (scaled
down). A file of the same name in assets/ replaces any of them.

Needs Pillow. Usage: python tools/make_rush_art.py
"""
import os

from PIL import Image

assets = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")

for game in ("rush", "rock"):
    icon = Image.open(os.path.join(assets, game + "-icon.png")).convert("RGBA").resize((256, 256), Image.LANCZOS)
    icon.save(os.path.join(assets, game + ".ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
