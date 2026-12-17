#!/usr/bin/env python3
"""Makes the base map that the rain radar panel draws the rain on.

The radar panel shows RainViewer's latest radar image (512 x 512 px, zoom 7 at 512 px
tiles, which is web-map zoom 8) centred on a point. This script draws a dark land/sea map
of exactly the same area, so the device only has to lay the rain on top of it.

  pip install pillow numpy global-land-mask
  python3 radar_map.py --lat 9.5916 --lon 99.9814 --out radar-map.png \
      --label "Ko Samui,9.47,100.07" --label "Surat Thani,9.14,99.33"

Copy the PNG to Home Assistant's /config/www/bedside/ and set "radar": {"map": ...} in the
screen's JSON (see README.md). Land data: GLOBE 1 km land mask (global-land-mask package).
"""
import argparse
import math

import numpy as np
from global_land_mask import globe
from PIL import Image, ImageDraw, ImageFilter, ImageFont

SIZE = 512             # the radar image is 512 x 512
WORLD = 256 * 2 ** 8   # web-mercator world width in px at zoom 8
SEA = (18, 24, 32)     # #121820
LAND = (35, 42, 51)    # #232A33
COAST = (58, 69, 82)   # #3A4552
TEXT = (141, 151, 165) # #8D97A5


def world_xy(lat, lon):
    x = (lon + 180) / 360 * WORLD
    s = math.sin(math.radians(lat))
    y = (0.5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)) * WORLD
    return x, y


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--lon", type=float, required=True)
    ap.add_argument("--out", default="radar-map.png")
    ap.add_argument("--label", action="append", default=[], help='"Name,lat,lon"')
    ap.add_argument("--font", default=None, help="TTF font for labels (Montserrat looks like the screen)")
    a = ap.parse_args()

    cx, cy = world_xy(a.lat, a.lon)
    ss = 3  # supersampling for smooth coasts
    n = SIZE * ss
    px = cx - SIZE / 2 + (np.arange(n) + 0.5) / ss
    py = cy - SIZE / 2 + (np.arange(n) + 0.5) / ss
    lons = px / WORLD * 360 - 180
    lats = np.degrees(np.arctan(np.sinh(np.pi * (1 - 2 * py / WORLD))))
    lon_g, lat_g = np.meshgrid(lons, lats)
    land = globe.is_land(lat_g, lon_g).astype(np.float32)
    big = Image.fromarray((land * 255).astype(np.uint8))
    mask = big.resize((SIZE, SIZE), Image.BOX)

    img = Image.new("RGB", (SIZE, SIZE), SEA)
    img.paste(Image.new("RGB", (SIZE, SIZE), LAND), mask=mask)
    # a thin, soft coastline
    edge = big.filter(ImageFilter.FIND_EDGES).filter(ImageFilter.MaxFilter(3)).resize((SIZE, SIZE), Image.BOX)
    img.paste(Image.new("RGB", (SIZE, SIZE), COAST), mask=edge.point(lambda v: min(255, v * 2)))

    d = ImageDraw.Draw(img)
    font = ImageFont.load_default(12)
    if a.font:
        font = ImageFont.truetype(a.font, 12)
        try:
            font.set_variation_by_name("Medium")
        except Exception:
            pass
    for spec in a.label:
        name, lat, lon = spec.rsplit(",", 2)
        x, y = world_xy(float(lat), float(lon))
        x, y = x - cx + SIZE / 2, y - cy + SIZE / 2
        d.text((x, y), name, fill=TEXT, font=font, anchor="lm")
    # a palette PNG: small (a few KB) and exact colours on the screen
    img.quantize(colors=64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(a.out)
    print(f"wrote {a.out} ({SIZE}x{SIZE}, centre {a.lat},{a.lon})")


if __name__ == "__main__":
    main()
