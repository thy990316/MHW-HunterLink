"""Generate small, transparent RGBA sample crosshair PNGs."""
from pathlib import Path
from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parents[1] / "textures"
OUT.mkdir(parents=True, exist_ok=True)
S = 128

def save(name, paint):
    image = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    paint(ImageDraw.Draw(image))
    image.save(OUT / name, optimize=True)

def dot(d):
    d.ellipse((58, 58, 70, 70), fill=(65, 244, 200, 255), outline=(0, 0, 0, 210), width=3)

def hunter(d):
    c = (234, 172, 70, 255)
    edge = (27, 24, 18, 235)
    for a in range(8):
        import math
        ang = a * math.pi / 4
        x1, y1 = 64 + math.cos(ang) * 23, 64 + math.sin(ang) * 23
        x2, y2 = 64 + math.cos(ang) * 42, 64 + math.sin(ang) * 42
        d.line((x1, y1, x2, y2), fill=edge, width=8)
        d.line((x1, y1, x2, y2), fill=c, width=4)
    d.ellipse((59, 59, 69, 69), fill=c, outline=edge, width=3)

def diamond(d):
    d.line((64, 20, 108, 64, 64, 108, 20, 64, 64, 20), fill=(0, 0, 0, 225), width=8)
    d.line((64, 20, 108, 64, 64, 108, 20, 64, 64, 20), fill=(85, 195, 255, 255), width=4)
    d.ellipse((60, 60, 68, 68), fill=(255, 255, 255, 255))

def brackets(d):
    col, edge = (255, 110, 105, 255), (0, 0, 0, 220)
    paths = [(20,20,42,20,20,42), (108,20,86,20,108,42),
             (20,108,42,108,20,86), (108,108,86,108,108,86)]
    for x, y, x2, y2, x3, y3 in paths:
        d.line((x,y,x2,y2), fill=edge, width=9); d.line((x,y,x3,y3), fill=edge, width=9)
        d.line((x,y,x2,y2), fill=col, width=4); d.line((x,y,x3,y3), fill=col, width=4)

def circle(d):
    d.ellipse((25,25,103,103), outline=(0,0,0,225), width=8)
    d.ellipse((25,25,103,103), outline=(125,245,255,255), width=4)
    d.ellipse((59,59,69,69), fill=(255,255,255,255))

save("minimal_mint.png", dot)
save("hunter_amber.png", hunter)
save("diamond_ice.png", diamond)
save("brackets_red.png", brackets)
save("ring_ice.png", circle)
