from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
from fontTools.ttLib import TTFont
from functools import lru_cache
import math
import prepare_text_assets as old
K='000000';O='ff8800';G='5b7337';M='e9004d'
def rgb(c):return tuple(bytes.fromhex(c))
ma,orng,grn,black=map(rgb,(M,O,G,K))
@lru_cache(None)
def badge(jp,eng):
    a=old.render_mode_line(jp,eng)
    return Image.composite(Image.new('RGB',a.size,orng),Image.new('RGB',a.size),a)
@lru_cache(None)
def typepic(t,sz):
    f=old.font(sz)
    bb=f.getbbox(t)
    m=Image.new('RGB',(bb[2]-bb[0],bb[3]-bb[1]))
    ImageDraw.Draw(m).text((-bb[0],-bb[1]),t,font=f,fill=orng)
    return m
@lru_cache(None)
def icon(k):
    # 三个功能图标共享斜切边、镂空和双色信号灯。
    z=4
    m=Image.new('RGB',(96*z,96*z));d=ImageDraw.Draw(m)
    def pts(coords):return [round(i*z) for i in coords]
    def box(c,col=orng):d.rectangle(pts(c),fill=col)
    def poly(c,col=orng):d.polygon(pts(c),fill=col)
    def oval(c,col=orng):d.ellipse(pts(c),fill=col)
    def arc(c,a,b,w,col=orng):d.arc(pts(c),a,b,fill=col,width=int(w*z))
    if k==0:
        arc((6,5,90,91),177,363,8)
        arc((16,15,80,81),193,347,2)
        poly([6,46,13,46,13,80,7,80,2,73,2,54])
        poly([90,46,83,46,83,80,89,80,94,73,94,54])
        for x in (16,70):
            poly([x,42,x+7,42,x+10,45,x+10,82,x+7,85,x,85])
            for y in (51,55,59): box((x,y,x+5,y+1),black)
        poly([39,39,65,33,65,66,61,66,61,46,43,50,43,72,39,72])
        oval((29,66,43,77));oval((51,60,65,71))
    elif k==1:
        poly([8,29,72,3,75,6,20,29]);box((10,24,23,31));box((69,24,84,31))
        poly([3,31,93,31,93,86,88,91,8,91,3,86])
        box((8,36,88,50),black)
        for i in range(20):
            x=11+4*i;box((x,38,x+1,41+4*(i%4==0)))
        box((42,36,45,50),ma)
        box((9,55,59,85),black)
        for i in range(6):
            y=58+i*4.5
            poly([11,y+2,13,y,57,y,55,y+2])
        oval((63,55,88,80),black);oval((67,59,84,76));poly([75,66,80,59,82,61,77,68],black)
        box((66,82,85,85),black)
    else:
        p=[]
        for i in range(10):
            for a,r in ((-18,35),(-12,35),(-8,45),(8,45),(12,35)):
                ang=math.radians(i*36+a-90)
                p.extend((48+math.cos(ang)*r,48+math.sin(ang)*r))
        poly(p);oval((20,20,76,76),black);oval((24,24,72,72));oval((33,33,63,63),black)
        for i in range(0,360,45):
            x=48+19.5*math.cos(math.radians(i));y=48+19.5*math.sin(math.radians(i));oval((x-1.5,y-1.5,x+1.5,y+1.5),black)
        poly([48,36,58,42,58,54,48,60,38,54,38,42],orng)
        oval((43,43,53,53),black)
    return m.resize((86,86),Image.Resampling.LANCZOS)
def arrow(rev):
    m=Image.new('RGB',(32,34));d=ImageDraw.Draw(m)
    for x in [0,14]:d.polygon([(x,17),(x+16,1),(x+16,32)],fill=ma)
    return m.transpose(Image.Transpose.FLIP_LEFT_RIGHT) if rev else m
def marks(k):
    m=Image.new('RGB',(46,6));d=ImageDraw.Draw(m)
    for j in range(3):
        x=j*16;d.polygon([(x,5),(x+4,0),(x+13,0),(x+9,5)],fill=ma if k==j else grn)
    return m
def digits(value):
    rects=((2,0,8,2),(9,2,11,10),(9,12,11,20),(2,20,8,22),(0,12,2,20),(0,2,2,10),(2,10,8,12))
    mask=(63,6,91,79,102,109,125,7,127,111)
    im=Image.new('RGB',(66,23));d=ImageDraw.Draw(im)
    for x,c in zip([0,15,30,38,53],value):
        if c==':':
            for y in (6,15):d.rectangle((x,y,x+2,y+2),fill=orng)
        else:
            for j,(x0,y0,x1,y1) in enumerate(rects):
                if mask[int(c)]&(1<<j):d.rectangle((x+x0,y0,x+x1,y1),fill=orng)
    return im
