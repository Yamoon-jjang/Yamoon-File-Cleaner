import sys,os,shutil,random,subprocess,hashlib,time
from gen import *
W='/home/claude/t/w.sh'; CLI='/home/claude/rel/chk2.exe'; R='/home/claude/rel/d%s'%sys.argv[3]
def run(*a):
    p=subprocess.run([W,CLI,*a],capture_output=True); return p.returncode,p.stdout.decode('utf8','replace')
def snap(d): return {os.path.relpath(os.path.join(a,f),d):(hashlib.md5(open(os.path.join(a,f),'rb').read()).hexdigest(),int(os.stat(os.path.join(a,f)).st_mtime)) for a,_,fs in os.walk(d) for f in fs}
Z=lambda p:'Z:'+p.replace('/','\\')
bad=0; mv=0; kinds={}
for seed in range(int(sys.argv[1]),int(sys.argv[2])):
    shutil.rmtree(R,ignore_errors=True); os.makedirs(R); meta=make(R+'/data',seed); r=random.Random(seed*7); s0=snap(R+'/data')
    args=['--q='+Z(R+'/보관'),'--near=%d'%r.randint(0,3),'--keep=%d'%r.randint(0,4)]
    if r.random()<.5: os.makedirs(R+'/c'); args.append('--data='+Z(R+'/c'))
    subs=[d for d in os.listdir(R+'/data') if os.path.isdir(R+'/data/'+d)]; prot=None
    if subs and r.random()<.3: prot=r.choice(subs); args+=['--protect',Z(R+'/data/'+prot)]
    if r.random()<.25: args.append('--stop=%d,%d'%(r.randint(3,5),r.randint(0,30)))
    if r.random()<.25: args.append('--mstop=%d'%r.randint(1,300000))
    rc,o=run(*args,Z(R+'/data'),'--move')
    def fail(m):
        global bad; bad+=1; print('문제 seed',seed,m,flush=True)
    if rc not in(0,2): fail('비정상 종료 %d %s'%(rc,o[-200:])); continue
    s1=snap(R+'/data'); moved=set(s0)-set(s1); mv+=len(moved)
    for p in s1:
        if s0.get(p)!=s1[p]: fail('남은 파일이 달라짐 '+p)
    left={}; [left.setdefault(v[0],p) for p,v in s1.items()]
    LT=[core(meta[p][1]) for p in s1 if meta[p][0]=='text']; LI={}; 
    for p in s1:
        if meta[p][0]=='img': LI.setdefault(meta[p][1],set()).add(meta[p][2])
    for p in moved:
        m=meta[p]; why=None
        if prot and p.startswith(prot+'/'): fail('보호 폴더에서 옮김 '+p)
        if s0[p][0] in left: why='똑같음'
        elif m[0]=='text' and any(core(m[1]) in t for t in LT): why='글 포함'
        elif m[0]=='img' and m[1] in LI and (not m[2] or m[2] in LI[m[1]]): why='그림 같음'
        elif m[0]=='zip' and any(meta[q][0]=='zip' and set(m[1])<=set(meta[q][1]) for q in s1): why='압축 포함'
        kinds[why]=kinds.get(why,0)+1
        if not why:
            near=[q for q in s1 if meta[q][0]==m[0]]; ln=[l for l in o.splitlines() if l.startswith(' [x]') and p.split('/')[-1] in l]; fail('같은 내용이 남지 않음 '+p+' | '+' / '.join(ln)[:300])
    q=snap(R+'/보관') if os.path.isdir(R+'/보관') else {}
    if sorted(v[0] for v in s0.values())!=sorted([v[0] for v in s1.values()]+[v[0] for k,v in q.items() if not k.endswith(('옮긴 기록.tsv','desktop.ini','이 폴더는 무엇인가요.txt'))]): fail('파일이 사라졌거나 늘어남')
    if moved:
        run('--undo','--q='+Z(R+'/보관'))
        if snap(R+'/data')!=s0: fail('되돌린 뒤 처음과 다름')
        if os.path.exists(R+'/보관'): fail('되돌린 뒤 보관 폴더가 남음 '+str(os.listdir(R+'/보관')))
print('끝',sys.argv[1:],'옮긴 파일',mv,kinds,'문제',bad)
