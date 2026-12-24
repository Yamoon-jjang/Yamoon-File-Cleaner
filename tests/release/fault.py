# 고장 상황
import os,subprocess,shutil,random,struct,time
from gen import *
W='/home/claude/t/w.sh'; CLI='/home/claude/rel/chk2.exe'; R='/home/claude/rel/f'; Z=lambda p:'Z:'+p.replace('/','\\')
def run(*a,t=120):
    p=subprocess.run([W,CLI,*a],capture_output=True,timeout=t); return p.returncode,p.stdout.decode('utf8','replace')
n=bad=0
def T(m,c,o=''):
    global n,bad; n+=1
    if not c: bad+=1; print('문제:',m,o[-500:],flush=True)
shutil.rmtree(R,ignore_errors=True); os.makedirs(R+'/d/a'); os.makedirs(R+'/d/b'); os.makedirs(R+'/c')
for i in range(30): b=os.urandom(3000); open(R+'/d/a/%d.bin'%i,'wb').write(b); open(R+'/d/b/x%d.bin'%i,'wb').write(b)
D=Z(R+'/d'); Q='--q='+Z(R+'/q')
rc,full=run('--last='+Z(R+'/l'),'--data='+Z(R+'/c'),D); T('기준',rc==0,full); last=open(R+'/l','rb').read()
r=random.Random(1)   # 지난 결과 파일이 깨진 경우
for k in range(150):
    b=bytearray(last); m=r.random()
    if m<.3: b=b[:r.randrange(len(b))]
    elif m<.9:
        for _ in range(r.randint(1,12)): b[r.randrange(len(b))]=r.randrange(256)
    else: b=bytearray(r.randbytes(500)); b[:8]=last[:8]
    open(R+'/l2','wb').write(b); rc,o=run('--last='+Z(R+'/l2')); T('깨진 지난 결과 %d'%k,rc in(0,3),str(rc)+o)
b=os.urandom(2000000); open(R+'/d/a/big.bin','wb').write(b); open(R+'/d/b/big2.bin','wb').write(b)
for p in range(3):
    im=img(r); im.save(R+'/d/a/p%d.png'%p); im.save(R+'/d/b/p%d.bmp'%p)
rc,full=run('--data='+Z(R+'/c'),D); cf=R+'/c/YamoonFileCleaner.cache'; T('기억 파일 생김',os.path.exists(cf)); C=open(cf,'rb').read()
for k in range(80):   # 기억 파일이 깨진 경우: 죽지 않고, 틀린 기억으로 옮기지 않음
    b=bytearray(C); m=r.random()
    if m<.3: b=b[:r.randrange(len(b))]
    else:
        for _ in range(r.randint(1,200)): b[r.randrange(8 if m<.9 else 0,len(b))]=r.randrange(256)
    open(cf,'wb').write(b); rc,o=run('--data='+Z(R+'/c'),D); T('깨진 기억 파일 %d'%k,rc==0,str(rc)+o)
os.remove(cf)
# 보관 폴더 자리에 파일이 있음
open(R+'/q','w').write('x'); s=len(os.listdir(R+'/d/a'))+len(os.listdir(R+'/d/b')); rc,o=run(Q,D,'--move'); T('보관 폴더를 못 만들 때 아무것도 안 옮김','MOVED 0' in o and len(os.listdir(R+'/d/a'))+len(os.listdir(R+'/d/b'))==s,o); T('까닭을 한 번만 알림',o.count('보관 폴더를 만들 수 없')<=2,o); os.remove(R+'/q')
# 공간 부족 (작은 디스크)
os.makedirs(R+'/small'); T('작은 디스크',subprocess.run(['mount','-t','tmpfs','-o','size=1200k','tmpfs',R+'/small']).returncode==0)
rc,o=run('--q='+Z(R+'/small/q'),D,'--move'); L=os.listdir(R+'/d/a')+os.listdir(R+'/d/b'); T('공간 부족: 죽지 않음',rc==0,o); print(' 공간 부족 결과:',[l for l in o.splitlines() if l.startswith(('MOVED','  !'))][:3]); 
rc,u=run('--q='+Z(R+'/small/q'),'--undo'); T('공간 부족 뒤 되돌리기',len(os.listdir(R+'/d/a'))+len(os.listdir(R+'/d/b'))==s,u); subprocess.run(['umount',R+'/small'])
# 기록 파일이 망가짐·섞임
rc,o=run(Q,D,'--move'); ses=[d for d in os.listdir(R+'/q') if os.path.isdir(R+'/q/'+d)][0]; lg=R+'/q/'+ses+'/옮긴 기록.tsv'; g=open(lg,'rb').read(); ls=g.split(b'\r\n')
open(lg,'wb').write(b'\r\n'.join(ls[:3]+[b'garbage',b'\t\t',b'a\tb',b'\xff\xfe\t\x00\t9']+ls[3:-1])+b'\r\nZ:\\cut'); rc,u=run(Q,'--undo'); T('망가진 줄이 있는 기록으로 되돌리기',rc==0 and len(os.listdir(R+'/d/a'))+len(os.listdir(R+'/d/b'))==s,u)
# 읽을 수 없는 폴더·사라지는 폴더
rc,o=run(Z(R+'/없는폴더')); T('없는 폴더',rc==0 and 'files 0' in o,o); rc,o=run(Z(R+'/없는폴더'),D); T('없는 폴더와 함께',rc==0 and 'GROUP' in o,o)
# 겹치는 폴더, 같은 폴더 두 번, 뒤에 \ 붙음, 대소문자
rc,o=run(D,D+'\\',D+'\\a',D.upper()); T('같은 폴더 겹쳐 넣기',o.count('0.bin')==rc*0+full.count('0.bin') or o.count(' EXACT')==full.count(' EXACT'),o[:600])
print('고장 시험',n,'문제',bad)
