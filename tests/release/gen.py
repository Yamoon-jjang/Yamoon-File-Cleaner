# 정답을 아는 파일 나무를 무작위로 만들고, 앱이 옮긴 뒤 '같은 내용이 남아 있는가'를 앱과 무관하게 확인
import random,os,io,hashlib,zipfile,re,unicodedata
from PIL import Image,ImageDraw,PngImagePlugin
HAN='가나다라마바사아자차카타파하검객무림천하강호비급소녀마을달빛노래사랑전쟁용사마법제국황제바람구름하늘바다산길집밤낮봄여름가을겨울'
def para(r): return ''.join(r.choice(HAN)+(' ' if r.random()<.3 else '') for _ in range(r.randint(30,120))).strip()+r.choice(['.','!','?','…','.”'])
def novel(r,n): return [('제%d화'%(i//8+1) if i%8==0 else para(r)) for i in range(n)]
def img(r):
    im=Image.new('RGB',(r.randint(200,640),r.randint(200,480)),tuple(r.randrange(256) for _ in '123')); d=ImageDraw.Draw(im)
    for _ in range(12): x,y=r.randrange(im.width),r.randrange(im.height); d.ellipse((x,y,x+r.randint(20,200),y+r.randint(20,200)),fill=tuple(r.randrange(256) for _ in '123'))
    return im
NM=['소설','사진 모음','a','IMG_0001','보고서 최종','file','テスト','中文名','é à','이름 (특수)&%$#@!','🙂 이모지','.숨김','끝점..x','긴'*60,'100% [완결]','-dash','=1+1','공백  둘']
def name(r,e,used,d):
    for k in range(999):
        n=r.choice(NM)+('' if k==0 and r.random()<.4 else r.choice([' (%d)'%r.randint(1,9),'_%d'%r.randint(1,99),' - 복사본','%d'%r.randint(1,999)]))+e
        if (d+'/'+n).lower() not in used: used.add((d+'/'+n).lower()); return n
def enc(r,s):
    e=r.choice(['utf-8','utf-8-sig','utf-16','cp949']); nl=r.choice(['\n','\r\n'])
    return s.replace('\n',nl).encode(e,'replace' if e=='cp949' else 'strict')
def make(root,seed):
    r=random.Random(seed); os.makedirs(root); dirs=[root]; used=set()
    for i in range(r.randint(2,9)):
        d=r.choice(dirs)+'/'+r.choice(['폴더','백업','Backup','사진','2020-01-01','deep','한글 폴더','보관'])+str(i); os.makedirs(d); dirs.append(d)
    meta={}
    def put(e,b,m):
        d=r.choice(dirs); p=d+'/'+name(r,e,used,d); open(p,'wb').write(b); t=r.randint(1.3e9.__int__(),1700000000); os.utime(p,(t,t)); meta[os.path.relpath(p,root)]=m
    for _ in range(r.randint(3,7)):   # 글과 그 변형
        L=novel(r,r.randint(6,60)); base='\n'.join(L); M=('text',base)
        for _ in range(r.randint(1,4)):
            k=r.random()
            if k<.35: s=base
            elif k<.5: s='\n\n'.join(L)
            elif k<.62: s=re.sub('(.{20})',r'\1\n',base)
            elif k<.74: a=r.randint(0,len(L)//2); s='\n'.join(L[a:a+max(4,len(L)//2)])
            elif k<.82: q=L[:]; q[r.randrange(len(q))]=para(r); s='\n'.join(q)
            elif k<.9: i=r.randrange(len(base)); s=base[:i]+r.choice(HAN)+base[i+1:]
            else: q=L[:]; r.shuffle(q); s='\n'.join(q)
            put(r.choice(['.txt','.txt','.TXT','.cap','.md','.text']),enc(r,s),('text',s))
    for _ in range(r.randint(2,5)):   # 기호가 뜻을 바꾸는 짧은 글
        s='\n'.join('항목%d = %s%d%s%d'%(i,r.choice('+-'),r.randint(1,99),r.choice('.,:/'),r.randint(0,99)) for i in range(30)); put('.txt',s.encode(),('text',s))
        if r.random()<.7: q=s.replace('+','-',1) if r.random()<.5 else s.replace('.',',',1); put('.txt',q.encode(),('text',q))
    for _ in range(r.randint(2,5)):   # 사진과 그 변형
        im=img(r)
        for _ in range(r.randint(1,4)):
            b=io.BytesIO(); k=r.random(); j=im
            if k<.15: j=im.resize((im.width//2,im.height//2))
            elif k<.3: j=im.copy(); ImageDraw.Draw(j).rectangle((5,5,30,30),fill=(0,0,0))
            elif k<.36: j=im.copy(); j.putpixel((3,3),tuple(255-c for c in j.getpixel((3,3))))
            elif k<.42: j=im.rotate(90,expand=True)
            e=r.choice(['.png','.jpg','.bmp','.png']); md=''
            if e=='.png':
                pi=PngImagePlugin.PngInfo(); 
                if r.random()<.4: md='prompt %d'%r.randint(1,3); pi.add_text('parameters',md)
                j.save(b,'PNG',pnginfo=pi,compress_level=r.randint(1,9))
            elif e=='.jpg':
                ex=Image.Exif(); 
                if r.random()<.5: md='2020:01:0%d 10:00:00'%r.randint(1,3); ex.get_ifd(0x8769)[36867]=md
                j.save(b,'JPEG',quality=r.choice([60,92]),exif=ex)
            else: j.save(b,'BMP')
            put(e,b.getvalue(),('img',hashlib.md5(Image.open(io.BytesIO(b.getvalue())).convert('RGB').tobytes()).hexdigest()+str(j.size),md))
    for _ in range(r.randint(2,6)):   # 아무 파일
        b=r.randbytes(r.choice([0,1,900,1024,5000,1048577,1600000]))
        for _ in range(r.randint(1,4)):
            c=b
            if len(b)>70000 and r.random()<.4: i=r.randrange(len(b)); c=b[:i]+bytes([b[i]^1])+b[i+1:]
            put(r.choice(['.bin','','.dat','.zip','.pdf','.mp4','.exe','.jpg','.hwp','.epub']),c,('bin',))
    for _ in range(r.randint(1,3)):   # 압축과 풀어 둔 것
        fs=[('f%d.%s'%(i,r.choice(['txt','bin'])),r.randbytes(r.randint(10,4000))) for i in range(r.randint(1,5))]
        for _ in range(r.randint(1,3)):
            b=io.BytesIO(); z=zipfile.ZipFile(b,'w',r.choice([0,8])); [z.writestr(zipfile.ZipInfo(a,(r.randint(1990,2020),1,1,0,0,0)),c) for a,c in (fs if r.random()<.7 else fs[:-1] or fs)]; z.close(); put('.zip',b.getvalue(),('zip',tuple(sorted((a,hashlib.md5(c).hexdigest()) for a,c in zipfile_items(b)))))
        if r.random()<.5:
            d=r.choice(dirs)+'/풀림%d'%r.randint(1,9999); os.makedirs(d,exist_ok=True)
            for a,c in fs: open(d+'/'+a,'wb').write(c); meta[os.path.relpath(d+'/'+a,root)]=('bin',)
    if r.random()<.6 and len(dirs)>1:  # 폴더째 복사
        import shutil; s=r.choice(dirs[1:]); t=root+'/통째복사%d'%r.randint(1,99)
        shutil.copytree(s,t); 
        for a,_,f in os.walk(t):
            for x in f: p=os.path.join(a,x); meta[os.path.relpath(p,root)]=meta[os.path.relpath(s+p[len(t):],root)]
    return meta
def zipfile_items(b):
    z=zipfile.ZipFile(b); return [(n,z.read(n)) for n in z.namelist()]
def core(s): return ''.join(unicodedata.normalize('NFKC',s).split())
