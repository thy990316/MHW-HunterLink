from pathlib import Path
import math
from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
image = Image.new("RGB", (1280, 480), (18, 23, 31))
d = ImageDraw.Draw(image)
font = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 25)
small = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 15)
d.text((38, 38), "Monster Hunter: World  /  屏幕准星样式预览", fill=(196, 208, 222), font=small)
labels = ["极简圆点", "空心十字", "圆环准星", "四角框", "猎人刻度"]
palette = [(70, 240, 192), (85, 205, 255), (125, 245, 255), (255, 110, 105), (238, 176, 76)]
centers, cy = [140, 390, 640, 890, 1140], 210
for i, (x, col) in enumerate(zip(centers, palette)):
    if i == 0:
        d.ellipse((x-8, cy-8, x+8, cy+8), fill=col, outline=(15, 20, 26), width=3)
    elif i == 1:
        for p in [(x-37,cy,x-9,cy),(x+9,cy,x+37,cy),(x,cy-37,x,cy-9),(x,cy+9,x,cy+37)]:
            d.line(p, fill=(3, 8, 14), width=8); d.line(p, fill=col, width=4)
    elif i == 2:
        d.ellipse((x-35,cy-35,x+35,cy+35), outline=(2,8,12), width=8)
        d.ellipse((x-35,cy-35,x+35,cy+35), outline=col, width=4)
        d.ellipse((x-4,cy-4,x+4,cy+4), fill=(244,247,255))
    elif i == 3:
        for sx in (-1,1):
            for sy in (-1,1):
                a,b=x+sx*33,cy+sy*33
                for p in [(a,b,a-sx*17,b),(a,b,a,b-sy*17)]:
                    d.line(p, fill=(3,8,14), width=8); d.line(p, fill=col, width=4)
    else:
        for j in range(8):
            angle=j*math.pi/4; x1,y1=x+math.cos(angle)*15,cy+math.sin(angle)*15
            x2,y2=x+math.cos(angle)*44,cy+math.sin(angle)*44
            d.line((x1,y1,x2,y2), fill=(5,9,14), width=8)
            d.line((x1,y1,x2,y2), fill=col, width=4)
        d.ellipse((x-5,cy-5,x+5,cy+5), fill=col)
    box = d.textbbox((0,0), labels[i], font=font)
    d.text((x-(box[2]-box[0])/2, 312), labels[i], fill=(226,233,243), font=font)
    d.text((x-38, 354), "TRANSPARENT PNG", fill=(114,132,153), font=small)
out = root / "assets" / "crosshair-preview.png"
out.parent.mkdir(exist_ok=True)
image.save(out)
print(out)
