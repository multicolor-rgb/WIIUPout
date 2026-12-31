#!/usr/bin/env python3
"""Build WIIUpout icon, WUHB boot splashes and the in-game title bitmap from img/."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets"
DOCS_ASSETS = ROOT / "docs" / "assets"
IMG = ROOT / "img"
TITLE_DIR = ROOT / "content" / "wipeout" / "wiiupout"

BOOT_SOURCE = IMG / "boot.jpeg"
ICON_SOURCE = IMG / "ikona.jpeg"

TITLE_WIDTH = 800
TITLE_HEIGHT = 450
# Height of the dark bottom band that keeps the in-game prompt readable.
TITLE_BAND_HEIGHT = 66

RESAMPLE = Image.Resampling.LANCZOS


def load_source(path):
    if not path.is_file():
        raise SystemExit(f"Missing source image: {path}")
    return Image.open(path).convert("RGB")


def make_icon():
    icon = ImageOps.fit(load_source(ICON_SOURCE), (128, 128), method=RESAMPLE)
    icon.save(ASSETS / "icon.png")
    if DOCS_ASSETS.is_dir():
        icon.save(DOCS_ASSETS / "icon.png")


def make_splash(boot, width, height, name):
    img = ImageOps.fit(boot, (width, height), method=RESAMPLE)
    img.save(ASSETS / name)


def make_title(boot):
    img = ImageOps.fit(boot, (TITLE_WIDTH, TITLE_HEIGHT), method=RESAMPLE).convert("RGBA")
    # The game draws its PRESS ENTER / NACIŚNIJ A prompt near the bottom, over
    # the area where the source art has the boot sequence text.
    draw = ImageDraw.Draw(img)
    draw.rectangle(
        (0, TITLE_HEIGHT - TITLE_BAND_HEIGHT, TITLE_WIDTH, TITLE_HEIGHT),
        fill=(1, 4, 14, 255),
    )
    TITLE_DIR.mkdir(parents=True, exist_ok=True)
    # Raw RGBA bytes: matches rgba_t in memory (R,G,B,A) on Wii U.
    (TITLE_DIR / "wiptitle.rgba").write_bytes(img.tobytes())


def main():
    ASSETS.mkdir(exist_ok=True)
    boot = load_source(BOOT_SOURCE)
    make_icon()
    make_splash(boot, 1280, 720, "tv_splash.png")
    make_splash(boot, 854, 480, "drc_splash.png")
    make_title(boot)
    print("Generated icon.png, tv_splash.png, drc_splash.png and title bitmap")


if __name__ == "__main__":
    main()
