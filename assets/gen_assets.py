#!/usr/bin/env python3
"""Render the card's and the dot label's fonts (card.h, BMF1) from tinkerglass' Atkinson Hyperlegible.

    python assets/gen_assets.py <tinkerglass checkout>

writes assets/title.bmf, assets/body.bmf and assets/label.bmf. The fonts are tinkerglass' own UI fonts
(device/lib/ui/font, SIL Open Font License 1.1, assets/OFL.txt), so the card reads like the
console. Needs Pillow. SPDX-License-Identifier: AGPL-3.0-or-later
"""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FIRST, COUNT = 32, 95   # printable ASCII
FONTS = {               # name: (file, pixel size)
    "title": ("AtkinsonHyperlegible-Bold.ttf", 40),
    "body": ("AtkinsonHyperlegible-Regular.ttf", 32),
    # beside the green dot: 22 px gives capitals 14 px tall, just under the 15 px digits of
    # DJI's recording clock below it (measured in a Goggles 3 recording, fw 01.00.1600)
    "label": ("AtkinsonHyperlegible-Bold.ttf", 22),
}


def render(ttf: Path, size: int) -> bytes:
    font = ImageFont.truetype(str(ttf), size)
    ascent, descent = font.getmetrics()
    height = ascent + descent
    advances, cells = [], []
    for code in range(FIRST, FIRST + COUNT):
        ch = chr(code)
        adv = max(1, round(font.getlength(ch)))
        img = Image.new("L", (adv, height), 0)
        ImageDraw.Draw(img).text((0, ascent), ch, font=font, fill=255, anchor="ls")
        advances.append(adv)
        cells.append(img.tobytes())
    head = struct.pack("<IHHHH", 0x31464D42, height, ascent, FIRST, COUNT)
    return head + struct.pack(f"<{COUNT}H", *advances) + b"".join(cells)


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    font_dir = Path(sys.argv[1]) / "device" / "lib" / "ui" / "font"
    out = Path(__file__).resolve().parent
    for name, (file, size) in FONTS.items():
        data = render(font_dir / file, size)
        (out / f"{name}.bmf").write_bytes(data)
        print(f"{name}.bmf: {len(data)} bytes")


if __name__ == "__main__":
    main()
