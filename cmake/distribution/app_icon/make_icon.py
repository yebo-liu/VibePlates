#!/usr/bin/env python3
"""Draw the gplates_cc app icon and write every icon file GPlates uses.

    python3 cmake/distribution/app_icon/make_icon.py      (from anywhere; needs Pillow, numpy)

Design: a globe split into two plates - green (subducting, left) and blue (overriding, right) -
that meet at one bold subduction zone, drawn the way GPlates draws them: a red line with
triangular teeth on the overriding-plate side. The orange "cc" badge marks this fork.
No background tile. Drawn at 4x and downsampled, so edges are sharp and anti-aliased.
Writes:
  cmake/distribution/app_icon/icon_1024.png        the master
  cmake/distribution/gplates_desktop_icon.icns     macOS app/Dock icon (via iconutil)
  cmake/distribution/gplates_desktop_icon.ico      Windows exe icon
  src/qt-resources/GPlates-icon-160x160-opaque.png icon shown inside GPlates
"""
import math
import os
import shutil
import subprocess
import tempfile

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.dirname(HERE)
REPO = os.path.dirname(os.path.dirname(DIST))

SIZE = 1024
SS = 4                      # supersampling factor
S = SIZE * SS

GREEN = (46, 160, 104)      # subducting plate
BLUE = (44, 104, 204)       # overriding plate
RED = (222, 38, 46)         # subduction zone
ORANGE = (255, 138, 42)     # fork badge

CX, CY, R = 0.5 * S, 0.49 * S, 0.40 * S          # globe
# The trench is an arc of a big circle centred far to the right, so it bows towards the
# subducting plate like a real island arc.
TX, TY, TR = CX + 1.30 * R, CY - 0.10 * R, 1.45 * R


def circle_mask(cx, cy, r):
    m = Image.new('L', (S, S), 0)
    ImageDraw.Draw(m).ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    return m


def trench_points(n=400):
    """Points along the trench arc, top to bottom, extended past the globe edge."""
    a0 = math.atan2(CY - R * 1.2 - TY, CX - TX)
    a1 = math.atan2(CY + R * 1.2 - TY, CX - TX)
    if a1 < a0:
        a1 += 2 * math.pi
    # Walk the short way (through the left side of the trench circle).
    if a1 - a0 > math.pi:
        a0, a1 = a1, a0 + 2 * math.pi
    return [(TX + TR * math.cos(a0 + (a1 - a0) * i / (n - 1)),
             TY + TR * math.sin(a0 + (a1 - a0) * i / (n - 1))) for i in range(n)]


def draw():
    globe = circle_mask(CX, CY, R)

    # Plates: blue inside the trench circle (right), green outside (left).
    plates = Image.new('RGB', (S, S), GREEN)
    plates.paste(BLUE, mask=circle_mask(TX, TY, TR))

    # Shading: light from the upper left (lighter), darker towards the lower-right limb.
    yy, xx = np.mgrid[0:S:SS, 0:S:SS].astype(np.float32)
    dx, dy = (xx - CX) / R, (yy - CY) / R
    rr = np.clip(dx * dx + dy * dy, 0, 1)
    nz = np.sqrt(1 - rr)
    lx, ly, lz = -0.45, -0.55, 0.70
    lam = np.clip(dx * lx + dy * ly + nz * lz, 0, 1)
    factor = 0.62 + 0.50 * lam
    shade = Image.fromarray(np.clip(factor * 200, 0, 255).astype(np.uint8), 'L').resize((S, S), Image.BICUBIC)
    plates = Image.merge('RGB', [ImageChops.multiply(c, shade) for c in plates.split()])
    plates = Image.eval(plates, lambda v: min(255, int(v * 255 / 200)))

    layer = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    layer.paste(plates, mask=globe)

    # Subduction zone: thick red line with teeth on the overriding (blue, right) side.
    over = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(over)
    pts = trench_points()
    lw = 0.065 * R
    # The line is a ring (the trench is a circular arc), so its edges are exact.
    d.ellipse((TX - TR - lw / 2, TY - TR - lw / 2, TX + TR + lw / 2, TY + TR + lw / 2), fill=RED + (255,))
    d.ellipse((TX - TR + lw / 2, TY - TR + lw / 2, TX + TR - lw / 2, TY + TR - lw / 2), fill=(0, 0, 0, 0))
    # teeth
    spacing, base, height = 0.36 * R, 0.20 * R, 0.19 * R
    cum = [0.0]
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        cum.append(cum[-1] + math.hypot(x1 - x0, y1 - y0))
    total = cum[-1]
    s = (total % spacing) / 2
    j = 0
    while s < total:
        while cum[j + 1] < s:
            j += 1
        (x0, y0), (x1, y1) = pts[j], pts[j + 1]
        f = (s - cum[j]) / (cum[j + 1] - cum[j])
        px, py = x0 + f * (x1 - x0), y0 + f * (y1 - y0)
        tx, ty = (x1 - x0), (y1 - y0)
        n = math.hypot(tx, ty)
        tx, ty = tx / n, ty / n
        nx, ny = (TX - px) / TR, (TY - py) / TR       # towards the trench centre = overriding side
        a = (px - tx * base / 2, py - ty * base / 2)
        b = (px + tx * base / 2, py + ty * base / 2)
        c = (px + nx * (height + lw / 2), py + ny * (height + lw / 2))
        d.polygon([a, b, c], fill=RED + (255,))
        s += spacing
    # White halo around line and teeth so the subduction zone stands out on both plates.
    halo_alpha = over.getchannel('A').filter(ImageFilter.GaussianBlur(0.018 * R)).point(
        lambda v: 255 if v > 8 else int(v * 255 / 8))
    halo = Image.new('RGBA', (S, S), (255, 255, 255, 0))
    halo.putalpha(halo_alpha)
    for part in (halo, over):
        clipped = Image.new('RGBA', (S, S), (0, 0, 0, 0))
        clipped.paste(part, mask=ImageChops.multiply(part.getchannel('A'), globe))
        layer = Image.alpha_composite(layer, clipped)

    # Thin dark rim.
    rim = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(rim).ellipse((CX - R, CY - R, CX + R, CY + R), outline=(16, 24, 48, 255),
                                width=int(0.025 * R))
    layer = Image.alpha_composite(layer, rim)

    # "cc" badge, lower right, with a white ring to lift it off the globe.
    bw, bh = 0.62 * R, 0.42 * R
    bx, by = CX + 0.98 * R - bw, CY + 1.08 * R - bh
    ring = 0.05 * R
    badge = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    bd = ImageDraw.Draw(badge)
    bd.rounded_rectangle((bx - ring, by - ring, bx + bw + ring, by + bh + ring),
                         radius=0.14 * R + ring, fill=(255, 255, 255, 255))
    bd.rounded_rectangle((bx, by, bx + bw, by + bh), radius=0.14 * R, fill=ORANGE + (255,))
    font = ImageFont.truetype('/System/Library/Fonts/SFNSRounded.ttf', int(0.40 * R))
    try:
        font.set_variation_by_name('Heavy')
    except Exception:
        try:
            font.set_variation_by_axes([900])
        except Exception:
            pass
    bd.text((bx + bw / 2, by + bh / 2 - 0.02 * R), 'cc', font=font, fill=(255, 255, 255, 255), anchor='mm')
    layer = Image.alpha_composite(layer, badge)

    # Soft drop shadow under everything.
    alpha = layer.getchannel('A')
    shadow = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    shadow.putalpha(alpha.point(lambda v: v * 0.35).filter(ImageFilter.GaussianBlur(0.02 * S)))
    shadow = ImageChops.offset(shadow, 0, int(0.012 * S))
    out = Image.alpha_composite(shadow, layer)
    return out.resize((SIZE, SIZE), Image.LANCZOS)


def main():
    im = draw()
    im.save(os.path.join(HERE, 'icon_1024.png'))

    tmp = tempfile.mkdtemp()
    iconset = os.path.join(tmp, 'gplates_desktop_icon.iconset')
    os.mkdir(iconset)
    for base in (16, 32, 128, 256, 512):
        im.resize((base, base), Image.LANCZOS).save(os.path.join(iconset, 'icon_%dx%d.png' % (base, base)))
        im.resize((2 * base, 2 * base), Image.LANCZOS).save(
            os.path.join(iconset, 'icon_%dx%d@2x.png' % (base, base)))
    subprocess.check_call(['iconutil', '-c', 'icns', '-o',
                           os.path.join(DIST, 'gplates_desktop_icon.icns'), iconset])
    shutil.rmtree(tmp)

    im.resize((256, 256), Image.LANCZOS).save(
        os.path.join(DIST, 'gplates_desktop_icon.ico'),
        sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    im.resize((160, 160), Image.LANCZOS).save(
        os.path.join(REPO, 'src', 'qt-resources', 'GPlates-icon-160x160-opaque.png'))


if __name__ == '__main__':
    main()
