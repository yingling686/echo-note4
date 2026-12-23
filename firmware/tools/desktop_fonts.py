"""Create the NOTE4 EFNT v2 subsets from Noto Sans CJK SC Regular."""
import sys
from pathlib import Path
from PIL import Image, ImageFont
import struct

main = Path(__file__).resolve().parents[1] / 'main'
assets = main / 'assets'
assets.mkdir(exist_ok=True)
font_path = sys.argv[1]
charset = Path(__file__).with_name("desktop_charset.txt")
fixed = set(map(chr, range(32,127)))
for p in main.glob('*.cc'):
    fixed.update(c for c in p.read_text(encoding='utf8') if c.isprintable())
qimen = {c for c in (main/'qimen_tables.h').read_text(encoding='utf8') if ord(c)>127}
pillars = set("甲乙丙丁戊己庚辛壬癸子丑寅卯辰巳午未申酉戌亥")
body = fixed.union(charset.read_text(encoding='utf8'))

def generate(size, chars):
    f = ImageFont.truetype(font_path,size,index=0)
    assert f.getname()==("Noto Sans CJK SC","Regular"), f.getname()
    baseline = -f.getbbox("国" if size < 36 else "0",anchor="ls")[1]
    records, pixels = bytearray(), bytearray()
    for ch in sorted(chars):
        mask,(x,y) = f.getmask2(ch,mode='L',anchor='ls')
        bbox = mask.getbbox()
        w=h=0
        if bbox:
            im = Image.frombytes('L',mask.size,bytes(mask)).crop(bbox)
            w,h=im.size
            x+=bbox[0]
            y+=bbox[1]
        # 24-bit bitmap offset, signed bearings, advance in 1/64 pixels.
        records.extend(struct.pack(">I",ord(ch))+len(pixels).to_bytes(3,'big')+
                       struct.pack(">HBBbb",round(f.getlength(ch)*64),w,h,x,y+baseline))
        if bbox:
            a=im.point([round(i/17) for i in range(256)]).tobytes()+b'\0'
            pixels.extend((hi<<4)|lo for hi,lo in zip(a[::2],a[1::2]))
    buf=struct.pack(">4sHHII",b'EFNT',2,size,len(chars),16)+records+pixels
    (assets/f'f{size}.bin').write_bytes(buf)
    print(size,len(chars),len(buf),flush=True)
    return len(buf)

if __name__ == '__main__':
    print(sum(generate(s,pillars if s==42 else fixed|qimen if s in (10,13) else body if s in (17,18,20) else fixed if s<36 else set("0123456789:- "))
              for s in [10,13,14,15,16,17,18,20,22,36,42,88]))
