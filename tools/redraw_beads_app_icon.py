#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Regenerate the Digital Beads app icon from its 3x3 grayscale specification."""

from pathlib import Path

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]
SIZE = 1254
SUPERSAMPLE = 4
CENTERS_X = (366.5, 626.5, 886.5)
CENTERS_Y = (379.0, 642.0, 905.5)
OUTER_RADIUS = 142.5
OUTER_STROKE = 28.0  # narrowed from approximately 31 source pixels
CENTER_RING_RADIUS = 43.0
CENTER_HOLE_RADIUS = 22.0

# Row-major beads 1..9. Darkness 0 means unfilled white; 4 and 8 are
# black-coverage levels out of 16, quantized later by the 4bpp icon packer.
DARKNESS = (0, 4, 0, 4, 0, 4, 8, 4, 0)


def main():
    hi = SIZE * SUPERSAMPLE
    canvas = Image.new("L", (hi, hi), 255)
    draw = ImageDraw.Draw(canvas)

    def circle(cx, cy, radius, color):
        r = radius * SUPERSAMPLE
        x, y = cx * SUPERSAMPLE, cy * SUPERSAMPLE
        draw.ellipse((round(x - r), round(y - r), round(x + r), round(y + r)), fill=color)

    for index, darkness in enumerate(DARKNESS):
        row, col = divmod(index, 3)
        cx, cy = CENTERS_X[col], CENTERS_Y[row]
        gray = round(255 * (16 - darkness) / 16)
        circle(cx, cy, OUTER_RADIUS, 0)
        circle(cx, cy, OUTER_RADIUS - OUTER_STROKE, gray)
        circle(cx, cy, CENTER_RING_RADIUS, 0)
        circle(cx, cy, CENTER_HOLE_RADIUS, 255)

    icon = canvas.resize((SIZE, SIZE), Image.Resampling.LANCZOS).convert("RGB")
    output = ROOT / "tools/icons/if/beads-app-final.png"
    icon.save(output, optimize=True)
    print(output)


if __name__ == "__main__":
    main()
