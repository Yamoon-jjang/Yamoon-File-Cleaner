import os,sys,subprocess,random,time,shutil,hashlib
from gen import *
seed=int(sys.argv[1]); N=int(sys.argv[2]); P='/home/claude/wp2/drive_c'; A=P+'/app2'; W='/home/claude/t/w.sh'; os.environ['DISPLAY']=':7'; r=random.Random(seed)
sh=lambda *a:subprocess.run(a,capture_output=True,text=True).stdout
subprocess.run('pkill -f ui_chk.exe; sleep 1',shell=True); 
for d in (A,P+'/mk'): shutil.rmtree(d,ignore_errors=True)
os.makedirs(A); shutil.copy('ui_chk.exe',A); os.makedirs(P+'/mk')
for k in range(4): make(P+'/mk/묶음%d'%k,seed*10+k)
files=lambda *D:sorted(hashlib.md5(open(os.path.join(a,f),'rb').read()).hexdigest() for d in D for a,_,fs in os.walk(d) for f in fs if f not in('옮긴 기록.tsv','desktop.ini','이 폴더는 무엇인가요.txt'))
s0=files(P+'/mk'); T0=sorted(os.path.join(a,f) for a,_,fs in os.walk(P+'/mk') for f in fs)
def start():
    subprocess.Popen([W,'C:\\app2\\ui_chk.exe']+(['C:\\mk\\묶음%d'%k for k in range(4)] if start.first else []),stdout=subprocess.DEVNULL,stderr=open('ui_err.txt','a'),start_new_session=True); start.first=False; time.sleep(6)
    i=sh('xdotool','search','--name','야문 파일 정리기').split(); 
    if i: sh('xdotool','windowmove',i[-1],'0','0','windowsize',i[-1],'1380','860')
start.first=True; open('ui_err.txt','w').close(); start(); info=[]
alive=lambda:subprocess.run(['pgrep','-f','app2.ui_chk.exe'],capture_output=True).returncode==0
bad=0
for b in range(N):
    a=[]
    for _ in range(25):
        k=r.random()
        if k<.30: a+=['mousemove',str(r.randint(20,1000)),str(r.randint(150,800)),'click','1']      # 목록
        elif k<.42: a+=['mousemove',str(r.randint(10,60)),str(r.randint(160,800)),'click','1']       # 네모칸
        elif k<.60: a+=['mousemove',str(r.randint(200,1375)),str(r.choice([26,26,62,62,120,831,831])),'click','1','sleep','0.05']
        elif k<.68: a+=['mousemove',str(r.randint(20,1370)),str(r.randint(100,800)),'click',r.choice(['4','5','4','5','3'])]
        elif k<.90: a+=['key',r.choice(['Down','Up','Next','Prior','Home','End','space','space','F5','Escape','Escape','Return','Tab','ctrl+z','Down','Return'])]
        elif k<.93: a+=['mousemove',str(r.randint(1000,1040)),'400','mousedown','1','mousemove',str(r.randint(300,1300)),'400','mouseup','1']
        elif k<.96: a+=['key',r.choice('abc12')]
        else: a+=['sleep','0.3']
    sh('xdotool',*a); sh('xdotool','key','Escape','key','Escape')
    if b%8==7: subprocess.run("pkill -f 'notepad|winefile|explorer.exe /|iexplore|wordpad'",shell=True); 
    if not alive():
        e=open('ui_err.txt').read()[-1500:]; crash='BadWindow' not in e and 'X Error' not in e and ('exception' in e.lower() or 'assert' in e.lower() or 'Error' in e)
        if crash: bad+=1; print('죽음 batch',b,e[:1500]); 
        else: info.append('닫힘%d'%b)
        open('ui_err.txt','w').close(); start()
    if b%20==0: g=sh(W,'Z:\\home\\claude\\rel\\gdi.exe').strip(); info.append(g); 
time.sleep(1); sh('xdotool','key','Escape','key','Escape','key','Escape'); time.sleep(3); info.append(sh(W,'Z:\\home\\claude\\rel\\gdi.exe').strip()); print('\n'.join(info))
sh('import','-window','root','mk%d.png'%seed)
q=[P+'/mk',A+'/야문 파일 정리기 - 옮긴 중복 파일']; s1=files(*q); print('내용 보존',s0==s1,len(s0),len(s1),'원래 자리',len(files(q[0])),'죽음',bad); subprocess.run('pkill -f ui_chk.exe',shell=True)
