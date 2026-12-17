"""从本机授权字库生成直绘资源。输出仅在忽略目录，固件不引用模拟数据。"""
import struct
from pathlib import Path
from PIL import ImageFont, Image, ImageDraw
from fontTools.ttLib import TTFont
from online_art import icon, arrow, marks, badge, typepic, digits
from prepare_text_assets import render_evangelion, render_internal
from prepare_text_buttons import render_text

root = Path(__file__).resolve().parents[1]
out = root / 'main/online_assets'
out.mkdir(exist_ok=True)
fontfile = root / 'assets/fonts/radio-source.otf'
font = ImageFont.truetype(str(fontfile), 16)
cmap = TTFont(fontfile).getBestCmap()
data = bytearray()
defines = []

def put(name, pic):
    defines.append(f'#define {name} {len(data)}, {pic.width}, {pic.height}')
    for r,g,b in struct.iter_unpack('BBB', pic.convert('RGB').tobytes()):
        data.extend(struct.pack('<H', ((r>>3)<<11)|((g>>2)<<5)|(b>>3)))

def orange(mask):
    return Image.composite(Image.new('RGB',mask.size,'#ff8800'),Image.new('RGB',mask.size,'#5b7337'),mask)

def main():
    put('EV_TITLE',orange(render_evangelion()))
    for i in range(4):
        m=render_internal(i)
        base=Image.new('RGB',m.size)
        base.paste(m,mask=m.getchannel('A'))
        put('EV_BAT'+str(i),base)
    for i,t in enumerate(['MUSIC PLAYER','RADIO','SETTINGS']):
        put('EV_ICON'+str(i),icon(i).resize((82,82),Image.Resampling.LANCZOS))
        put('EV_MARK'+str(i),marks(i))
        put('EV_NAME'+str(i),typepic(t,12))
    put('EV_LEFT',arrow(False))
    put('EV_RIGHT',arrow(True))
    for name,jp,en in [('HOME','機能選択','MAIN MENU'),('PLATFORM','音源選択','MUSIC SOURCE'),
                       ('NET','音楽再生','NETEASE MUSIC'),('QQ','音楽再生','QQ MUSIC'),
                       ('FM','放送受信','RADIO'),('VOL','音量調節','OUTPUT LEVEL')]:
        put('EV_'+name,badge(jp,en))
    for i,t in enumerate(['PREV','PLAY','NEXT','PAUSE']):
        for active in range(2):
            m=render_text(t,13)
            put('EV_BTN%d_%d'%(i,active),Image.composite(Image.new('RGB',m.size,'#ff8800'),
                Image.new('RGB',m.size,'#e9004d' if active else 'black'),m))
    for i in range(10):
        put('EV_NUM'+str(i),digits(str(i)+'0:00').crop((0,0,13,23)))
    # 固定 16×16、2 bit 灰阶。连续区间直接寻址，缺字保留可见替代符。
    ranges=[(32,0x024f),(0x2000,0x26ff),(0x3000,0x30ff),(0x3400,0x9fff),(0xac00,0xd7a3),(0xff00,0xffef)]
    indices=[]
    for lo,hi in ranges:
        indices.append('{%d,%d,%d}'%(lo,hi,len(data)))
        for cp in range(lo,hi+1):
            ch=chr(cp) if cp in cmap else '□'
            im=Image.new('L',(16,16))
            ImageDraw.Draw(im).text((0,14),ch,font=font,anchor='ls',fill=255)
            data.append(min(16,max(1,round(font.getlength(ch)))))
            p=im.tobytes()
            data.extend(bytes((p[i]&192)|((p[i+1]>>2)&48)|((p[i+2]>>4)&12)|(p[i+3]>>6) for i in range(0,256,4)))
    defines.append('#define EV_RANGES {'+','.join(indices)+'}')
    (out/'online.bin').write_bytes(data)
    (out/'online.h').write_text('#pragma once\n'+'\n'.join(defines)+'\n')
    print(len(data),'bytes generated in',out)
if __name__=='__main__':
    main()
