#!/usr/bin/env python3
"""중복 정리기 엔진 시험. 사용: run_tests.py <scan_cli 실행 명령...>   (예: run_tests.py ./w.sh out/scan_cli.exe)
make_data.py 가 만든 자료로 판정·옮기기·되돌리기·보호를 확인한다."""
import os,sys,subprocess,hashlib,shutil,re
H=os.environ.get('T','/home/claude/t'); os.chdir(H); CMD=sys.argv[1:]; Z='Z:'+H.replace('/','\\')+'\\'
def run(*a): return subprocess.run([*CMD,*a],capture_output=True).stdout.decode('utf8')
def snap(d): return {os.path.relpath(os.path.join(a,f),d):(hashlib.md5(open(os.path.join(a,f),'rb').read()).hexdigest(),os.stat(os.path.join(a,f)).st_mtime_ns//100) for a,_,fs in os.walk(d) for f in fs}
def parse(o): return {m[3]:(m[2],m[1]=='x',m[4]) for m in re.finditer(r'^ \[(.)\] (\w+)\t.*\\([^\\\t\r\n]+)\t([^\r\n]*)',o,re.M)}
ok=bad=0
def T(name,c):
    global ok,bad
    if c: ok+=1
    else: bad+=1; print('실패:',name)
subprocess.run([sys.executable,'mk.py'],check=True)
pr=lambda *n:[(os.makedirs(os.path.dirname('data/'+p),exist_ok=True),open('data/'+p,'wb').write(b)) for p,b in n]
ico=os.urandom(3000); mod=os.urandom(1500000)
pr(('app1/main.py',b'x'*30),('app1/web/icon.png',ico),('app2/main.py',b'y'*30),('app2/web/icon.png',ico),('app1/models/m.bin2',mod),('app2/models/m2.bin2',mod))
long_='data/'+'/'.join(['아주아주긴폴더이름을가진자리'*3]*6); lb=os.urandom(5000)
os.makedirs(long_); open(long_+'/긴경로원본.bin','wb').write(lb); open(long_+'/긴경로원본 (1).bin','wb').write(lb)
os.symlink(H+'/data/etc',H+'/data/연결폴더')
o=run('--near=3',Z+'data'); r=parse(o)
E={'검객전 1-170 (1).txt':('EXACT',1),'검객전 1-170.txt':('SAME',1),'받은것 A.txt':('SAME',1),'전혀 다른 이름.txt':('INSIDE',1),'덧붙임.txt':('NEAR',0),'검객전 1-60 수정.txt':('NEAR',0),'번체.txt':('NEAR',0),
 '별들의노래 1-50.txt':('NAME',0),'다른소설.epub':('SAME',0),'그림 정보없음.png':('SAME',1),'그림 생성정보.png':('SAME',0),'작은.jpg':('NEAR',0),'돌림.jpg':('NEAR',0),'뒤집음.jpg':('NEAR',0),'재저장.jpg':('NEAR',0),
 '만화 1권.zip':('SAME',1),'만화 7z.7z':('SAME',1),'만화 r5.rar':('SAME',1),'만화 일부.zip':('INSIDE',1),'만화 광고.zip':('NEAR',0),'소설모음.zip':('UNPACKED',0),'곡 태그없음.mp3':('SAME',0),'긴경로원본 (1).bin':('EXACT',1),'m2.bin2':('EXACT',1)}
for k,(rel,sel) in E.items(): T(k+' '+str(r.get(k)),k in r and r[k][0]==rel and r[k][1]==bool(sel))
for k in ('빠진회차.txt','다른5.jpg','흰1.png','흰2.png','일부수정.png','깨진.jpg','모델 비슷.safetensors','암호.7z','암호.rar','빈1.txt','하드링크.safetensors','짧은1.txt'): T('묶이면 안 됨 '+k,k not in r)
T('프로그램 폴더 아이콘은 자동 선택 안 함',r['icon.png'][0] in('KEEP','EXACT') and not any('icon.png' in l and '[x]' in l for l in o.split('\n')))
os.makedirs('prog/모음집',exist_ok=True); os.makedirs('prog/소설',exist_ok=True); nv='\n'.join('제%d화\n'%i+'하늘 바람 검객 이야기 %d '%i*30 for i in range(1,20)); [open(q,'w').write(nv) for q in ('prog/모음집/받은 것.txt','prog/소설/하늘 1-19.txt')]; [open(q,'wb').write(b'icon'*600) for q in ('prog/모음집/ic.ico','prog/소설/ic.ico')]; open('prog/모음집/a.dll','wb').write(b'z'*3000); o2=run(Z+'prog'); T('dll 섞인 모음집의 소설은 고름',sum('[x]' in l and '.txt' in l for l in o2.split('\n'))==1); T('dll 섞인 폴더의 작은 부품은 안 고름',not any('[x]' in l and '모음집\\ic.ico' in l for l in o2.split('\n'))); shutil.rmtree('prog')
T('dll 자동 선택 안 함',not any('lib.dll' in l and '[x]' in l for l in o.split('\n')))
T('같은 파일이 두 경로로 보여도 옮기지 않음',not any('연결폴더' in l and '[x]' in l and 'safetensors' in l and '비슷' in l for l in o.split('\n')))
os.remove('data/연결폴더')
T('폴더째',o.count('폴더째 같음')==4)
for n in (0,1,2):
    x=parse(run('--near=%d'%n,Z+'data')); T('찾기 단계 %d'%n,('덧붙임.txt' in x)==(n>0) and x['전혀 다른 이름.txt'][0]=='INSIDE' if n else '전혀 다른 이름.txt' not in x or x['전혀 다른 이름.txt'][0]!='NEAR')
shutil.rmtree('q',ignore_errors=True); a=snap('data'); da={d for d,_,_ in os.walk('data')}
o=run('--q='+Z+'q','--move',Z+'data'); print(*[l for l in o.split('\n') if l.startswith(('MOVED','  !'))]); m=int(re.search(r'MOVED (\d+) fail 0 skip 0',o)[1]); b=snap('data'); q=snap('q')
T('옮긴 수',len(a)-len(b)==m and m>15); T('내용 보존',{v[0] for k,v in a.items() if k not in b}<={v[0] for v in q.values()}); T('빈 폴더 정리',not os.path.exists('data/dir/앨범 - 복사본'))
o=run('--q='+Z+'q','--undo'); T('되돌리기',snap('data')==a and {d for d,_,_ in os.walk('data')}==da and not os.path.exists('q'))
run('--q='+Z+'q','--move',Z+'data'); w='data/novel/전혀 다른 이름.txt'; open(w,'w').write('새 파일'); o=run('--q='+Z+'q','--undo'); T('되돌릴 때 덮어쓰지 않음',open(w).read()=='새 파일' and os.path.exists('data/novel/전혀 다른 이름 (되돌림).txt'))
subprocess.run([sys.executable,'mk.py'],check=True)
for k in range(5):
    o=run('--keep=%d'%k,Z+'data'); T('남길 기준 %d'%k,all(any(not l.startswith(' [x]') for l in g.split('\n') if l.startswith(' [')) for g in o.split('GROUP')[1:]))
o=run('--protect',Z+'data\\novel',Z+'data'); T('보호 폴더',not any(l.startswith(' [x]') and '\\novel\\' in l for l in o.split('\n')))
o=run('--skip',Z+'data\\novel',Z+'data'); T('제외 폴더','\\novel\\' not in o)
m1=os.urandom(9000); pr(('확장자/ㄱ.mp4',m1),('확장자/ㄱ.bak',m1),('확장자/ㄴ',m1[::-1]),('확장자/ㄴ.safetensors',m1[::-1]))
j=open('data/img/재저장.jpg','rb').read(); os.makedirs('data2',exist_ok=True); open('data2/가짜.png','wb').write(j); open('data2/진짜.jpg','wb').write(j)
for k in (0,1,2,4):
    x=parse(run('--keep=%d'%k,Z+'data\\확장자',Z+'data2')); T('확장자 기준 %d'%k,all(x[n][0]=='KEEP' for n in ('ㄱ.mp4','ㄴ.safetensors','진짜.jpg')) and x['ㄱ.bak'][1] and x['가짜.png'][1])
# 실제 자료에서 나온 경우들
import random; q=random.Random(9); W='바람이 불었다 칼을 뽑았다 강호는 넓다 그는 웃었다 밤이 깊었다'.split(); L=[' '.join(q.choice(W) for _ in range(12))+'.' for _ in range(400)]
hj=[('第'+n+'章' if i%40==0 else l) for i,(l,n) in enumerate(zip(L,[('一二三四五六七八九十'[i//40]) for i in range(400)]))]
pg=[x for i,l in enumerate(hj) for x in ([l,'- %d -'%i] if i%25==0 else [l])]
pr(('호환/본문.txt','\n'.join(hj).encode('utf-8')),('호환/쪽번호.txt','\n'.join(pg).replace('六','\uf9d1').encode('cp949')))
o=run(Z+'data\\호환'); x=parse(o); T('쪽 번호·호환 한자 무시 '+str(x),any(v[0]=='SAME' for v in x.values()) and o.count('빠짐 0')==2 and '빠짐 1' not in o)
from PIL import Image; import io
def shot(n,im,t,s=None):
    e=Image.Exif(); d=e.get_ifd(0x8769); d[36867]=t; b=io.BytesIO(); im.save(b,'JPEG',quality=s or 92,exif=e); pr((n,b.getvalue()))
im=Image.open('data/img/재저장.jpg').convert('RGB'); i2=im.copy(); i2.paste((90,90,200),(400,300,430,330))
shot('연속/DSC00101.JPG',im,'2020:06:26 11:34:25'); shot('연속/DSC00102.JPG',i2,'2020:06:26 11:34:25'); shot('연속/DSC00101_편집.jpg',im,'2020:06:26 11:34:25',50)
o=run(Z+'data\\연속'); T('연속 촬영 구별 '+o,'DSC00102' in o and '따로 찍은 사진' in o and '고친 것' in o)
pr(('썸/a.png',open('data/img/그림 정보없음.png','rb').read()),('썸/Thumbnails/a.png',open('data/img/그림 정보없음.png','rb').read())); o=run(Z+'data\\썸'); T('썸네일 폴더 건너뜀',o.startswith('files 1 groups 0'))
a='data\\novel\\'; o=run('--cmp',Z+a+'검객전 1-170.txt',Z+a+'덧붙임.txt'); T('두 파일 비교 '+o[:300],'NEAR' in o and '작가 후기' in o and '[x]' not in o)
o=run('--cmp',Z+a+'별들의노래 1-50.txt',Z+a+'다른소설 1-170.txt'); T('다른 두 글','DIFF' in o); o=run('--cmp',Z+'data\\img\\다른5.jpg',Z+a+'덧붙임.txt'); T('종류가 다른 두 파일','DIFF' in o); o=run('--cmp',Z+'data\\img\\다른5.jpg',Z+'data\\img\\다른6.jpg'); T('다른 두 사진','DIFF' in o)
for n in ('호환','연속','썸'): shutil.rmtree('data/'+n)
f1=run('--last='+Z+'last.bin',Z+'data').split('\n',1)[1]; f2=run('--last='+Z+'last.bin').split('\n',1)[1]; T('지난 결과 다시 보기',f1.split('BADIMG')[0]==f2.split('BADIMG')[0].rstrip()+('' if f1.split('BADIMG')[0].rstrip()!=f1.split('BADIMG')[0] else '') or f1.split('BADIMG')[0].strip()==f2.strip())
T('그대로면 달라진 것 없음','CHANGED' not in f2); os.remove('data/novel/검객전 1-170.txt'); open('data/novel/새글.txt','w').write('새로 넣은 글'*300); o=run('--last='+Z+'last.bin'); T('새 파일·없어진 파일을 셈','CHANGED 1 1' in o); f3=parse(o); T('없어진 파일은 빠지고 관계를 이음','검객전 1-170.txt' not in f3 and f3['검객전 1-170 (1).txt'][0]=='SAME')
subprocess.run([sys.executable,'mk.py'],check=True)
shutil.rmtree('cache',ignore_errors=True); os.makedirs('cache'); x=run('--data='+Z+'cache',Z+'data').split('\n',1)[1]; y=run('--data='+Z+'cache',Z+'data').split('\n',1)[1]; T('기억 파일을 써도 결과 같음',x==y and x)
full=parse(y); seen=set()
for st in ('2,1','3,1','3,400000','3,2500000','4,1','4,12','4,22','5,1','5,3'):  # 여러 자리에서 멈추고 이어서 하기
    shutil.rmtree('cache',ignore_errors=True); os.makedirs('cache'); o=run('--stop='+st,'--data='+Z+'cache','--last='+Z+'part.bin',Z+'data'); w=o.split('\n',1)[0].strip(); seen.add(w); h=parse(o)
    T('멈춤 '+st+' 저장 안 함',w not in('STOPPED','PARTIAL') or not os.path.exists('part.bin'))
    T('멈춤 '+st+' 자동으로 고른 것은 끝까지 해도 중복',all(n in full for n,v in h.items() if v[1])); T('멈춤 '+st+' 이어서 하면 결과 같음',run('--data='+Z+'cache',Z+'data').split('\n',1)[1]==y)
    if os.path.exists('part.bin'): os.remove('part.bin')
print('멈춘 결과 종류',seen); T('중간 결과가 실제로 나옴','PARTIAL' in seen)
s0=snap('data'); o=run('--stop=4,1','--q='+Z+'data\\q',Z+'data','--move'); m=re.search(r'MOVED (\d+) fail 0',o); T('멈춘 결과로 옮기기 '+o[-300:],bool(m) and int(m[1])>0); run('--undo','--q='+Z+'data\\q'); shutil.rmtree('data/q',ignore_errors=True); T('멈춘 결과 되돌리기',snap('data')==s0)
# 회차가 들어가는 파일, 이름 꼬리표와 정규식, 기호만 다른 글, 맥 이름
def ch(s,a,b): return '\n\n'.join('제%d화\n'%c+'\n'.join(''.join(__import__('random').Random('%s%d.%d'%(s,c,l)).choices('가나다라검객무림천하강호비급소녀마을',k=50))+'.' for l in range(10)) for c in range(a,b+1)).encode()
pr(('회차/가/하늘1-23편.txt',ch('ㄱ',1,23)),('회차/나/하늘1-44편.txt',ch('ㄱ',1,44)),('회차/나/강물1-23편.txt',ch('ㄴ',1,23)),('회차/가/강물24-44편.txt',ch('ㄴ',24,44)),('회차/가/[완결] 바다 1-23 @아무개.txt',ch('ㄷ',1,23)),('회차/나/바다 1-44.txt',ch('ㄹ',1,44)),('회차/가/xx산길 1-20.txt',ch('ㅁ',1,20)),('회차/나/산길 1-30.txt',ch('ㅂ',1,30)),('회차/나/샘플.txt',ch('ㄱ',1,23)))
o=run(Z+'data\\회차'); x=parse(o); T('회차 포함 자동',x['하늘1-23편.txt'][:2]==('INSIDE',True)); T('이어진 회차는 그대로','강물' not in o); T('@꼬리표 무시',x.get('[완결] 바다 1-23 @아무개.txt',('',1))[:2]==('NAME',False)); T('규칙 없으면 xx산길 안 묶임','산길' not in o)
o=run('--dropname=^xx','--skipname=^샘플',Z+'data\\회차'); T('정규식 지우기·건너뛰기','xx산길' in o and '샘플' not in o)
for bad_re in ('(','[','*a','(a+)+$','a{99999}','\\1','[힣-가]'): o=run('--dropname='+bad_re,'--skipname='+bad_re,Z+'data\\회차'); T('이상한 정규식 '+bad_re,o.startswith('files'))
s='\n'.join('항목%d = +%d.5'%(i,i) for i in range(40)); pr(('기호/a.txt',s.encode()),('기호/b.txt',s.replace('+7','-7').encode()),('기호/c.txt',s.replace('\n','\r\n\r\n').encode('utf-16')))
o=run(Z+'data\\기호'); x=parse(o); T('기호만 다르면 자동으로 안 고름 '+o,o.count('[x]')==1 and o.count('문장부호')==1); [shutil.rmtree('data/'+n) for n in ('회차','기호')]
# 카메라가 조금 움직이고 밝기가 달라진 사진, 짧은 문서의 작은 차이, 제목 정보만 다른 영상·소리
from PIL import ImageFilter,ImageDraw as ID2
def scene(seed,dx=0,dy=0,g=1.0,bl=1):
    q=__import__('random').Random(seed); im=Image.new('RGB',(1300,900),tuple(q.randrange(40,160) for _ in '123')); d=ID2.Draw(im)
    for _ in range(70): x,y,s=q.randrange(1300),q.randrange(900),q.randrange(20,150); d.ellipse((x,y,x+s,y+s*.8),fill=tuple(q.randrange(256) for _ in '123'))
    return im.crop((100+dx,100+dy,1000+dx,700+dy)).point(lambda v:min(255,int(v*g))).filter(ImageFilter.GaussianBlur(bl))
shot('움직임/DSC00501.JPG',scene(1),'2020:06:26 11:34:25'); shot('움직임/DSC00502.JPG',scene(1,16,-12,1.12,2),'2020:06:26 11:34:32')
for i in range(2,40): shot('움직임/DSC%05d.JPG'%(600+i),scene(i),'2020:06:27 11:%02d:00'%i)
for lv in (2,3): o=run('--near=%d'%lv,Z+'data\\움직임'); T('조금 움직인 사진 %d단계 '%lv+o,'groups 1 ' in o and 'DSC00501' in o and 'DSC00502' in o)
S1='안녕하세요. 이번 주 토요일 오후 세 시에 모임이 있습니다. 장소는 지난번과 같은 카페이고 늦으시는 분은 미리 연락 주세요. 준비물은 따로 없습니다.'
pr(('짧은/a.txt',S1.encode()),('짧은/b.txt',S1.replace('세 시','네 시').encode()),('짧은/c.txt','오늘 저녁 메뉴는 된장찌개와 계란말이로 정했고 내일 아침에는 우유와 빵을 먹을 생각이라 마트에 들러 재료를 사 와야 한다. 세제도 떨어졌다.'.encode()))
o=run(Z+'data\\짧은'); T('짧은 문서의 작은 차이 '+o,'groups 1 ' in o and o.count('NEAR')==1 and '[x]' not in o and 'c.txt' not in o)
box=lambda t,b:(len(b)+8).to_bytes(4,'big')+t+b
md=os.urandom(90000); fl=lambda t:b'fLaC'+bytes([0x84])+len(t).to_bytes(3,'big')+t+md[::-1]
pr(('영상/a.mp4',box(b'ftyp',b'isom0000')+box(b'moov',b'x'*300)+box(b'mdat',md)),('영상/b.mp4',box(b'ftyp',b'isom0000')+box(b'mdat',md)+box(b'moov',b'y'*400)),('영상/c.mp4',box(b'ftyp',b'isom0000')+box(b'moov',b'x'*300)+box(b'mdat',md[:-1]+bytes([md[-1]^1]))),('영상/a.flac',fl(b'1'*50)),('영상/b.flac',fl(b'2'*70)),('영상/x.mp4',b'\0'*20000),('영상/y.mp4',box(b'ftyp',b'isom')+b'\xff'*5000))
o=run(Z+'data\\영상'); T('제목 정보만 다른 영상·소리 '+o,'groups 2 ' in o and o.count('SAME')==2 and '[x]' not in o and 'c.mp4' not in o); [shutil.rmtree('data/'+n) for n in ('움직임','짧은','영상')]
import random  # 연속 촬영이 길게 이어질 때: 모두 남길 사진과 견준 차례
from PIL import ImageDraw
for i in range(9):
    im=Image.new('RGB',(900,600),(70,110,60)); d=ImageDraw.Draw(im); random.seed(4)
    for _ in range(60): q=random.randrange(900),random.randrange(600); d.ellipse((*q,q[0]+90,q[1]+70),fill=(random.randrange(255),random.randrange(200),90))
    d.rectangle((300+i*14,300,360+i*14,420),fill=(20,20,190)); shot('버스트/DSC%05d.JPG'%(300+i),im,'2020:06:26 11:35:%02d'%i)
shutil.copy('data/버스트/DSC00303.JPG','data/버스트/DSC00303 (1).JPG')
o=run(Z+'data\\버스트'); G=[[int(v) for v in re.findall(r'(\d+)% 비슷함',g)] for g in o.split('GROUP')[1:]]; T('연속 촬영은 남길 사진과 닮은 차례 '+o,sum(map(len,G))>=5 and all(g==sorted(g,reverse=True) for g in G) and o.count('[x]')==1); shutil.rmtree('data/버스트')
print('통과',ok,'실패',bad); sys.exit(bad>0)
