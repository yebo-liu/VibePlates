#!/usr/bin/env python3
# Copyright (C) 2026 Curtin University
#
# This file is part of VibePlates (a fork of GPlates), licensed under the GNU General Public
# License version 2 (see COPYING).
"""Draw the VibePlates app icon and write every icon file the app uses.

    python3 cmake/distribution/app_icon/make_icon.py      (from anywhere; needs Pillow, numpy,
                                                            scipy, scikit-image)

Design ("cracked globe", colours "Terra"): a globe split into made-up tectonic plates by dark
gaps - sand and blue plates, one white - on a deep-blue macOS rounded square, with a few gaps
between a blue and a sand plate drawn red, like subduction zones. The plates are not Earth's:
they come from a random but fixed layout (PLATE_SEED) - a spherical Voronoi diagram with
weighted cells and warped edges, rasterised and smoothed. Drawn at 2x and downsampled.

Writes:
  cmake/distribution/app_icon/icon_1024.png        the master
  cmake/distribution/app_icon/glyph.svg            one-colour mark (eg, for a menu or status bar)
  cmake/distribution/gplates_desktop_icon.icns     macOS app/Dock icon (via iconutil)
  cmake/distribution/gplates_desktop_icon.ico      Windows exe icon
  src/qt-resources/GPlates-icon-160x160-opaque.png icon shown inside the app
"""
import math
import os
import shutil
import subprocess
import tempfile

import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage
from skimage import measure

HERE = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.dirname(HERE)
REPO = os.path.dirname(os.path.dirname(DIST))

SIZE = 1024
SS = 2                          # drawn at 2x, then downsampled
GLOBE_R = 0.365                 # globe radius / icon size
TILE_INSET = 100 / 1024         # macOS icon grid: 824 x 824 rounded square in 1024 x 1024

# The plate layout (all made up): PLATE_SEED picks it; PLATES cells, sizes varying by
# +-PLATE_WEIGHT radians, edges bent by a smooth warp of strength PLATE_WARP.
PLATE_SEED = 8
PLATES = 16
PLATE_WEIGHT = 0.12
PLATE_WARP = 0.4
VIEW = (15.0, 0.0)              # the globe's centre (lat, lon) in the layout
STEP = 0.25                     # the layout is rasterised on a STEP-degree grid ...
SMOOTH_DEG = 2.5                # ... and its plates smoothed by this much
TRENCHES = 2                    # how many blue/sand boundaries are drawn red
GAP = 0.45                      # gap width (in units of the smoothed plate field)
GLYPH_GAP = 0.8                 # wider gaps for the one-colour mark (it is shown tiny)

SCHEME = {                                          # "Terra" (chosen 2026-12-17)
    'tile': ((20, 42, 82), (8, 20, 46)),            # top and bottom of the tile's gradient
    'plates': {'land': (222, 168, 108), 'land2': (205, 145, 88), 'ocean': (37, 99, 168),
               'ocean2': (52, 120, 196), 'ice': (236, 242, 248)},
    'gap': None,                                    # None = the tile shows through the gaps
    'trench': (255, 77, 77),
    'shade': 0.22,                                  # sphere shading strength
}


# ------------------------------------------------------------------------------------ plates
def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


class PlateLayout:
    """Weighted spherical Voronoi cells with warped edges: made-up plates."""

    def __init__(self, seed=PLATE_SEED, k=PLATES, weight=PLATE_WEIGHT, warp=PLATE_WARP):
        rng = np.random.default_rng(seed)
        self.centres = unit(rng.normal(size=(k, 3)))
        self.weights = rng.uniform(-weight, weight, k)
        self.warp = warp
        self.freqs = (0.9, 1.4, 2.0)
        self.phases = rng.uniform(0, 2 * math.pi, (3, 2))
        self.dirs = [unit(rng.normal(size=(3, 3))) for _ in range(3)]

    def classify(self, P):
        """Points (..., 3) on the sphere -> nearest plate, second nearest, distance to the edge."""
        D = np.zeros_like(P)
        for f, ph, d in zip(self.freqs, self.phases, self.dirs):
            s = np.sin(f * (P @ d[0]) + ph[0]) + np.sin(f * (P @ d[1]) + ph[1])
            D += s[..., None] * d[2]
        Q = unit(P + self.warp * D / len(self.freqs))
        ang = np.arccos(np.clip(Q @ self.centres.T, -1, 1)) - self.weights
        order = np.argsort(ang, -1)
        a = np.take_along_axis(ang, order[..., :2], -1)
        return order[..., 0], order[..., 1], (a[..., 1] - a[..., 0]) / 2


def xyz(lat, lon):
    la, lo = np.radians(lat), np.radians(lon)
    return np.stack([np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)], -1)


def smoothed_plates(layout):
    """The layout on a lat/lon grid, small pieces dropped, each plate's indicator blurred."""
    lats = 90 - STEP / 2 - STEP * np.arange(int(180 / STEP))
    lons = -180 + STEP / 2 + STEP * np.arange(int(360 / STEP))
    grid = layout.classify(xyz(*np.meshgrid(lats, lons, indexing='ij')))[0]
    grid = drop_small_pieces(grid, min_cells=int(60 / STEP ** 2))      # pieces under ~60 deg2
    sigma = SMOOTH_DEG / STEP
    labels = sorted(int(v) for v in np.unique(grid))
    stack = np.stack([ndimage.gaussian_filter1d(
        ndimage.gaussian_filter1d((grid == L).astype(np.float32), sigma, axis=0, mode='nearest'),
        sigma, axis=1, mode='wrap') for L in labels])
    return np.array(labels), stack


def fill_unassigned(a):
    a = a.copy()
    while (a < 0).any():
        for sh in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            b = np.roll(a, sh, axis=(0, 1))
            take = (a < 0) & (b >= 0)
            a[take] = b[take]
    return a


def drop_small_pieces(a, min_cells):
    a = a.copy()
    for L in np.unique(a):
        comp, n = ndimage.label(a == L)
        sizes = ndimage.sum(np.ones_like(comp), comp, index=np.arange(1, n + 1))
        for i, s in enumerate(sizes, start=1):
            if s < min_cells:
                a[comp == i] = -1
    return fill_unassigned(a)


def view_matrix(lat0, lon0):
    lo = math.radians(lon0)
    c = xyz(lat0, lon0)
    east = np.array([-math.sin(lo), math.cos(lo), 0.0])
    return np.stack([east, np.cross(c, east), c])     # rows: screen x, screen y, towards viewer


class Globe:
    """The plates on an orthographic globe of radius r (pixels) centred in an n x n image."""

    def __init__(self, smoothed, n, r):
        labels, stack = smoothed
        self.n, self.r = n, r
        ys, xs = np.mgrid[0:n, 0:n].astype(np.float64)
        self.X = (xs + 0.5 - n / 2) / r
        self.Y = -(ys + 0.5 - n / 2) / r
        rr = self.X ** 2 + self.Y ** 2
        self.inside = rr <= 1
        self.Z = np.sqrt(np.clip(1 - rr, 0, None))
        self.M = view_matrix(*VIEW)
        G = np.stack([self.X, self.Y, self.Z], -1)[self.inside] @ self.M
        lat = np.degrees(np.arcsin(np.clip(G[:, 2], -1, 1)))
        lon = np.degrees(np.arctan2(G[:, 1], G[:, 0]))
        coords = np.array([(90 - lat) / STEP - 0.5, (lon + 180) / STEP - 0.5])
        top1 = np.full(len(lat), -1.0)
        top2 = np.full(len(lat), -1.0)
        best = np.zeros(len(lat), np.int64)
        second = np.zeros(len(lat), np.int64)
        for L, layer in zip(labels, stack):
            v = ndimage.map_coordinates(layer, coords, order=1, mode='grid-wrap')
            up = v > top1
            mid = ~up & (v > top2)
            second = np.where(up, best, np.where(mid, L, second))
            top2 = np.where(up, top1, np.where(mid, v, top2))
            best = np.where(up, L, best)
            top1 = np.where(up, v, top1)
        self.plate = np.full((n, n), -1)
        self.other = np.full((n, n), -1)
        self.margin = np.full((n, n), 9.0)    # small where two plates are about equally strong
        self.plate[self.inside], self.other[self.inside] = best, second
        self.margin[self.inside] = top1 - top2

    def gaps(self, width):
        return self.inside & (self.margin < width)

    def kinds(self, layout):
        """Plate -> 'land', 'land2', 'ocean', 'ocean2' or 'ice', no two neighbours alike;
        and the plate pairs whose boundary is drawn red."""
        g = self.gaps(GAP)
        pairs = {}
        for a, b in zip(self.plate[g], self.other[g]):
            key = (int(min(a, b)), int(max(a, b)))
            pairs[key] = pairs.get(key, 0) + 1
        visible = [int(p) for p in np.unique(self.plate[self.inside])]
        area = {p: int((self.plate == p).sum()) for p in visible}
        # the southernmost visible plate is ice; the rest alternate blue / sand, biggest first
        ice = min(visible, key=lambda p: (self.M @ layout.centres[p])[1])
        kinds = {ice: 'ice'}
        order = ['ocean', 'land', 'ocean2', 'land2']
        for p in sorted(visible, key=lambda p: -area[p]):
            if p in kinds:
                continue
            taken = {kinds.get(b if a == p else a) for (a, b) in pairs if p in (a, b)}
            kinds[p] = next((k for k in order if k not in taken), order[0])
        mixed = [(n, key) for key, n in pairs.items() if key[0] in kinds and key[1] in kinds
                 and {kinds[key[0]].rstrip('2'), kinds[key[1]].rstrip('2')} == {'land', 'ocean'}]
        return kinds, {key for _n, key in sorted(mixed, reverse=True)[:TRENCHES]}


# ------------------------------------------------------------------------------------ icon
def rounded_square(n):
    """macOS-style continuous-corner square (superellipse)."""
    ys, xs = np.mgrid[0:n, 0:n].astype(np.float64)
    h = n * (0.5 - TILE_INSET)
    u = np.abs((xs + 0.5 - n / 2) / h)
    v = np.abs((ys + 0.5 - n / 2) / h)
    return (u ** 5 + v ** 5) <= 1


def draw_icon(layout, scheme=SCHEME):
    n = SIZE * SS
    t = np.linspace(0, 1, n)[:, None, None]
    top, bot = scheme['tile']
    img = np.array(top, float) * (1 - t) + np.array(bot, float) * t
    img = np.repeat(img, n, axis=1)
    alpha = rounded_square(n).astype(float)

    g = Globe(smoothed_plates(layout), n, n * GLOBE_R)
    kinds, trenches = g.kinds(layout)
    col = np.zeros((n, n, 3))
    for p, kind in kinds.items():
        col[g.plate == p] = scheme['plates'][kind]
    # soft light from the upper left
    L = np.array([-0.45, 0.55, 0.70])
    L /= np.linalg.norm(L)
    lam = g.X * L[0] + g.Y * L[1] + g.Z * L[2]
    col *= (1 + scheme['shade'] * (lam - 0.55))[..., None]
    gaps = g.gaps(GAP)
    plates_px = g.inside & ~gaps
    img[plates_px] = col[plates_px]
    if scheme['gap'] is not None:
        img[gaps] = scheme['gap']
    red = np.zeros((n, n), bool)
    for a, b in trenches:
        red |= ((g.plate == a) & (g.other == b)) | ((g.plate == b) & (g.other == a))
    img[gaps & red] = scheme['trench']

    rgba = np.dstack([np.clip(img, 0, 255), alpha * 255]).astype(np.uint8)
    icon = Image.fromarray(rgba, 'RGBA').resize((SIZE, SIZE), Image.LANCZOS)
    # drop shadow, as on macOS icons
    shadow = Image.new('RGBA', icon.size, (0, 0, 0, 0))
    shadow.putalpha(icon.split()[3].filter(ImageFilter.GaussianBlur(SIZE * 0.012))
                    .point(lambda v: int(v * 0.35)))
    shadow = shadow.transform(shadow.size, Image.AFFINE, (1, 0, 0, 0, 1, -SIZE * 0.008))
    out = Image.new('RGBA', icon.size, (0, 0, 0, 0))
    out.alpha_composite(shadow)
    out.alpha_composite(icon)
    return out


# ------------------------------------------------------------------------------------ glyph
def glyph_mask(layout, n=1024):
    """One colour: the globe minus (wider) gaps, filling the square."""
    g = Globe(smoothed_plates(layout), n, n * 0.5)
    return g.inside & ~g.gaps(GLYPH_GAP)


def write_glyph_svg(mask, path):
    """Trace the mask into an SVG path (viewBox 0 0 1000 1000, even-odd fill)."""
    n = mask.shape[0]
    padded = np.pad(mask.astype(float), 1)
    d = []
    for c in measure.find_contours(padded, 0.5):
        c = measure.approximate_polygon(c, tolerance=0.6)
        if len(c) < 4:
            continue
        pts = [((x - 1) * 1000 / n, (y - 1) * 1000 / n) for y, x in c]
        d.append('M' + ' L'.join('%.1f %.1f' % p for p in pts) + ' Z')
    with open(path, 'w') as f:
        f.write('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1000">\n'
                '<path fill-rule="evenodd" d="%s"/>\n</svg>\n' % ' '.join(d))


def main():
    layout = PlateLayout()
    im = draw_icon(layout)
    im.save(os.path.join(HERE, 'icon_1024.png'))
    write_glyph_svg(glyph_mask(layout), os.path.join(HERE, 'glyph.svg'))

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
