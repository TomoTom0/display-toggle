"""
Generate placeholder PNG icons for MSIX packaging.
Requires: pip install Pillow
Usage: python generate-placeholder-icons.py
"""
from PIL import Image, ImageDraw
import os

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ASSETS_DIR = os.path.join(SCRIPT_DIR, "assets")
os.makedirs(ASSETS_DIR, exist_ok=True)

# Icon specifications: (filename, size)
ICONS = [
    ("Square44x44Logo.png", 44),
    ("Square44x44Logo.targetsize-48.png", 48),
    ("Square44x44Logo.targetsize-48_altform-unplated.png", 48),
    ("Square150x150Logo.png", 150),
    ("Square150x150Logo.targetsize-256.png", 256),
    ("StoreLogo.png", 50),
    ("Wide310x150Logo.png", (310, 150)),
    ("SplashScreen.png", (620, 300)),
]

BG_COLOR = (30, 30, 46)       # Dark background
FG_COLOR = (137, 180, 250)    # Blue accent
TEXT_COLOR = (205, 214, 244)  # Light text


def make_icon(size, label=""):
    if isinstance(size, int):
        w = h = size
    else:
        w, h = size

    img = Image.new("RGBA", (w, h), BG_COLOR)
    draw = ImageDraw.Draw(img)

    # Draw a simple monitor icon shape
    margin = max(4, min(w, h) // 6)
    cx, cy = w // 2, h // 2
    box_w = w - margin * 2
    box_h = h - margin * 2

    # Monitor body
    draw.rectangle(
        [margin, margin, w - margin, h - margin],
        outline=FG_COLOR, width=max(1, min(w, h) // 30),
    )

    # Stand
    stand_w = max(2, box_w // 4)
    stand_top = h - margin
    draw.line(
        [(cx - stand_w, stand_top), (cx + stand_w, stand_top)],
        fill=FG_COLOR, width=max(1, min(w, h) // 30),
    )

    return img


def main():
    for filename, size in ICONS:
        img = make_icon(size)
        path = os.path.join(ASSETS_DIR, filename)
        img.save(path, "PNG")
        print(f"  Created: {filename}")

    print(f"\nIcons saved to: {ASSETS_DIR}")
    print("NOTE: These are placeholder icons. Replace with proper app artwork before Store submission.")


if __name__ == "__main__":
    main()
