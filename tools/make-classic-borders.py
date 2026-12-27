#!/usr/bin/env python3
# Porpoise - draws the classic side panels (5.5): materials, seen in a plain
# room light. No glows. Beside make-borders.py's and make-tv-borders.py's.
#
#   walnut          dark walnut boards, a brass line by the picture
#   oak             light oak, a steel line
#   wood-paneling   70s wall paneling: planks with dark grooves
#   tv-console      a rosewood console TV: speaker cloth, a curved tube
#   hifi            hi-fi speakers in walnut cabinets, one each side
#   cassette        a brushed metal tape deck: reels, a meter, knobs
#   leather         brown leather with stitching
#   indigo          indigo console plastic, with vents
#   tide            Porpoise's teals as flat waves
#   ink             near-black, fine contour lines and a small dolphin
#
# Needs numpy, opencv, Pillow and imagequant.  SPDX-License-Identifier: GPL-3.0-or-later
import importlib.util
import math
import os
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ARGS = sys.argv[1:]
sys.argv = sys.argv[:1]
spec = importlib.util.spec_from_file_location("tv", os.path.join(ROOT, "tools", "make-tv-borders.py"))
tv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tv)
mb = tv.mb
W, H, SW = 1920, 1080, 240
OUT = ARGS[0] if ARGS else os.path.join(ROOT, "assets", "borders")
ONLY = ARGS[1:]


def noise(rng, h, w, ch, cw):
    """Smooth noise, -1..1: a grid of ch x cw values, drawn out to h x w."""
    g = rng.uniform(-1, 1, (ch, cw)).astype(np.float32)
    return cv2.resize(g, (w, h), interpolation=cv2.INTER_CUBIC)


def ramp(t, colors):
    """t 0..1 through a list of colors."""
    t = np.clip(t, 0, 1) * (len(colors) - 1)
    c = np.array(colors, np.float32)
    i = np.minimum(t.astype(int), len(colors) - 2)
    f = (t - i)[..., None]
    return c[i] * (1 - f) + c[i + 1] * f


def wood(seed, w, h, colors, rings=7.0, arch=1.0, pores=0.10):
    """A flat-sawn board: rings cut into long arches down its middle, straighter
    toward its edges, with fine dark pores along the grain."""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    u = (x - w * (0.5 + rng.uniform(-0.18, 0.18))) / 240.0
    v = (y - h * rng.uniform(0.35, 0.65)) / 1080.0
    u = u + 0.05 * noise(rng, h, w, 7, 3) + 0.012 * noise(rng, h, w, 40, 8)
    d = np.sqrt((u * 1.9) ** 2 + (v * 0.62 * arch) ** 2 + 0.004) + 0.03 * noise(rng, h, w, 5, 4)
    ring = (d * rings) % 1.0
    ring = np.where(ring < 0.82, ring / 0.82, (1 - ring) / 0.18)  # a slow darkening, then a quick edge
    tone = 0.55 * ring + 0.25 * (0.5 + 0.5 * noise(rng, h, w, 6, 5)) + 0.10
    streak = cv2.GaussianBlur(rng.random((h, w)).astype(np.float32), (0, 0), sigmaX=0.7, sigmaY=26)
    streak = (streak - streak.mean()) / (streak.std() + 1e-6)
    tone += 0.05 * streak
    fine = cv2.GaussianBlur(rng.random((h, w)).astype(np.float32), (0, 0), sigmaX=0.45, sigmaY=7)
    fine = (fine - fine.mean()) / (fine.std() + 1e-6)
    rgb = ramp(1 - tone, colors)
    return rgb * (1 - pores * np.clip(fine - 0.9, 0, 1.6))[..., None]


WALNUT = [(40, 24, 16), (72, 44, 28), (101, 65, 42), (128, 86, 57)]
OAK = [(133, 94, 54), (171, 128, 80), (198, 157, 107), (214, 177, 129)]
HONEY = [(72, 41, 20), (112, 68, 35), (148, 95, 52), (171, 117, 70)]
ROSEWOOD = [(28, 11, 9), (63, 24, 17), (98, 41, 27), (124, 58, 38)]


def light(rgb, left, top=0.10, side=0.10):
    """Room light: a little brighter at the top, darker toward the screen's edge."""
    h, w = rgb.shape[:2]
    y = np.linspace(1 + top, 1 - top, h, dtype=np.float32)[:, None, None]
    x = np.linspace(1 - side, 1 + side * 0.4, w, dtype=np.float32)[None, :, None]
    return rgb * y * (x if left else x[:, ::-1])


def panels(left, right):
    """The two sides as a whole picture, the middle clear."""
    img = np.zeros((H, W, 4), np.uint8)
    for rgb, x0 in ((left, 0), (right, W - SW)):
        img[:, x0:x0 + SW, :3] = np.clip(rgb, 0, 255)
        img[:, x0:x0 + SW, 3] = 255
    return Image.fromarray(img, "RGBA")


def edge(img, color, width=5, dark=(0, 0, 0)):
    """A thin strip by the picture on each side: metal, its own light and shadow."""
    d = ImageDraw.Draw(img)
    r, g, b = color
    for i in range(width):
        k = 1.22 - 0.5 * i / max(1, width - 1)
        c = tuple(int(min(255, v * k)) for v in (r, g, b)) + (255,)
        d.line([(SW - 1 - i, 0), (SW - 1 - i, H)], fill=c)
        d.line([(W - SW + i, 0), (W - SW + i, H)], fill=c)
    shade = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shade)
    for i in range(14):
        a = int(110 * (1 - i / 14) ** 2)
        sd.line([(SW - 1 - width - i, 0), (SW - 1 - width - i, H)], fill=dark + (a,))
        sd.line([(W - SW + width + i, 0), (W - SW + width + i, H)], fill=dark + (a,))
    img.alpha_composite(shade)
    return img


def shadowed(img, draw, blur=8, dy=5, alpha=150):
    """draw(ImageDraw, fill) as a shape: its soft shadow only."""
    m = Image.new("L", (W, H), 0)
    draw(ImageDraw.Draw(m))
    s = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    s.putalpha(m.transform(m.size, Image.AFFINE, (1, 0, 0, 0, 1, -dy)).filter(ImageFilter.GaussianBlur(blur)).point(
        lambda a: a * alpha // 255))
    img.alpha_composite(s)


def aa(img, draw, s=3):
    """draw(ImageDraw, s) at s times the size, laid on smoothly."""
    for x0 in (0, W - SW):
        t = Image.new("RGBA", (SW * s, H * s), (0, 0, 0, 0))
        draw(ImageDraw.Draw(t), s, x0 == 0)
        img.alpha_composite(t.resize((SW, H), Image.LANCZOS), (x0, 0))


def walnut():
    img = panels(light(wood(5, SW, H, WALNUT, 8), True), light(wood(12, SW, H, WALNUT, 8), False))
    return edge(img, (176, 140, 78), 5)


def oak():
    img = panels(light(wood(21, SW, H, OAK, 9, 1.2, 0.07), True, 0.06, 0.06),
                 light(wood(34, SW, H, OAK, 9, 1.2, 0.07), False, 0.06, 0.06))
    return edge(img, (150, 154, 160), 5, (60, 36, 16))


def wood_paneling():
    def side(seed, left):
        out, widths = [], [58, 96, 86] if left else [86, 96, 58]
        for i, w in enumerate(widths):
            p = wood(seed + i * 7, w, H, HONEY, 6, 1.5, 0.12) * (1 + 0.05 * math.sin(seed + i * 2.3))
            groove = np.ones(w, np.float32)
            groove[:4] = (0.22, 0.30, 0.50, 0.80)
            groove[4:7] = 1.12
            groove[-2:] = (0.86, 0.62)
            out.append(p * groove[None, :, None])
        return light(np.concatenate(out, 1), left, 0.12, 0.08)
    return edge(panels(side(41, True), side(77, False)), (64, 40, 24), 6)


def cloth(seed, h, w, a, b):
    """Woven speaker cloth."""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    weave = 0.5 + 0.25 * np.sin(x * math.pi / 2.5) + 0.25 * np.sin(y * math.pi / 2.5)
    over = ((x // 5 + y // 5) % 2) * 0.18
    rng = np.random.default_rng(seed)
    t = np.clip(weave * 0.8 + over + 0.10 * noise(rng, h, w, h // 6, w // 6), 0, 1)
    return ramp(t, [a, b])


def tv_console():
    left = light(wood(52, SW, H, ROSEWOOD, 9, 1.1, 0.10), True)
    right = light(wood(63, SW, H, ROSEWOOD, 9, 1.1, 0.10), False)
    img = Image.fromarray(np.dstack([np.clip(np.concatenate(
        [left, np.tile(left[:, -1:], (1, W - 2 * SW, 1)), right], 1), 0, 255), np.full((H, W), 255)]).astype(np.uint8), "RGBA")
    # speaker cloth in a brass frame, both sides
    for x0 in (30, W - 30 - 150):
        c = cloth(x0, 780, 150, (96, 74, 48), (196, 168, 122))
        shadowed(img, lambda d: d.rounded_rectangle([x0 - 7, 143, x0 + 157, 937], 10, fill=255), 10, 6)
        d = ImageDraw.Draw(img)
        d.rounded_rectangle([x0 - 7, 143, x0 + 157, 937], 10, fill=(172, 136, 74, 255))
        d.rounded_rectangle([x0 - 4, 146, x0 + 154, 934], 8, fill=(116, 88, 44, 255))
        img.paste(Image.fromarray(np.clip(c, 0, 255).astype(np.uint8), "RGB"), (x0, 150))
        shade = np.zeros((780, 150, 4), np.uint8)
        yy, xx = np.mgrid[0:780, 0:150]
        shade[..., 3] = np.clip(120 - 9 * np.minimum(yy, xx), 0, 120)
        img.alpha_composite(Image.fromarray(shade, "RGBA"), (x0, 150))
        for k in range(1, 5):  # thin wood slats over the cloth
            y = 150 + k * 156
            d.rectangle([x0, y + 5, x0 + 149, y + 8], fill=(0, 0, 0, 255))
            d.rectangle([x0, y - 5, x0 + 149, y + 5], fill=(104, 46, 30, 255))
            d.line([(x0, y - 5), (x0 + 149, y - 5)], fill=(156, 86, 60, 255))
    hole = tv.tube_opening(20, 74, 11)
    ring = hole.filter(ImageFilter.MaxFilter(45))
    trim = mb.vgradient((214, 184, 120), (120, 92, 46))
    from PIL import ImageChops
    trim.putalpha(ImageChops.subtract(ring, hole))
    img.alpha_composite(trim)
    return mb.bevel_opening(img, hole, lip_px=33, light=(236, 214, 160), shadow=0.94)


def hifi():
    img = panels(light(wood(71, SW, H, WALNUT, 8), True), light(wood(88, SW, H, WALNUT, 8), False))
    for left in (True, False):
        x0 = 0 if left else W - SW
        shadowed(img, lambda d: d.rounded_rectangle([x0 + 22, 40, x0 + SW - 28 + (0 if left else 6), H - 40], 12, fill=255), 8, 4, 120)

    def baffle(d, s, left):
        a, b = (22, SW - 28) if left else (28, SW - 22)
        cx = (a + b) / 2

        def ring(cy, r, fill, outline=None, w=0):
            d.ellipse([(cx - r) * s, (cy - r) * s, (cx + r) * s, (cy + r) * s], fill=fill, outline=outline, width=w * s)
        d.rounded_rectangle([a * s, 40 * s, b * s, (H - 40) * s], 12 * s, fill=(26, 26, 28, 255), outline=(52, 52, 56, 255), width=2 * s)
        for cy, r in ((190, 44), (430, 74), (760, 88)):
            ring(cy, r, (62, 63, 67, 255))
            ring(cy, r - 3, (132, 134, 140, 255))
            ring(cy, r - 6, (88, 90, 95, 255))
            ring(cy, r - 10, (17, 17, 18, 255))
            for i in range(6 if r > 50 else 4):
                t = 2 * math.pi * (i + 0.5) / (6 if r > 50 else 4)
                x, y = cx + math.cos(t) * (r - 5), cy + math.sin(t) * (r - 5)
                d.ellipse([(x - 2.4) * s, (y - 2.4) * s, (x + 2.4) * s, (y + 2.4) * s], fill=(28, 28, 30, 255))
            if r > 50:  # the cone: steps of dark paper, then its dust cap
                n = 26
                for i in range(n):
                    k = i / (n - 1)
                    v = int(30 + 34 * k)
                    ring(cy, (r - 20) * (1 - k * 0.62), (v, v, v + 1, 255))
                n = 14
                for i in range(n):
                    k = i / (n - 1)
                    v = int(24 + 44 * k)
                    rr = (r - 20) * 0.36 * (1 - k)
                    d.ellipse([(cx - rr - 3 * k) * s, (cy - rr - 4 * k) * s, (cx + rr - 3 * k) * s, (cy + rr - 4 * k) * s], fill=(v, v, v + 2, 255))
            else:  # the tweeter: a silver dome
                n = 20
                for i in range(n):
                    k = i / (n - 1)
                    v = int(104 + 118 * k)
                    rr = 17 * (1 - k)
                    d.ellipse([(cx - rr - 3 * k) * s, (cy - rr - 4 * k) * s, (cx + rr - 3 * k) * s, (cy + rr - 4 * k) * s], fill=(v, v, min(255, v + 5), 255))
        d.rounded_rectangle([(cx - 40) * s, 926 * s, (cx + 40) * s, 966 * s], 20 * s, fill=(8, 8, 9, 255), outline=(60, 60, 64, 255), width=2 * s)
    aa(img, baffle)
    return edge(img, (92, 60, 38), 4)


def brushed(seed, w, h, base):
    rng = np.random.default_rng(seed)
    n = cv2.GaussianBlur(rng.random((h, w)).astype(np.float32), (0, 0), sigmaX=30, sigmaY=0.6)
    n = (n - n.mean()) / n.std()
    y = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    sheen = 1.0 + 0.10 * np.cos(y * math.pi * 3.0)
    return (np.array(base, np.float32)[None, None] * (sheen + 0.022 * n)[..., None])


def cassette():
    img = panels(brushed(4, SW, H, (172, 172, 168)), brushed(9, SW, H, (172, 172, 168)))
    for left in (True, False):
        x0 = 0 if left else W - SW
        shadowed(img, lambda d: d.rounded_rectangle([x0 + 24, 60, x0 + 216, 620], 14, fill=255), 7, 3, 130)

    def deck(d, s, left):
        R = lambda x0, y0, x1, y1, r, **k: d.rounded_rectangle([x0 * s, y0 * s, x1 * s, y1 * s], r * s, **k)
        R(24, 60, 216, 620, 14, fill=(22, 22, 24, 255), outline=(96, 96, 98, 255), width=2 * s)
        R(36, 74, 204, 606, 8, fill=(34, 33, 35, 255))
        # the tape inside: its label, two reels
        R(48, 96, 192, 584, 10, fill=(206, 198, 178, 255))
        for i, c in enumerate(((201, 84, 44), (226, 146, 52), (44, 122, 128))):
            d.rectangle([(54 + i * 11) * s, 104 * s, (63 + i * 11) * s, 576 * s], fill=c + (255,))
        R(98, 160, 178, 520, 34, fill=(30, 28, 28, 255))
        for cy, tape in ((240, 32 if left else 20), (440, 20 if left else 32)):
            cx = 138
            d.ellipse([(cx - tape - 4) * s, (cy - tape - 4) * s, (cx + tape + 4) * s, (cy + tape + 4) * s], fill=(66, 40, 28, 255))
            d.ellipse([(cx - 17) * s, (cy - 17) * s, (cx + 17) * s, (cy + 17) * s], fill=(236, 234, 228, 255))
            d.ellipse([(cx - 11) * s, (cy - 11) * s, (cx + 11) * s, (cy + 11) * s], fill=(28, 28, 30, 255))
            for k in range(6):
                t = math.pi * k / 3 + 0.3
                x, y = cx + math.cos(t) * 10, cy + math.sin(t) * 10
                d.ellipse([(x - 2.6) * s, (y - 2.6) * s, (x + 2.6) * s, (y + 2.6) * s], fill=(236, 234, 228, 255))
        # a needle meter, warm paper
        R(24, 660, 216, 800, 10, fill=(24, 24, 26, 255), outline=(96, 96, 98, 255), width=2 * s)
        R(34, 670, 206, 790, 6, fill=(238, 222, 178, 255))
        px, py = 120, 812
        for k in range(11):
            t = math.radians(-38 + 7.6 * k)
            a0, a1 = 108, 120 if k % 2 == 0 else 115
            c = (176, 42, 30, 255) if k >= 8 else (52, 44, 34, 255)
            d.line([((px + math.sin(t) * a0) * s, (py - math.cos(t) * a0) * s), ((px + math.sin(t) * a1) * s, (py - math.cos(t) * a1) * s)], fill=c, width=2 * s)
        t = math.radians(12 if left else -14)
        d.line([((px + math.sin(t) * 26) * s, (py - math.cos(t) * 26) * s), ((px + math.sin(t) * 112) * s, (py - math.cos(t) * 112) * s)], fill=(24, 22, 20, 255), width=2 * s)
        # two knobs
        for cx in (72, 168):
            cy = 900
            d.ellipse([(cx - 37) * s, (cy - 33) * s, (cx + 37) * s, (cy + 41) * s], fill=(0, 0, 0, 70))
            n = 18
            for i in range(n):
                k = i / (n - 1)
                v = int(120 + 96 * k)
                r = 34 - 3 * k
                d.ellipse([(cx - r) * s, (cy - r - k) * s, (cx + r) * s, (cy + r - k) * s], fill=(v, v, v - 3, 255))
            d.ellipse([(cx - 25) * s, (cy - 26) * s, (cx + 25) * s, (cy + 24) * s], fill=(188, 188, 184, 255), outline=(140, 140, 136, 255), width=s)
            a = math.radians(-40 if cx == 72 else 30)
            d.line([((cx + math.sin(a) * 11) * s, (cy - math.cos(a) * 11) * s), ((cx + math.sin(a) * 23) * s, (cy - math.cos(a) * 23) * s)], fill=(196, 74, 38, 255), width=4 * s)
        for i in range(4):  # keys
            x = 30 + i * 46
            R(x, 980, x + 40, 1024, 5, fill=(30, 30, 32, 255), outline=(82, 82, 84, 255), width=s)
            d.line([((x + 4) * s, 983 * s), ((x + 36) * s, 983 * s)], fill=(120, 120, 122, 255), width=2 * s)
    aa(img, deck)
    return edge(img, (90, 90, 88), 4)


def leather():
    def side(seed, left):
        rng = np.random.default_rng(seed)
        # pebbled grain: the ridges between scattered cells
        n = 5200
        pts = np.stack([rng.uniform(0, SW, n), rng.uniform(0, H, n)], 1).astype(np.float32)
        lab = np.full((H, SW), 255, np.uint8)
        for px, py in pts:
            lab[int(py), int(px)] = 0
        dist = cv2.distanceTransform(lab, cv2.DIST_L2, 5)
        cell = np.clip(dist / 6.5, 0, 1)
        bump = cv2.GaussianBlur(1 - cell, (0, 0), 0.9)
        lit = 1.0 + 1.3 * cv2.Sobel(bump, cv2.CV_32F, 0, 1, ksize=3) * -0.10
        tone = 0.80 + 0.22 * bump + 0.07 * noise(rng, H, SW, 9, 4)
        rgb = np.array((112, 66, 38), np.float32)[None, None] * (tone * lit)[..., None]
        return light(rgb, left, 0.14, 0.14)
    img = panels(side(3, True), side(8, False))

    def stitch(d, s, left):
        x = SW - 26 if left else 26
        d.line([(x * s, 0), (x * s, H * s)], fill=(52, 28, 16, 150), width=5 * s)
        for y in range(6, H, 27):
            d.line([((x + 1) * s, (y + 2) * s), ((x + 1) * s, (y + 17) * s)], fill=(30, 14, 8, 170), width=5 * s)
            d.line([(x * s, y * s), (x * s, (y + 15) * s)], fill=(222, 190, 142, 255), width=4 * s)
    aa(img, stitch)
    return edge(img, (74, 42, 24), 5)


def indigo():
    y = np.linspace(0, 1, H, dtype=np.float32)[:, None, None]
    base = np.array((104, 98, 176), np.float32) * (1 - y) + np.array((66, 60, 128), np.float32) * y
    side = np.tile(base, (1, SW, 1))
    img = panels(light(side, True, 0.02, 0.10), light(side, False, 0.02, 0.10))

    def parts(d, s, left):
        # vents, a round of screws and a parting line, as molded
        for i in range(13):
            y = 690 + i * 22
            d.rounded_rectangle([58 * s, y * s, 182 * s, (y + 11) * s], 5 * s, fill=(34, 30, 72, 255))
            d.line([(62 * s, (y + 11.5) * s), (178 * s, (y + 11.5) * s)], fill=(140, 134, 208, 200), width=s)
        for yy in (60, H - 60):
            cx = 44 if left else SW - 44
            d.ellipse([(cx - 11) * s, (yy - 11) * s, (cx + 11) * s, (yy + 11) * s], fill=(44, 40, 92, 255))
            d.ellipse([(cx - 8) * s, (yy - 8) * s, (cx + 8) * s, (yy + 8) * s], fill=(122, 122, 132, 255))
            d.line([((cx - 5) * s, (yy - 3) * s), ((cx + 5) * s, (yy + 3) * s)], fill=(52, 52, 60, 255), width=3 * s)
        for yy in (118, 640):
            d.line([(0, yy * s), (SW * s, yy * s)], fill=(44, 40, 92, 255), width=2 * s)
            d.line([(0, (yy + 2) * s), (SW * s, (yy + 2) * s)], fill=(140, 134, 208, 150), width=s)
        # a square lid with rounded corners, a handle's hollow in it
        d.rounded_rectangle([40 * s, 180 * s, 200 * s, 580 * s], 26 * s, fill=(92, 86, 162, 255), outline=(50, 46, 104, 255), width=3 * s)
        d.rounded_rectangle([44 * s, 184 * s, 196 * s, 576 * s], 23 * s, outline=(140, 134, 208, 110), width=s)
        d.rounded_rectangle([78 * s, 500 * s, 162 * s, 546 * s], 20 * s, fill=(58, 53, 116, 255))
        d.ellipse([80 * s, 250 * s, 160 * s, 330 * s], fill=(84, 78, 152, 255), outline=(56, 51, 112, 255), width=2 * s)
    aa(img, parts)
    return edge(img, (50, 46, 104), 5)


def dolphin(img, cx, cy, size, color):
    m = Image.open(os.path.join(ROOT, "assets", "brand", "dolphin-mask.png")).convert("RGBA")
    a = m.getchannel("A") if m.getchannel("A").getextrema()[0] < 255 else m.convert("L")
    a = a.resize((size, size), Image.LANCZOS)
    layer = Image.new("RGBA", (size, size), color + (0,))
    layer.putalpha(a)
    img.alpha_composite(layer, (int(cx - size / 2), int(cy - size / 2)))


def tide():
    flat = np.zeros((H, SW, 3), np.float32) + np.array((6, 24, 38), np.float32)
    img = panels(flat, flat)
    colors = [(10, 44, 64), (12, 66, 90), (14, 92, 120), (20, 126, 158), (34, 166, 200), (53, 210, 255)]

    def waves(d, s, left):
        off = 0 if left else W - SW
        for i, c in enumerate(colors):
            y0 = 420 + i * 118
            pts = [(0, H * s)]
            for x in range(0, SW + 2, 2):
                X = x + off
                y = y0 + 30 * math.sin(X / 74.0 + i * 1.7) + 12 * math.sin(X / 31.0 + i * 0.9)
                pts.append((x * s, y * s))
            pts.append((SW * s, H * s))
            d.polygon(pts, fill=c + (255,))
    aa(img, waves)
    dolphin(img, SW / 2, 230, 132, (53, 210, 255))
    dolphin(img, W - SW / 2, 230, 132, (53, 210, 255))
    return edge(img, (20, 84, 108), 4)


def ink():
    img = np.zeros((H, W, 4), np.uint8)
    rng = np.random.default_rng(19)
    f = noise(rng, H, W, 7, 13) + 0.45 * noise(rng, H, W, 14, 26)
    gx, gy = cv2.Sobel(f, cv2.CV_32F, 1, 0, ksize=3) / 8, cv2.Sobel(f, cv2.CV_32F, 0, 1, ksize=3) / 8
    g = np.sqrt(gx * gx + gy * gy) + 1e-6
    k = f / 0.16
    dist = np.abs(k - np.round(k)) * 0.16 / g  # pixels to the nearest contour
    line = np.clip(1.5 - dist, 0, 1) * np.where(np.round(k) % 4 == 0, 1.0, 0.45)
    y = np.linspace(0, 1, H, dtype=np.float32)[:, None]
    base = np.array((15, 19, 25), np.float32) * (1 - 0.35 * y[..., None])
    rgb = base + (np.array((44, 128, 154), np.float32) - base) * (line * 0.72)[..., None]
    img[..., :3] = np.clip(rgb, 0, 255)
    img[..., 3] = 255
    img[:, SW:W - SW] = 0
    img = Image.fromarray(img, "RGBA")
    for cx in (SW / 2, W - SW / 2):
        ImageDraw.Draw(img).ellipse([cx - 58, H - 208, cx + 58, H - 92], fill=(12, 16, 21, 255), outline=(44, 128, 154, 255), width=2)
        dolphin(img, cx, H - 150, 78, (53, 210, 255))
    return edge(img, (36, 46, 56), 4)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    total = 0
    for name, fn in (("walnut", walnut), ("oak", oak), ("wood-paneling", wood_paneling), ("tv-console", tv_console),
                     ("hifi", hifi), ("cassette", cassette), ("leather", leather), ("indigo", indigo), ("tide", tide), ("ink", ink)):
        if ONLY and name not in ONLY:
            continue
        n = mb.save_png(fn(), os.path.join(OUT, name + ".png"))
        total += n
        print("wrote", name, n)
    print("total", total)
