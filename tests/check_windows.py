"""실제 윈도우(또는 Wine)에서 하는 짧은 확인. 사용: check_windows.py <scan_cli 실행 명령...>  리눅스에서는 경로를 Z: 로 바꿔 넘김"""
import os,sys,subprocess,shutil,tempfile,zipfile,random,hashlib,unicodedata
sys.stdout.reconfigure(encoding='utf-8'); WIN=os.name=='nt'; R=os.path.join(tempfile.mkdtemp(),'확인 자료'); D=os.path.join(R,'d'); bad=0
P=lambda p:p if WIN else 'Z:'+p.replace('/','\\')
def run(*a): return subprocess.run([*sys.argv[1:],*a],capture_output=True).stdout.decode('utf8','replace')
def T(m,c,o=''):
    global bad; print('통과' if c else '실패',m); 
    if not c: bad+=1; print(o[-1500:])
def w(p,b): p=os.path.join(D,p); os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(b if isinstance(b,bytes) else b.encode())
def snap():  # 윈도우에서는 \\\\?\\ 를 붙여 NUL.txt 나 끝이 점인 이름도 그대로 다룸 (os.path 함수는 장치 이름으로 바꿔 버림)
    top=('\\\\?\\' if WIN else '')+D; out={}; st=['']
    while st:
        r=st.pop()
        for e in os.scandir(top+(os.sep+r if r else '')):
            q=r+os.sep+e.name if r else e.name
            if e.is_dir(): st.append(q)
            else: out[q]=hashlib.md5(open(top+os.sep+q,'rb').read()).hexdigest()
    return out
def ch(s,a,b): return '\n\n'.join('제%d화\n'%c+'\n'.join(''.join(random.Random('%s%d.%d'%(s,c,l)).choices('가나다라검객무림천하강호비급소녀마을',k=50))+'.' for l in range(10)) for c in range(a,b+1))
w('가/하늘 1-23.txt',ch('ㄱ',1,23)); w('나/하늘 1-44.txt',ch('ㄱ',1,44).replace('\n','\r\n').encode('utf-16')); w('가/강물 1-23.txt',ch('ㄴ',1,23)); w('나/강물 24-44.txt',ch('ㄴ',24,44)); w('나/'+unicodedata.normalize('NFD','맥 이름')+'.txt',unicodedata.normalize('NFD',ch('ㄷ',1,9))); w('가/맥 이름.txt',ch('ㄷ',1,9))
s='\n'.join('항목%d = +%d.5'%(i,i) for i in range(40)); w('가/기호.txt',s); w('나/기호2.txt',s.replace('+7','-7')); b=random.Random(1).randbytes(1500000); w('가/큰 파일.bin',b); w('나/큰 파일 (1).bin',b)
F={'%d.dat'%i:random.Random(i).randbytes(3000) for i in range(5)}
for n,c in (('가/묶음.zip',8),('나/묶음 다시.zip',0)):
    os.makedirs(os.path.dirname(os.path.join(D,n)),exist_ok=True)
    with zipfile.ZipFile(os.path.join(D,n),'w',c) as z: [z.writestr(k,v) for k,v in F.items()]
if WIN:
    for n in ('끝점.txt.','NUL.txt','깨진\ud83d글자.txt'): open('\\\\?\\'+os.path.join(D,'가',n),'wb').write(b[:5000])
o=run(P(D)); L=lambda n:next((l for l in o.splitlines() if l.startswith(' [') and '\\'+n+'\t' in l),'')
T('회차가 긴 파일에 포함',L('하늘 1-23.txt').startswith(' [x] INSIDE'),o); T('이어지는 회차는 그대로','강물' not in o,o); T('기호만 다르면 고르지 않음',o.count('문장부호')==1 and not any('[x]' in l and '기호' in l for l in o.splitlines()),o); T('맥 자모 본문',sum('맥' in unicodedata.normalize('NFC',l) and '[x]' in l for l in o.splitlines())==1,o); T('똑같은 큰 파일',L('큰 파일 (1).bin').startswith(' [x] EXACT'),o); T('압축 속 비교','속 파일이 모두 같음' in o,o)
a=snap(); o=run('--q='+P(os.path.join(R,'q')),P(D),'--move'); n=len(a)-len(snap()); T('옮기기 %d개'%n,n==(6 if WIN else 4) and 'fail 0 skip 0' in o,o); o=run('--undo','--q='+P(os.path.join(R,'q'))); T('되돌리면 처음과 같음',snap()==a and not os.path.exists(os.path.join(R,'q')),o)
# v2.3: real scan -> all clear -> exact preset -> current scope only -> move/undo.
D=os.path.join(R,'scope-data'); q2=os.path.join(R,'scope-quarantine')
raw=random.Random(807).randbytes(4096)
w('protected/원본.bin',raw); w('current/사본 A.bin',raw); w('hidden/사본 B.bin',raw)
w('current/다른 파일.bin',random.Random(808).randbytes(4096))
# Non-exact same manuscript plus near version must remain after exact preset.
body=ch('scope',1,15)
w('protected/소설.txt',body); w('current/소설 다른 형식.txt',body.replace('\n','\r\n').encode('utf-16'))
before=snap()
o=run('--q='+P(q2),'--pick=exact','--scope='+'\\current\\',P(D),'--protect',P(os.path.join(D,'protected')),'--move')
after=snap()
T('v2.3 필터 밖 체크는 이동하지 않음',set(before)-set(after)=={os.path.join('current','사본 A.bin')} and 'HELD 1' in o and 'MOVED 1 fail 0 skip 0' in o,o)
T('v2.3 보호·본문만 동일·다른 파일 원본 유지',all(before[k]==after[k] for k in after),o)
o=run('--undo','--q='+P(q2))
T('v2.3 범위 정리 되돌리면 모든 파일 동일',snap()==before,o)
# v2.4: names and encoding do not control byte-exact detection; body comparison remains a separate result.
D=os.path.join(R,'exact-text')
body=ch('v24',1,3)
w('one/alpha.txt',body); w('two/unrelated-name.txt',body)
w('three/unrelated-other-encoding.txt',body.replace('\n','\r\n').encode('utf-16'))
w('four/different-punctuation.txt',body.replace('.', '!',1))
o=run('--near=0',P(D))
T('v2.4 파일 이름이 달라도 완전 동일 검출',sum(' EXACT' in l for l in o.splitlines() if l.startswith(' ['))==1,o)
T('v2.4 다른 저장 형식의 본문 비교 검출',any(' SAME' in l and '[x]' in l for l in o.splitlines()),o)
T('v2.4 문장부호 차이는 자동 체크하지 않음',not any('[x]' in l and '문장부호' in l for l in o.splitlines()),o)
# v2.4 replacement build: keeping the larger file is an explicit option, never a replacement for the content test.
D=os.path.join(R,'keep-size'); q3=os.path.join(R,'keep-size-quarantine')
body=ch('keep-size',1,6)
w('large/older-large.txt',body.replace('\n','\r\n')); w('small/newer-small.txt',body)
large=os.path.join(D,'large','older-large.txt'); small=os.path.join(D,'small','newer-small.txt')
os.utime(large,(1700000000,1700000000)); os.utime(small,(1800000000,1800000000))
T('큰 파일 시험 자료의 크기 차이',os.path.getsize(large)>os.path.getsize(small))
o=run('--near=0','--keep=5',P(D))
T('큰 파일 우선: 최근 파일보다 큰 파일을 보존',any(' [ ] KEEP' in l and 'older-large.txt' in l for l in o.splitlines()) and any(' [x] SAME' in l and 'newer-small.txt' in l for l in o.splitlines()),o)
o=run('--near=0','--keep=1',P(D))
T('기존 최근 파일 기준 유지',any(' [ ] KEEP' in l and 'newer-small.txt' in l for l in o.splitlines()),o)
before=snap()
o=run('--near=0','--keep=5','--q='+P(q3),P(D),'--move')
after=snap()
T('큰 파일 우선 실제 이동: 작은 파일만 이동',set(before)-set(after)=={os.path.join('small','newer-small.txt')} and all(before[k]==after[k] for k in after) and 'MOVED 1 fail 0 skip 0' in o,o)
o=run('--undo','--q='+P(q3))
T('큰 파일 우선 되돌리기 원본 복구',snap()==before,o)
o=run('--near=0','--keep=5',P(D),'--protect',P(os.path.join(D,'small')))
T('작은 파일이 보호된 경우 보호 우선',any(' [ ] KEEP' in l and 'newer-small.txt' in l for l in o.splitlines()) and not any(' [x]' in l and 'newer-small.txt' in l for l in o.splitlines()),o)
# Larger byte size (extra blank lines) must not override a confirmed longer manuscript.
D=os.path.join(R,'keep-size-content'); short=ch('inclusion-size',1,5); long=ch('inclusion-size',1,10)
w('partial/partial-big.txt',short+'\n'*len(long.encode())); w('complete/complete-small.txt',long)
T('본문 포함 시험 자료: 일부 파일이 용량은 큼',os.path.getsize(os.path.join(D,'partial','partial-big.txt'))>os.path.getsize(os.path.join(D,'complete','complete-small.txt')))
o=run('--keep=5',P(D))
T('파일 크기보다 실제 포함 관계 우선',any(' [ ] KEEP' in l and 'complete-small.txt' in l for l in o.splitlines()) and any(' INSIDE' in l and 'partial-big.txt' in l for l in o.splitlines()),o)
# Different punctuation is not automatically selected just because one file has a larger byte size.
D=os.path.join(R,'keep-size-punctuation'); body=ch('punct-size',1,4)
w('a.txt',body); w('b.txt',body.replace('.', '!',1).replace('\n','\r\n'))
o=run('--near=0','--keep=5',P(D))
T('큰 파일 기준도 문장부호 차이는 자동 체크하지 않음',not any(l.startswith(' [x]') for l in o.splitlines()) and '문장부호' in o,o)
D=os.path.join(R,'keep-size-zip'); os.makedirs(D,exist_ok=True)
for n,c in [('large.zip',zipfile.ZIP_STORED),('small.zip',zipfile.ZIP_DEFLATED)]:
    with zipfile.ZipFile(os.path.join(D,n),'w',c) as z: z.writestr('document.txt',b'x'*50000)
o=run('--near=0','--keep=5',P(D))
T('동일 속 파일 압축의 큰 파일 추천',any(' [ ] KEEP' in l and 'large.zip' in l for l in o.splitlines()) and any(' [x] SAME' in l and 'small.zip' in l for l in o.splitlines()),o)
sys.exit(bad>0)
