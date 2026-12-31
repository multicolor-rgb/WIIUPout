#!/usr/bin/env python3
"""Generate WIIUpout icon, WUHB boot splashes and the in-game title bitmap."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets"
TITLE_DIR = ROOT / "content" / "wipeout" / "wiiupout"
ASSETS.mkdir(exist_ok=True)
TITLE_DIR.mkdir(parents=True, exist_ok=True)

FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
FONT_ITALIC = "/usr/share/fonts/truetype/noto/NotoSans-BoldItalic.ttf"
FONT_MONO = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"

WHITE = (238, 248, 255, 255)
ORANGE = (255, 122, 40, 255)
CYAN = (62, 197, 255, 255)
NAVY = (4, 9, 25, 255)


def load_font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except OSError:
        return ImageFont.load_default()


def gradient_background(width, height):
    img = Image.new("RGB", (width, height))
    px = img.load()
    for y in range(height):
        ty = y / max(1, height - 1)
        for x in range(width):
            tx = x / max(1, width - 1)
            # Deep navy with a cold upper-left and warm lower-right glow.
            r = int(3 + 10 * tx + 5 * (1.0 - ty))
            g = int(8 + 24 * tx + 12 * (1.0 - ty))
            b = int(26 + 58 * tx + 28 * (1.0 - ty))
            # Horizon glow.
            horizon = max(0.0, 1.0 - abs(ty - 0.64) * 5.0)
            r += int(42 * horizon * (0.25 + 0.75 * tx))
            g += int(20 * horizon)
            b += int(48 * horizon)
            px[x, y] = (min(r, 255), min(g, 255), min(b, 255))
    return img


def add_speed_lines(img, count=32):
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(layer, "RGBA")
    w, h = img.size
    for i in range(count):
        y = int((i * 53 + 17) % (h * 0.62))
        x0 = int((i * 197) % max(1, w // 2))
        length = int(w * (0.10 + (i % 5) * 0.055))
        alpha = 18 + (i % 4) * 16
        color = (62, 197, 255, alpha) if i % 3 else (255, 122, 40, alpha)
        draw.line((x0, y, x0 + length, y), fill=color, width=max(2, h // 260))
    layer = layer.filter(ImageFilter.GaussianBlur(max(1, h // 450)))
    img.paste(layer, (0, 0), layer)

    draw = ImageDraw.Draw(img, "RGBA")
    draw.rectangle((0, int(h * 0.64), w, max(int(h * 0.64) + 2, h // 300)), fill=(80, 220, 255, 120))


def add_grid(img):
    draw = ImageDraw.Draw(img, "RGBA")
    w, h = img.size
    horizon = int(h * 0.64)
    # Perspective grid below the horizon.
    for i in range(1, 12):
        y = horizon + int((h - horizon) * (i / 11.0) ** 1.8)
        draw.line((0, y, w, y), fill=(72, 186, 255, 26 + i * 3), width=max(1, h // 600))
    for i in range(-10, 11):
        x_far = w // 2 + i * int(w * 0.035)
        x_near = w // 2 + i * int(w * 0.19)
        draw.line((x_far, horizon, x_near, h), fill=(72, 186, 255, 34), width=max(1, h // 700))


def draw_ship(draw, cx, cy, scale, glow_layer=None):
    """Stylised anti-gravity craft, nose pointing up."""
    if draw is None and glow_layer is not None:
        draw = ImageDraw.Draw(glow_layer, "RGBA")

    def p(x, y):
        return (cx + x * scale, cy + y * scale)

    body = [
        p(0, -1.00), p(0.20, -0.18), p(0.47, 0.22), p(0.95, 0.60),
        p(0.80, 0.78), p(0.28, 0.55), p(0.16, 0.90), p(0.0, 0.78),
        p(-0.16, 0.90), p(-0.28, 0.55), p(-0.80, 0.78), p(-0.95, 0.60),
        p(-0.47, 0.22), p(-0.20, -0.18),
    ]
    outer = [
        p(0, -1.13), p(0.24, -0.22), p(0.54, 0.18), p(1.08, 0.62),
        p(0.86, 0.92), p(0.32, 0.66), p(0.20, 1.03), p(0.0, 0.88),
        p(-0.20, 1.03), p(-0.32, 0.66), p(-0.86, 0.92), p(-1.08, 0.62),
        p(-0.54, 0.18), p(-0.24, -0.22),
    ]
    if glow_layer is not None:
        ImageDraw.Draw(glow_layer, "RGBA").polygon(outer, fill=(255, 110, 30, 170))
    draw.polygon(outer, fill=(255, 255, 255, 255))
    draw.polygon(body, fill=(9, 20, 45, 255))
    # Cockpit.
    draw.polygon([p(0, -0.72), p(0.12, -0.12), p(0, 0.10), p(-0.12, -0.12)], fill=CYAN)
    # Centre spine and wing accents.
    draw.polygon([p(0, -0.42), p(0.08, 0.22), p(0, 0.56), p(-0.08, 0.22)], fill=ORANGE)
    draw.line([p(-0.42, 0.24), p(-0.82, 0.58)], fill=ORANGE, width=max(2, int(scale * 0.06)))
    draw.line([p(0.42, 0.24), p(0.82, 0.58)], fill=ORANGE, width=max(2, int(scale * 0.06)))
    # Engine glow.
    draw.ellipse([p(-0.17, 0.58), p(0.17, 0.86)], fill=(98, 205, 255, 255))


def draw_wordmark(draw, cx, y, size, font_path=FONT_ITALIC):
    """WIIU (white) + pout (orange), centred around cx."""
    font = load_font(font_path, size)
    first, second = "WIIU", "pout"
    w1 = draw.textlength(first, font=font)
    w2 = draw.textlength(second, font=font)
    x = cx - (w1 + w2) / 2
    shadow = max(2, size // 18)
    draw.text((x + shadow, y + shadow), first, font=font, fill=(0, 0, 0, 190))
    draw.text((x + w1 + shadow, y + shadow), second, font=font, fill=(0, 0, 0, 190))
    draw.text((x, y), first, font=font, fill=WHITE)
    draw.text((x + w1, y), second, font=font, fill=ORANGE)
    return x, x + w1 + w2


def draw_centered(draw, text, font, y, fill, shadow=True):
    w = draw.textlength(text, font=font)
    x = (draw.im.size[0] - w) / 2
    if shadow:
        offset = max(2, int(font.size / 16))
        draw.text((x + offset, y + offset), text, font=font, fill=(0, 0, 0, 200))
    draw.text((x, y), text, font=font, fill=fill)


def finish_art(img):
    draw = ImageDraw.Draw(img, "RGBA")
    w, h = img.size
    # Vignette.
    vignette = Image.new("L", (w, h), 0)
    vd = ImageDraw.Draw(vignette)
    vd.ellipse((-w * 0.25, -h * 0.35, w * 1.25, h * 1.35), fill=255)
    vignette = vignette.filter(ImageFilter.GaussianBlur(max(8, h // 18)))
    dark = Image.new("RGBA", (w, h), (0, 0, 0, 150))
    img.paste(dark, (0, 0), Image.eval(vignette, lambda v: 255 - v))
    return draw


def make_icon():
    size = 128
    img = gradient_background(size, size)
    add_speed_lines(img, count=10)
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    glow_draw = ImageDraw.Draw(glow, "RGBA")
    draw_ship(glow_draw, 64, 52, 30, glow)
    glow = glow.filter(ImageFilter.GaussianBlur(7))
    img.paste(glow, (0, 0), glow)

    draw = ImageDraw.Draw(img, "RGBA")
    draw_ship(draw, 64, 52, 30)
    draw.rectangle((0, 97, 127, 127), fill=(2, 7, 20, 220))
    font = load_font(FONT_BOLD, 15)
    draw_centered(draw, "WIIUpout", font, 103, WHITE, shadow=False)
    # Thin accent strip.
    draw.rectangle((0, 95, 127, 97), fill=ORANGE)
    img.save(ASSETS / "icon.png")


def make_splash(width, height, name):
    img = gradient_background(width, height)
    add_speed_lines(img)
    add_grid(img)

    cx = int(width * 0.5)

    title_size = int(height * 0.205)
    title_y = int(height * 0.10)
    # Dark band improves contrast behind the logo.
    band = Image.new("RGBA", img.size, (0, 0, 0, 0))
    bd = ImageDraw.Draw(band, "RGBA")
    bd.rectangle((0, title_y - int(height * 0.04), width, title_y + int(title_size * 1.2)), fill=(2, 6, 18, 135))
    img.paste(band, (0, 0), band)

    # Ship below the wordmark, with a soft orange glow.
    ship_cy = int(height * 0.62)
    ship_scale = height * 0.145
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    draw_ship(None, cx, ship_cy, ship_scale, glow)
    glow = glow.filter(ImageFilter.GaussianBlur(max(6, height // 60)))
    img.paste(glow, (0, 0), glow)
    draw = ImageDraw.Draw(img, "RGBA")
    draw_ship(draw, cx, ship_cy, ship_scale)

    draw = ImageDraw.Draw(img, "RGBA")
    draw_wordmark(draw, cx, title_y, title_size)

    sub_font = load_font(FONT_BOLD, int(height * 0.052))
    small_font = load_font(FONT_MONO, int(height * 0.034))
    draw_centered(draw, "PORT BY GRAMODRANA", sub_font, int(height * 0.355), ORANGE)
    # Accent rule above the ship.
    rule_w = int(width * 0.22)
    rule_y = int(height * 0.432)
    draw.rectangle((cx - rule_w // 2, rule_y, cx + rule_w // 2, rule_y + max(2, height // 220)), fill=CYAN)
    draw_centered(draw, "ANTI-GRAVITY RACING  //  NINTENDO WII U", small_font, int(height * 0.865), (176, 221, 246, 255))
    img.save(ASSETS / name)


def make_title():
    # 800x450 is the maximum internal render resolution and 16:9. The game
    # draws "PRESS ENTER" near the bottom, so keep that area quiet.
    width, height = 800, 450
    img = gradient_background(width, height)
    add_speed_lines(img)
    add_grid(img)

    cx = width // 2
    # Ship sits below the text block, so it never crosses the lettering,
    # and above the bottom band reserved for the in-game prompt.
    ship_cy = 302
    ship_scale = 46
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    draw_ship(None, cx, ship_cy, ship_scale, glow)
    glow = glow.filter(ImageFilter.GaussianBlur(13))
    img.paste(glow, (0, 0), glow)
    draw = ImageDraw.Draw(img, "RGBA")
    draw_ship(draw, cx, ship_cy, ship_scale)

    # Dark backing behind the title block.
    band = Image.new("RGBA", img.size, (0, 0, 0, 0))
    bd = ImageDraw.Draw(band, "RGBA")
    bd.rectangle((0, 28, width, 232), fill=(2, 6, 18, 130))
    img.paste(band, (0, 0), band)
    draw = ImageDraw.Draw(img, "RGBA")

    draw_wordmark(draw, cx, 44, 92)
    sub_font = load_font(FONT_BOLD, 27)
    small_font = load_font(FONT_BOLD, 20)
    draw_centered(draw, "port by gramodrana", sub_font, 166, ORANGE)
    rule_w = 190
    draw.rectangle((cx - rule_w // 2, 207, cx + rule_w // 2, 210), fill=CYAN)
    draw_centered(draw, "ANTI-GRAVITY RACING  //  WII U", small_font, 220, (176, 221, 246, 255))

    # Bottom black band keeps the game's PRESS ENTER prompt readable.
    draw.rectangle((0, height - 74, width, height), fill=(1, 4, 14, 190))
    # Raw RGBA bytes: matches rgba_t in memory (R,G,B,A) on Wii U.
    (TITLE_DIR / "wiptitle.rgba").write_bytes(img.convert("RGBA").tobytes())


if __name__ == "__main__":
    make_icon()
    make_splash(1280, 720, "tv_splash.png")
    make_splash(854, 480, "drc_splash.png")
    make_title()
    print("Generated icon.png, tv_splash.png, drc_splash.png and title bitmap")
