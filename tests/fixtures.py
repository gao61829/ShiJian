"""Synthetic screenshot fixtures. Does not open or modify any user screenshot."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import os, math, random
base=Path("build/fixtures")
base.mkdir(parents=True,exist_ok=True)
fonts=Path(os.environ["WINDIR"])/"Fonts"
def face(n,bold=False):
    return ImageFont.truetype(str(fonts/("msyhbd.ttc" if bold else "msyh.ttc")),size=n)
def text(x,y,t,size,color="#192944",bold=False):
    d.text((x,y),t,font=face(size,bold),fill=color)
def box(x,y,w,h,rad,fill,edge=None):
    d.rounded_rectangle((x,y,x+w,y+h),rad,fill,edge,2)
im=Image.new("RGB",(1200,740),"#ffffff")
d=ImageDraw.Draw(im)
box(57,45,44,44,10,"#3266cf")
for i,v in enumerate((11,17,24)):
    box(66+10*i,80-v,6,v,3,"white")
text(119,46,"阅读统计",30,bold=True)
text(970,48,"12 月 · 示例数据",23,"#63768d")
d.line((58,125,1143,125),"#e6ebf1",2)
text(63,167,"本周阅读时长",29,"#536985")
text(60,215,"12 小时 35 分钟",58,bold=True)
box(869,194,262,71,14,"#eff4fa")
box(875,200,120,59,10,"#ffffff")
text(912,209,"本周",24,"#195fd6",True)
text(1036,209,"本月",24,"#63768d")
for i in range(4):
    y=604-i*83
    d.line((142,y,1133,y),"#e7ebf2",2)
    text(70,y-17,str(i)+" h",22,"#63768d")
for i,n in enumerate((85,125,77,142,102,165,59)):
    x=181+i*142
    box(x,604-n*1.38,75,n*1.38,10,"#3270df" if i==5 else "#b8d2fb")
    d.rectangle((x,590,x+75,604),"#3270df" if i==5 else "#b8d2fb")
    text(x+13,636,"周"+"一二三四五六日"[i],23,"#63768d")
im.save(base/"chart.png")
im=Image.new("RGB",(1060,666),"#1e2532")
d=ImageDraw.Draw(im)
for i,c in enumerate(("#F67D72","#EFAA43","#6ED095")): d.ellipse((38+33*i,29,56+33*i,47),c)
text(399,13,"example.py",30,"#abb5ce")
code=['from pathlib import Path','','def recent_images(folder):','    files = Path(folder).glob("*.png")','    return sorted(files,','        key=lambda p: p.stat().st_mtime,','        reverse=True)[:20]','','print(recent_images("screenshots"))']
for i,l in enumerate(code):
    d.text((45,102+i*55),str(i+1),fill="#718198",font=ImageFont.truetype(str(fonts/"consola.ttf"),31))
    d.text((112,102+i*55),l,fill=["#bda4fb","#eef1f9","#83d7cf","#f3cb8c"][i%4],font=ImageFont.truetype(str(fonts/"consola.ttf"),35))
im.save(base/"code.png")
im=Image.new("RGB",(1180,759),"#f9f9f3")
d=ImageDraw.Draw(im)
random.seed(1)
for i in range(32):
    x,y=random.randrange(-90,1150),random.randrange(-100,690)
    box(x,y,random.randint(85,220),random.randint(100,200),20,"#e4efe2")
for i in range(-1,12):
    d.line((i*127-127,0,127*i+100,800),"#fff",19)
    d.line((0,i*105,1190,i*105-350),"#fff",20)
d.line([(-80,360),(199,251),(340,380),(810,399),(985,255),(1240,200)],"#a2d4ec",65,joint="curve")
route=[(168,534),(235,521),(279,647),(698,523),(653,388),(894,302),(851,164),(1007,112)]
d.line(route,"#ffffff",28,joint="curve");d.line(route,"#178564",16,joint="curve")
for x,y in (route[0],route[-1]):
    d.ellipse((x-22,y-22,x+22,y+22),"#188667","#fff",6)
box(48,52,383,95,18,"white","#dde2e0")
text(74,74,"滨河步道   4.2 公里",35,bold=True)
text(180,442,"图书馆",32,"#627468")
text(822,455,"文化公园",32,"#627468")
im.save(base/"map.png")
im=Image.new("RGB",(1920,1080),"#fbfcfc")
d=ImageDraw.Draw(im)
for row in range(24):
    for col in range(8):
        x,y=35+232*col,28+row*42
        d.rectangle((x,y,x+232,y+42),fill="#e4eceb" if row==0 else "#ffffff",outline="#d8e3e2")
        text(x+16,y+5,("项目 "+str(col+1)) if row==0 else str(12173*row+col*28),22,"#405253")
im.save(base/"table.png")
im.resize((3840,2160),Image.Resampling.BICUBIC).save(base/"wide.png")
