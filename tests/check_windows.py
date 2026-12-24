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
sys.exit(bad>0)
