#!/usr/bin/env python3
# Porpoise - the PS5 home screen's art for the title, drawn from Ruben's logo
# (tools/brand/porp-logo-wordmark-color.svg), as picked from the 5.5 mock-ups:
#   sce_sys/icon0.png            the tile: the dolphin over the name, on a gray gradient (512x512)
#   sce_sys/pic0.dds, pic1.dds   the backdrop: the same gray, a faded dolphin (3840x2160 BC7, as
#                                tools/validate-assets.sh requires)
#   assets/brand/home-logo.png   the logo in place of the name on Porpoise's page
#                                (tools/tile-helper puts it there)
#   BC7ENC=path/to/bc7enc python3 tools/make-ps5-art.py      (needs numpy, Pillow and rsvg-convert)
# bc7enc: github.com/richgel999/bc7enc_rdo. (Not its smaller, rate-distortion mode: it tints this gradient in blotches.)
# The art before 5.5 is in tools/ps5-art/5.1.
# SPDX-License-Identifier: GPL-3.0-or-later
import io
import math
import os
import re
import struct
import subprocess
import tempfile

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYS = os.path.join(ROOT, "sce_sys")
LOGO = open(os.path.join(ROOT, "tools", "brand", "porp-logo-wordmark-color.svg")).read()
PARTS = re.findall(r"(?s)<(?:path|ellipse|rect)\b.*?/>", LOGO)
DOLPHIN = [p for p in PARTS if 'class="st1"' in p]
NAME = [p for p in PARTS if 'class="st0"' in p]
# Where they are in the logo's own units: x, y, right, bottom.
DOLPHIN_BOX, NAME_BOX = (63.0, 158.0, 657.5, 555.5), (744.0, 231.5, 2094.0, 545.0)
BLUE, WHITE = "#35D2FF", "#FFFFFF"


def shapes(size, pieces):
    """A clear picture with the logo's parts on it: (parts, box, color, left, top, width) each."""
    w, h = size
    body = ""
    for parts, (x0, y0, x1, _), color, left, top, width in pieces:
        k = width / (x1 - x0)
        body += f'<g transform="translate({left} {top}) scale({k}) translate({-x0} {-y0})" fill="{color}">'
        body += "".join(re.sub(r'class="\w+"', "", p) for p in parts) + "</g>"
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{body}</svg>'
    png = subprocess.run(["rsvg-convert", "-"], input=svg.encode(), stdout=subprocess.PIPE, check=True).stdout
    return np.asarray(Image.open(io.BytesIO(png)).convert("RGBA"), np.float32)


def gradient(w, h, angle, stops):
    """CSS's linear-gradient(angle, stops), not rounded yet."""
    a = math.radians(angle)
    dx, dy = math.sin(a), -math.cos(a)
    length = abs(w * dx) + abs(h * dy)
    x, y = np.arange(w, dtype=np.float32) + 0.5 - w / 2, np.arange(h, dtype=np.float32) + 0.5 - h / 2
    t = (x[None, :] * dx + y[:, None] * dy) / length + 0.5
    at = [s for s, _ in stops]
    rgb = [[int(c[i:i + 2], 16) for i in (1, 3, 5)] for _, c in stops]
    return np.stack([np.interp(t, at, [c[i] for c in rgb]) for i in range(3)], -1).astype(np.float32)


def over(back, top, opacity=1.0):
    a = top[..., 3:] / 255.0 * opacity
    return back * (1 - a) + top[..., :3] * a


def rounded(picture):
    """To 8 bits with a 4x4 pattern in step with BC7's blocks: no bands on a TV."""
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) / 16 + 1 / 32
    h, w = picture.shape[:2]
    return np.clip(np.floor(picture + np.tile(bayer, (h // 4, w // 4))[..., None]), 0, 255).astype(np.uint8)


def dds_bc7(image, tool):
    """A DX10 DDS holding one BC7_UNORM 2D texture without mipmaps."""
    w, h = image.size
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000  # caps, height, width, pixelformat, mipmaps, linearsize
    linear = w // 4 * (h // 4) * 16
    header = struct.pack("<4sIIIIIII", b"DDS ", 124, flags, h, w, linear, 1, 1)
    header += b"\0" * 44  # reserved
    header += struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)  # pixel format: FOURCC DX10
    header += struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)  # caps: texture
    header += struct.pack("<IIIII", 98, 3, 0, 1, 1)  # BC7_UNORM, 2D, no flags, one, straight alpha
    assert len(header) == 148
    with tempfile.TemporaryDirectory() as tmp:
        src, out = os.path.join(tmp, "in.png"), os.path.join(tmp, "out.dds")
        image.convert("RGBA").save(src, compress_level=1)
        subprocess.run([tool, "-q", "-g", "-u6", src, out], check=True, stdout=subprocess.DEVNULL)
        blocks = open(out, "rb").read()[148:]
    assert len(blocks) == linear
    return header + blocks


def main():
    icon = gradient(512, 512, 160, [(0, "#565c65"), (0.46, "#30343b"), (1, "#15171b")])
    icon = over(icon, shapes((512, 512), [(DOLPHIN, DOLPHIN_BOX, BLUE, 92, 76, 328), (NAME, NAME_BOX, WHITE, 48, 340, 416)]))
    Image.fromarray(rounded(icon)).save(os.path.join(SYS, "icon0.png"), optimize=True)

    k = 1000 / (NAME_BOX[2] - DOLPHIN_BOX[0])  # the logo, 1000 across, nothing around it
    size = (1000, math.ceil((DOLPHIN_BOX[3] - DOLPHIN_BOX[1]) * k))
    logo = shapes(size, [(DOLPHIN, DOLPHIN_BOX, BLUE, 0, 0, (DOLPHIN_BOX[2] - DOLPHIN_BOX[0]) * k),
                         (NAME, NAME_BOX, WHITE, (NAME_BOX[0] - DOLPHIN_BOX[0]) * k, (NAME_BOX[1] - DOLPHIN_BOX[1]) * k,
                          (NAME_BOX[2] - NAME_BOX[0]) * k)])
    Image.fromarray(logo.astype(np.uint8)).save(os.path.join(ROOT, "assets", "brand", "home-logo.png"), optimize=True)

    w, h, u = 3840, 2160, 3840 / 1104  # (the mock-up was 1104 wide)
    back = gradient(w, h, 120, [(0, "#4d535c"), (0.48, "#2b2f36"), (1, "#14161a")])
    back = over(back, shapes((w, h), [(DOLPHIN, DOLPHIN_BOX, WHITE, 340 * u, 104 * u, 740 * u)]), 0.09)
    data = dds_bc7(Image.fromarray(rounded(back)), os.environ.get("BC7ENC", "bc7enc"))
    for name in ("pic0.dds", "pic1.dds"):
        with open(os.path.join(SYS, name), "wb") as f:
            f.write(data)
    print("wrote sce_sys/icon0.png, pic0.dds, pic1.dds and assets/brand/home-logo.png")


if __name__ == "__main__":
    main()
