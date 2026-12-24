import os,random,zipfile,shutil,subprocess,io,sys
from PIL import Image,ImageDraw,ImageFilter,PngImagePlugin
R='/home/claude/t/data'; shutil.rmtree(R,ignore_errors=True)
rnd=random.Random(5)
def w(p,b,mt=None):
    p=os.path.join(R,p); os.makedirs(os.path.dirname(p),exist_ok=True)
    open(p,'wb').write(b if isinstance(b,bytes) else b.encode('utf-8'))
    if mt: os.utime(p,(mt,mt))
W=['하늘','바람','검객','소녀는','천천히','걸었다','문득','달빛이','무너진','성벽','아래','그림자','속삭였다','돌아보니','아무도','없었다','칼끝에서','피가','흘렀다','오래된','약속','기억','하고','있었다','마침내','고요한','밤','강가에','서서','웃었다']
def sent(r): return ' '.join(r.choice(W) for _ in range(r.randint(5,12)))+'.'
def novel(seed,a,b,n=25):
    r=random.Random(seed); ch={}
    for c in range(1,400): ch[c]='제%d화 시작\n\n'%c+'\n'.join(sent(r) for _ in range(n))
    return '\n\n'.join(ch[c] for c in range(a,b+1))
N=novel(1,1,170)
T=1.7e9
# 글
w('novel/검객전 1-170.txt',N,T); w('novel/검객전 1-170 (1).txt',N,T+9)
w('novel/전혀 다른 이름.txt',novel(1,1,70).encode('cp949'),T)               # 포함, 다른 인코딩
w('novel/정리본.txt',N.replace('\n\n','\r\n\r\n\r\n').encode('utf-16'),T+99) # 서식만 다름
zw=''.join(c+('\u200b\u200d' if i%50==0 else '') for i,c in enumerate(N)); w('novel/받은것 A.txt',zw,T+5)
w('novel/검객전 1-60 수정.txt',novel(1,1,60).replace('검객','무사'),T)
w('novel/빠진회차.txt',novel(1,200,220)+'\n\n'+novel(1,225,240),T)
w('novel/다른소설 1-170.txt',novel(2,1,170),T)
w('novel/덧붙임.txt',novel(1,100,150)+'\n\n작가 후기: 읽어 주셔서 감사합니다. 다음 작품에서 만나요!',T)
w('novel/별들의노래 1-50.txt',novel(7,1,50),T); w('novel/별들의노래 1-80.txt',novel(8,1,80),T)  # 이름만 겹침(번역본이 다름)
zh='天地玄黄宇宙洪荒日月盈昃辰宿列张寒来暑往秋收冬藏闰余成岁律吕调阳云腾致雨露结为霜金生丽水玉出昆冈剑号巨阙珠称夜光'
r=random.Random(3); Z='\n'.join('第%d章\n'%i+'\n'.join(''.join(r.choice(zh) for _ in range(30))+'。' for _ in range(20)) for i in range(1,40))
w('novel/검객전 1-170 원문.txt',Z,T); w('novel/간체.txt',Z,T); 
trad=Z.replace('张','張').replace('来','來').replace('闰','閏').replace('岁','歲').replace('调','調').replace('阳','陽').replace('云','雲').replace('结','結').replace('为','為').replace('丽','麗').replace('冈','岡').replace('剑','劍').replace('号','號').replace('阙','闕').replace('称','稱').replace('余','餘').replace('黄','黃').replace('吕','呂').replace('致','致').replace('余','餘')
w('novel/번체.txt',trad.encode('big5','ignore'),T)
def epub(p,txt):
    b=io.BytesIO(); z=zipfile.ZipFile(b,'w',zipfile.ZIP_DEFLATED)
    z.writestr('mimetype','application/epub+zip'); z.writestr('META-INF/container.xml','<?xml version="1.0"?><container><rootfiles><rootfile full-path="c.opf"/></rootfiles></container>')
    z.writestr('c.opf','<package><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
    z.writestr('a.xhtml','<html><body>'+''.join('<p>%s</p>'%l for l in txt.split('\n') if l)+'</body></html>'); z.close(); w(p,b.getvalue(),T)
epub('novel/다른소설.epub',novel(2,1,170))
w('novel/짧은1.txt','안녕하세요 메모입니다.',T); w('novel/짧은2.txt','안녕하세요. 메모입니다!',T)
# 사진
def pic(seed,W=900,H=600):
    r=random.Random(seed); im=Image.new('RGB',(W,H),tuple(r.randrange(256) for _ in range(3))); d=ImageDraw.Draw(im)
    for _ in range(25):
        x,y=r.randrange(W),r.randrange(H); s=r.randrange(40,260); d.ellipse((x-s,y-s,x+s,y+s),fill=tuple(r.randrange(256) for _ in range(3)))
    return im.filter(ImageFilter.GaussianBlur(2))
def sv(p,im,fmt,**k):
    b=io.BytesIO(); im.save(b,fmt,**k); w(p,b.getvalue(),T)
im=pic(1); meta=PngImagePlugin.PngInfo(); meta.add_text('workflow','{"nodes":[1,2,3]}'*50); m2=PngImagePlugin.PngInfo(); m2.add_text('workflow','{"nodes":[9]}'*50)
sv('img/그림 생성정보.png',im,'PNG',pnginfo=meta); sv('img/그림 정보없음.png',im,'PNG'); sv('img/그림 다른정보.png',im,'PNG',pnginfo=m2)
sv('img/작은.jpg',im.resize((450,300)),'JPEG',quality=80); sv('img/재저장.jpg',im,'JPEG',quality=60)
sv('img/돌림.jpg',im.rotate(90,expand=True),'JPEG',quality=90); sv('img/뒤집음.jpg',im.transpose(Image.FLIP_LEFT_RIGHT),'JPEG',quality=90)
for i in range(2,30): sv('img/다른%d.jpg'%i,pic(i),'JPEG',quality=90)
sv('img/흰1.png',Image.new('RGB',(900,600),(255,255,255)),'PNG'); sv('img/흰2.png',Image.new('RGB',(900,600),(250,250,250)),'PNG')
v=im.copy(); ImageDraw.Draw(v).rectangle((400,250,480,330),fill=(0,0,0)); sv('img/일부수정.png',v,'PNG')
w('img/깨진.jpg',b'\xff\xd8\xff\xe0'+os.urandom(3000)); 
# 압축
F={('만화/%03d.jpg'%i):(lambda b:(pic(100+i,200,300).save(b,'JPEG'),b.getvalue())[1])(io.BytesIO()) for i in range(8)}
def zp(p,files,comp): 
    b=io.BytesIO(); z=zipfile.ZipFile(b,'w',comp)
    for n,d in files.items(): z.writestr(n,d)
    z.close(); w(p,b.getvalue(),T)
zp('arc/만화 1권.zip',F,zipfile.ZIP_DEFLATED); zp('arc/만화 1권 무압축.cbz',F,zipfile.ZIP_STORED)
zp('arc/만화 일부.zip',dict(list(F.items())[:5]),zipfile.ZIP_DEFLATED)
G=dict(list(F.items())[:7]); G['추가.txt']='광고입니다'.encode(); zp('arc/만화 광고.zip',G,zipfile.ZIP_DEFLATED)
os.makedirs('/home/claude/t/tmp',exist_ok=True); shutil.rmtree('/home/claude/t/tmp'); 
for n,d in F.items(): os.makedirs(os.path.dirname('/home/claude/t/tmp/'+n),exist_ok=True); open('/home/claude/t/tmp/'+n,'wb').write(d)
D=R+'/arc/'
q=dict(cwd='/home/claude/t/tmp',check=True,stdout=subprocess.DEVNULL)
subprocess.run(['7z','a',D+'만화 7z.7z','만화'],**q); subprocess.run(['7z','a','-mhe=on','-psecret',D+'암호.7z','만화'],**q)
subprocess.run(['rar','a','-idq',D+'만화 r5.rar','만화'],**q); subprocess.run(['rar','a','-idq','-ma4',D+'만화 r4.rar','만화'],**q) if 0 else None
subprocess.run(['rar','a','-idq','-hpx',D+'암호.rar','만화'],**q)
H={('소설모음/%d.txt'%i):novel(300+i,1,3).encode() for i in range(4)}; zp('arc/소설모음.zip',H,zipfile.ZIP_DEFLATED)
for n,d in H.items(): w('풀어둔곳/'+n,d,T)
# 폴더째
for i in range(4):
    for d in ('앨범','앨범 - 복사본'): w('dir/%s/%s%d.bin'%(d,'하위/' if i>2 else '',i),random.Random(i).randbytes(5000+i),T)
# 그 밖
b=rnd.randbytes(3000000); w('etc/모델.safetensors',b,T); w('etc/백업/모델.safetensors',b,T+1); c=bytearray(b); c[1200000]^=1; w('etc/모델 비슷.safetensors',bytes(c),T)
w('etc/a/lib.dll',rnd.randbytes(9000),T); shutil.copytree(R+'/etc/a',R+'/etc/b앱'); w('etc/b앱/x.dat',b'x'*500); w('etc/a/y.dat',b'y'*600)
w('etc/빈1.txt',b''); w('etc/빈2.txt',b'')
au=rnd.randbytes(60000); id3=b'ID3\x04\0\0\0\0\x02\x00'+b'\0'*256
w('mus/곡.mp3',id3+au,T); w('mus/곡 태그없음.mp3',au,T)
os.link(R+'/etc/모델.safetensors',R+'/etc/하드링크.safetensors')
