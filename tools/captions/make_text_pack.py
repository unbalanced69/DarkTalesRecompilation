"""Draw English replacements for Dark Tales' Japanese text textures.

  python make_text_pack.py <dumps dir> <out replacements dir>

<dumps dir> is a texture dump from your own copy of the game (HD Texture Packs
mod, "Dump textures"): build-release/mods/texture-packs/SLPS-02316/dumps.
Each entry below names a dumped texture (DuckStation "texupload" identity);
the English replacement is drawn at SCALE x its size with the same filename,
so the runtime matches it. Pixels kept from the original (the Circle button
icon) are read from your dump, never shipped. Needs Pillow and Windows fonts.
"""
import os, sys
from PIL import Image, ImageDraw, ImageFont

SCALE = 4
FONTS = r"C:\Windows\Fonts"
SANS, SANS_B, SERIF_B = "arial.ttf", "arialbd.ttf", "georgiab.ttf"

# filename -> (text, style); '\n' splits lines
ENTRIES = {
    "texupload-P4-197B50FEE0B07990-92863451F690939E-64x240-0-192-144x24-P1-15.png": ("TIME OVER", "red"),
    "texupload-P4-2A5739521B3F6198-0F6919A20BF6E4CA-64x19-0-0-256x19-P0-15.png": ("\u00a91999 Sammy/ZERO/Vertex Inc.", "copyright"),
    "texupload-P4-356FADDFCD4D3C3B-5B8E49CC306DD894-13x16-0-0-52x16-P0-15.png": ("- EXTRA -", "paper"),
    "texupload-P4-41F9D44A78307303-378BC57AC3DA3ED7-8x16-0-0-32x16-P0-15.png": ("Yes", "menu"),
    "texupload-P4-DB050E7F39646353-59B6A229F198FB06-12x16-0-0-48x16-P0-7.png": ("No", "menu_dim"),
    "texupload-P4-538843080CEDB867-A3DBD84E352DD524-39x16-0-0-156x16-P0-15.png": ("Task Force Stumped?!", "paper"),
    "texupload-P4-643258A5EABC6F46-A3DBD84E352DD524-51x16-0-0-204x16-P0-15.png": ("Another Bloody Christmas!", "paper"),
    "texupload-P4-B4E023FACCDBAEB5-A3DBD84E352DD524-45x16-0-0-180x16-P0-15.png": ("Is It the \"Eve Killer\"?", "paper"),
    "texupload-P4-D37D6731FB599FD3-5B8E49CC306DD894-60x16-0-0-240x16-P0-15.png": ("Headless Body Found! 13th Victim", "paper"),
    "texupload-P4-5B0705BABFA95627-8797596D339A6FC8-42x32-0-0-168x32-P0-15.png": ("There is no file on\nthe memory card.", "menu"),
    "texupload-P4-989C63D80954A1C1-8797596D339A6FC8-32x40-0-0-128x40-P0-15.png": ("Load the game.\nIs that OK?", "menu_big"),
    "texupload-P4-BB9832272B421FAB-8797596D339A6FC8-58x16-0-0-232x16-P0-15.png": ("Checking memory card...", "menu"),
    "texupload-P4-8C396CB0BD2C7046-B4500DCE9E50A417-52x16-0-0-208x16-P0-15.png": ("Press to continue.", "menu_icon16"),
}

STYLES = {   # font, fill, outline/shadow, background
    "red":        (SANS_B, (214, 0, 0, 255), (60, 0, 0, 255), None),
    "copyright":  (SANS_B, (200, 200, 200, 255), (16, 16, 16, 255), None),
    "paper":      (SERIF_B, (200, 200, 200, 255), None, (0, 0, 0, 255)),
    "menu":       (SANS_B, (255, 255, 255, 255), (24, 24, 24, 255), None),
    "menu_big":   (SANS_B, (255, 255, 255, 255), (24, 24, 24, 255), None),
    "menu_dim":   (SANS_B, (130, 130, 130, 255), (24, 24, 24, 255), None),
    "menu_icon16":(SANS_B, (255, 255, 255, 255), (24, 24, 24, 255), None),
}

def fit_font(path, lines, box_w, box_h, draw):
    size = box_h
    while size > 6:
        f = ImageFont.truetype(os.path.join(FONTS, path), size)
        w = max(draw.textlength(l, font=f) for l in lines)
        asc, desc = f.getmetrics()
        if w <= box_w and (asc + desc) * len(lines) <= box_h * 1.05:
            return f
        size -= 1
    return ImageFont.truetype(os.path.join(FONTS, path), 6)

def render(src, text, style):
    w, h = src.size
    W, H = w * SCALE, h * SCALE
    font_path, fill, edge, bg = STYLES[style]
    im = Image.new("RGBA", (W, H), bg or (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)
    x0 = 0
    if style == "menu_icon16":      # keep the original Circle button icon
        icon = src.crop((0, 0, 16, h)).resize((16 * SCALE, H), Image.NEAREST)
        im.alpha_composite(icon, (0, 0))
        x0 = 18 * SCALE
    lines = text.split("\n")
    pad = SCALE
    f = fit_font(font_path, lines, W - x0 - 2 * pad, H - 2 * pad, dr)
    asc, desc = f.getmetrics()
    lh = asc + desc
    y = (H - lh * len(lines)) // 2
    for l in lines:
        lw = dr.textlength(l, font=f)
        if x0:                       # after an icon: left-aligned beside it
            x = x0
        elif style in ("menu", "menu_big") and len(lines) > 1:
            x = pad                  # message boxes: left-aligned like the original
        else:
            x = (W - lw) / 2
        if edge:
            for dx in (-SCALE // 2, 0, SCALE // 2):
                for dy in (-SCALE // 2, 0, SCALE // 2):
                    if dx or dy:
                        dr.text((x + dx, y + dy), l, font=f, fill=edge)
        dr.text((x, y), l, font=f, fill=fill)
        y += lh
    return im

def main(dumps, out):
    os.makedirs(out, exist_ok=True)
    missing = 0
    for name, (text, style) in ENTRIES.items():
        p = os.path.join(dumps, name)
        if not os.path.exists(p):
            print("missing from dump:", name); missing += 1; continue
        render(Image.open(p).convert("RGBA"), text, style).save(os.path.join(out, name))
    print(len(ENTRIES) - missing, "replacements written to", out)

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
