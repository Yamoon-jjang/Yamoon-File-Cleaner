import os,subprocess,shutil,unicodedata as U,zipfile,io,random
W='/home/claude/t/w.sh'; CLI='/home/claude/rel/chk2.exe'; R='/home/claude/rel/o'; Z=lambda p:'Z:'+p.replace('/','\\')
run=lambda *a:subprocess.run([W,CLI,*a],capture_output=True).stdout.decode('utf8','replace')
snap=lambda d:{os.path.relpath(os.path.join(a,f).encode('utf8','surrogateescape').decode('latin1'),d.encode().decode('latin1')):open(os.path.join(a,f),'rb').read() for a,_,fs in os.walk(d) for f in fs}
bad=0
def T(m,c,o=''):
    global bad
    if not c: bad+=1; print('문제:',m,o[-1500:])
shutil.rmtree(R,ignore_errors=True); os.makedirs(R+'/d'); print(subprocess.run([W,'/home/claude/rel/mkodd.exe',Z(R+'/d')],capture_output=True).stdout.decode())
print(sorted(os.listdir(R+'/d')))
for keep in ('2','4'):
    s=snap(R+'/d'); o=run('--q='+Z(R+'/q'),'--keep='+keep,Z(R+'/d'),'--move'); print([l for l in o.splitlines() if l.startswith(('files','MOVED','  !','ERR'))]); t=snap(R+'/d'); T('옮긴 뒤 남은 수',len(t)==len(s)//2,o)
    print(' 보관 이름:',sorted(f for a,_,fs in os.walk(R+'/q') for f in fs)); run('--q='+Z(R+'/q'),'--undo'); T('되돌리면 이름까지 그대로',snap(R+'/d')==s and not os.path.exists(R+'/q'),str(set(snap(R+'/d'))^set(s)))
# 이상한 이름의 폴더째
D=R+'/e'; os.makedirs(D+'/폴더.'); os.makedirs(D+'/폴더_'); 
for f in ('폴더.','폴더_'):
    for i in range(3): open(D+'/'+f+'/%d.dat'%i,'wb').write(b'%d'%i*3000)
s=snap(D); o=run('--q='+Z(R+'/q'),Z(D),'--move'); T('끝이 점인 폴더째',o.count('폴더째 같음')==3 and 'MOVED 3 fail 0 skip 0' in o,o); run('--q='+Z(R+'/q'),'--undo'); T('폴더 되돌리기',snap(D)==s)
# 맥: 풀린 자모의 이름과 본문, 부속 파일
D=R+'/m'; os.makedirs(D+'/a'); os.makedirs(D+'/b'); r=random.Random(3); L=['제%d화'%(i//5+1) if i%5==0 else ''.join(r.choice('가나다라검객무림천하강호비급') for _ in range(40))+'.' for i in range(100)]; tx='\n'.join(L)
open(D+'/a/소설 1-20화.txt','wb').write(tx.encode()); open(D+'/b/'+U.normalize('NFD','소설 1-20화')+'.txt','wb').write(U.normalize('NFD',tx).replace('\n','\r').encode())
side=b'\0\5\x16\7\0\2\0\0Mac OS X        '+b'\0'*4000
for d in 'ab':
    for n in ('소설 1-20화.txt','x.txt'): open(D+'/'+d+'/._'+n,'wb').write(side)
    open(D+'/'+d+'/.DS_Store','wb').write(b'\0\0\0\1Bud1'+b'\0'*6000)
F={'그림%d.dat'%i:os.urandom(2000) for i in range(4)}
def zp(p,mac):
    z=zipfile.ZipFile(p,'w')
    for n,b in F.items():
        z.writestr(U.normalize('NFD',n) if mac else n,b)
        if mac: z.writestr('__MACOSX/._'+n,side)
    if mac: z.writestr('.DS_Store',b'x'*100)
    z.close()
zp(D+'/a/윈도우.zip',0); zp(D+'/b/맥.zip',1); o=run(Z(D)); T('맥 부속 파일은 목록에 없음','._' not in o and 'DS_Store' not in o,o); T('맥 자모 본문 같음',o.count('줄바꿈·저장 방식만 다름')==1,o); T('맥 압축 같음','속 파일이 모두 같음' in o,o); T('회차 읽음',o.count('회차 1~20')==2,o)
print('특이한 이름 시험 문제',bad)
