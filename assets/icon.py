"""Build-time only. Recreate the original icon with Python + Pillow."""
from PIL import Image, ImageDraw
from pathlib import Path

s = 8
im = Image.new("RGBA", (128*s,128*s))
draw = ImageDraw.Draw(im)
def tile(coords, r, fill):
    draw.rounded_rectangle([x*s for x in coords], radius=r*s, fill=fill)
tile((1,1,127,127),29,"#007669")
tile((22,22,87,85),13,"#9febd1")
tile((32,32,76,75),5,"#007669")
tile((42,42,106,106),13,"#ffffff")
tile((53,53,95,95),5,"#007669")
tile((62,63,87,69),3,"#ffffff")
tile((62,78,79,84),3,"#ffffff")
im.save(Path(__file__).with_name("app.ico"), sizes=[(x,x) for x in (16,20,24,32,40,48,64,96,128,256)])
