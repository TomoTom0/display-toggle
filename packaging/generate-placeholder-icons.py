"""
Generate the PNG logo assets for MSIX packaging, in the app's own
icon design (the filled blue monitor of src/app.ico).
Requires: pip install Pillow
Usage: python generate-placeholder-icons.py

The taskbar button and Start tile of a packaged app come from these
assets, not from the window icon, so they must carry the real app
artwork: an earlier version drew a bare outline monitor on a dark
square, which is what users saw on the taskbar.
"""
from PIL import Image, ImageDraw
import os

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ASSETS_DIR = os.path.join(SCRIPT_DIR, "assets")
os.makedirs(ASSETS_DIR, exist_ok=True)

# Icon specifications: (filename, size, plated)
# Plated assets get the dark background; the altform-unplated one is
# the app artwork on transparency, as Windows expects for that slot.
ICONS = [
    ("Square44x44Logo.png", 44, True),
    ("Square44x44Logo.targetsize-48.png", 48, True),
    ("Square44x44Logo.targetsize-48_altform-unplated.png", 48, False),
    ("Square150x150Logo.png", 150, True),
    ("Square150x150Logo.targetsize-256.png", 256, True),
    ("StoreLogo.png", 50, True),
    ("Wide310x150Logo.png", (310, 150), True),
    ("SplashScreen.png", (620, 300), True),
]

BG_COLOR = (30, 30, 46)        # Dark background (plated assets)
FILL = (80, 120, 200, 255)     # Monitor screen - app.ico colours
EDGE = (50, 80, 160, 255)      # Monitor edge


def draw_monitor(img, box):
    """The app icon's monitor, drawn inside box=(x0, y0, x1, y1).

    Same geometry as src/app.ico: a filled screen with a darker
    edge, a neck and a base, in a 14x14 cell of a 16x16 grid.
    """
    x0, y0, x1, y1 = box
    u = (x1 - x0) / 14.0
    top = y0
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(
        [x0, top, x0 + 14 * u - 1, top + 10 * u - 1],
        radius=1.2 * u, fill=FILL, outline=EDGE,
        width=max(1, int(0.9 * u)))
    d.rectangle([x0 + 5 * u, top + 10 * u, x0 + 10 * u - 1, top + 12 * u - 1],
                fill=FILL)
    d.rounded_rectangle(
        [x0 + 3 * u, top + 12 * u, x0 + 12 * u - 1, top + 14 * u - 1],
        radius=0.8 * u, fill=FILL)


def make_icon(size, plated=True):
    if isinstance(size, int):
        w = h = size
    else:
        w, h = size

    # Supersample for smooth edges at the larger sizes.
    ss = 4 if max(w, h) <= 256 else 2
    img = Image.new("RGBA", (w * ss, h * ss),
                    BG_COLOR + (255,) if plated else (0, 0, 0, 0))
    # The monitor occupies the middle ~62% of the shorter side.
    side = min(w, h) * ss
    mside = side * 0.62
    gx = (w * ss - mside) / 2
    gy = (h * ss - mside) / 2
    draw_monitor(img, (gx, gy, gx + mside, gy + mside))
    return img.resize((w, h), Image.LANCZOS)


def main():
    for filename, size, plated in ICONS:
        img = make_icon(size, plated)
        path = os.path.join(ASSETS_DIR, filename)
        img.save(path, "PNG")
        print(f"  Created: {filename}")

    print(f"\nIcons saved to: {ASSETS_DIR}")


if __name__ == "__main__":
    main()
