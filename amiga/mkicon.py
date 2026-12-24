#!/usr/bin/env python3
"""mkicon.py salida.info vista.png - draws the program icon (an original lynx head)."""
import struct,sys
from PIL import Image,ImageDraw
W=H=48; S=12
def draw(sel):
    im=Image.new('RGBA',(W*S,H*S),(0,0,0,0)); d=ImageDraw.Draw(im)
    P=lambda *a:[(x*S,y*S) for x,y in a]
    fur=(222,150,70) if not sel else (250,185,95); dark=(120,66,28); light=(250,226,186); ink=(38,22,16); eye=(120,214,80) if not sel else (200,255,90)
    M=lambda p:[(48-x,y) for x,y in p]
    for f in (lambda p:p,M):
        d.polygon(P(*f([(9,1),(6,20),(20,13)])),fill=ink)            # ear with tuft
        d.polygon(P(*f([(9.6,6),(8,18.5),(18,13.2)])),fill=fur)
        d.polygon(P(*f([(10.6,10),(10,17),(15.5,14)])),fill=dark)
        d.polygon(P(*f([(5,22),(1,37),(8,34),(9,43),(16,37),(20,30)])),fill=ink)   # ruff
        d.polygon(P(*f([(6.5,23),(3.4,34.6),(9,32),(10.4,40),(16,35),(20,28)])),fill=light)
    d.ellipse([6*S,11*S,42*S,42*S],fill=ink); d.ellipse([7.2*S,12.2*S,40.8*S,40.8*S],fill=fur)
    d.ellipse([15*S,27*S,33*S,42*S],fill=light)
    for f in (lambda p:p,M):
        d.polygon(P(*f([(18,13),(19.6,13),(21,20),(20,20)])),fill=dark)
        d.polygon(P(*f([(12,15),(13.6,14.4),(16,19.5),(14.8,20)])),fill=dark)
        d.polygon(P(*f([(10,25),(14,20.8),(20.6,24.6),(20,28),(14,28.4)])),fill=ink)
        d.polygon(P(*f([(11.6,25),(14.2,22.2),(19.2,25),(18.6,27),(14.2,27.2)])),fill=eye)
        d.polygon(P(*f([(15.2,22.4),(16.6,23),(16.4,27.2),(15.4,27)])),fill=ink)
        for y in (33.4,35.6,37.6): d.line(P(*f([(8,y-1.2),(17.5,y)])),fill=ink,width=S//3)
    d.polygon(P((21,29.6),(27,29.6),(24,33.2)),fill=(150,60,60)); d.line(P((24,33),(24,36)),fill=ink,width=S//2)
    d.arc([19.5*S,32*S,24*S,37.4*S],20,150,fill=ink,width=S//2); d.arc([24*S,32*S,28.5*S,37.4*S],30,160,fill=ink,width=S//2)
    return im.resize((W,H),Image.LANCZOS)
def pal(imgs):
    m=Image.new('RGB',(W*2,H))
    for i,a in enumerate(imgs): b=Image.new('RGB',(W,H),(170,170,170)); b.paste(a,(0,0),a.split()[3]); m.paste(b,(i*W,0))
    q=m.quantize(31,dither=0); p=q.getpalette()[:93]; p+=[0]*(93-len(p)); out=[]
    for i,a in enumerate(imgs):
        al=a.split()[3]; out.append(bytes(0 if al.getpixel((x,y))<110 else q.getpixel((i*W+x,y))+1 for y in range(H) for x in range(W)))
    return bytes([170,170,170]+p),out
def planar(a):
    pl=[bytearray(),bytearray()]
    for y in range(H):
        bits=[0,0]
        for x in range(W):
            r,g,b,al=a.getpixel((x,y)); l=(r*3+g*6+b)//10; c=0 if al<110 else 1 if l<75 else 2 if l>205 else 3 if l<150 else (2 if (x+y)&1 else 3)
            for k in (0,1): bits[k]=bits[k]<<1|(c>>k&1)
        for k in (0,1): pl[k]+=bits[k].to_bytes(W//8,'big')
    return bytes(pl[0]+pl[1])
a=[draw(0),draw(1)]
o=struct.pack('>HH',0xe310,1)+struct.pack('>IhhhhHHHIIIiIHI',0,0,0,W,H+1,6,3,1,1,1,0,0,0,0,1)
o+=struct.pack('>BBIIiiIII',3,0,0,0,-0x80000000,-0x80000000,0,0,65536)
assert len(o)==78
for i in a: o+=struct.pack('>hhhhhIBBI',0,0,W,H,2,1,3,0,0)+planar(i)
p,ix=pal(a)
def ch(n,b): return n+struct.pack('>I',len(b))+b+(b'\0' if len(b)&1 else b'')
body=ch(b'FACE',struct.pack('>BBBBH',W-1,H-1,0,0,len(p)-1))
for k,i in enumerate(ix):
    q=p if k==0 else b''
    body+=ch(b'IMAG',struct.pack('>BBBBBBHH',0,31,3 if k==0 else 1,0,0,8,len(i)-1,(len(p)-1) if k==0 else 0)+i+q)
o+=b'FORM'+struct.pack('>I',len(body)+4)+b'ICON'+body
open(sys.argv[1],'wb').write(o)
v=Image.new('RGB',(W*2*5,H*5),(170,170,170))
for k,i in enumerate(a): b=i.resize((W*5,H*5),0); v.paste(b,(k*W*5,0),b.split()[3])
v.save(sys.argv[2])
