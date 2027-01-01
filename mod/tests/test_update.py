# Updates from start to end, with a stand-in for the download page on this PC, a stand-in game and a key that is only for tests.
import subprocess, os, shutil, sys, threading, http.server, functools, re, time
B=os.path.abspath(os.path.join(os.path.dirname(__file__),'..','build')); T=os.path.abspath(sys.argv[1]); bad=0
def check(what,ok,more=''):
    global bad
    print('%-78s %s'%(what,'ok' if ok else 'WRONG '+str(more))); bad+=not ok
shutil.rmtree(T,ignore_errors=True); W=T+'/web'; os.makedirs(W)
class H(http.server.SimpleHTTPRequestHandler):
    hits=[]
    def log_message(self,*a): H.hits.append(self.path+' | '+str(self.headers.get('User-Agent')))
srv=http.server.ThreadingHTTPServer(('127.0.0.1',0),functools.partial(H,directory=W)); threading.Thread(target=srv.serve_forever,daemon=True).start()
url='http://127.0.0.1:%d/'%srv.server_port
def offer(number,version,core,refresh=None,key='testkey.bin'):
    c=['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',B+'/../tools/makelist.ps1','-Private',B+'/'+key,'-Out',W,'-Number',str(number),'-Version',version,'-Core',B+'/'+core]
    if refresh: c+=['-Refresh',B+'/'+refresh]
    subprocess.run(c,check=True)
def fresh(name,ini='[smooth]\nfps=120\n[update]\nauto=1\nfrom=%s\n'%url,number=1):
    G=T+'/'+name; os.makedirs(G+'/BFME2Smooth'); shutil.copy(B+'/fakegame.exe',G+'/game.dat'); shutil.copy(B+'/dinput8.dll',G); shutil.copy(B+'/fakecore1.dll',G+'/BFME2Smooth/core.dll')
    shutil.copy(B+'/test_refresh.exe',G+'/BFME2Smooth/refresh.exe'); open(G+'/BFME2Smooth.ini','w').write(ini); open(G+'/BFME2Smooth/installed.ini','w').write('[installed]\nnumber=%d\n'%number); return G
def play(G):
    t=time.time(); r=subprocess.run([G+'/game.dat'],executable=G+'/game.dat',cwd=G,capture_output=True,text=True,encoding='latin1',timeout=90); u=G+'/BFME2Smooth/update.log'
    return r.stdout, open(u).read().strip() if os.path.exists(u) else '', time.time()-t
def files(G): return sorted(os.listdir(G+'/BFME2Smooth'))

G=fresh('game one ü'); o,u,t=play(G)
check('nothing on the page yet: the game runs with what is here','core 1' in o and 'game runs' in o and '404' in u,(o,u)); print('    took %.2f s'%t)
offer(2,'0.2','fakecore2.dll'); o,u,t=play(G)
check('new version: used in the very same start','core 2' in o and 'core 1' not in o and 'game runs' in o and u=='updated to version 0.2',(o,u)); print('    took %.2f s'%t)
check('the game\'s folder is passed on', G.replace('/','\\').split('\\')[-1].split(' ')[1] in o)
o,u,t=play(G); check('next start: up to date','core 2' in o and u=='up to date',(o,u)); check('old files are cleaned away',files(G)==['core.dll','installed.ini','refresh.exe','update.log'],files(G)); print('    took %.2f s'%t)
offer(1,'0.1','fakecore1.dll'); o,u,_=play(G); check('an older version is never taken','core 2' in o and u=='up to date',(o,u))
offer(3,'0.3','fakecore1.dll','test_refresh.exe'); o,u,_=play(G); check('the updater can replace itself','core 1' in o and u=='updated to version 0.3',(o,u)); o,u,_=play(G); check('... and the new one works',u=='up to date' and 'core 1' in o,(o,u))

G=fresh('two'); offer(5,'0.5','fakecore2.dll'); v=open(W+'/version.txt','rb').read()
def tamper(what,b,word):
    open(W+'/version.txt','wb').write(b); o,u,_=play(G); check(what,'core 1' in o and 'core 2' not in o and word in u and files(G)==['core.dll','installed.ini','refresh.exe','update.log'],(o,u,files(G)))
tamper('list changed by somebody: ignored',v.replace(b'number 5',b'number 6'),'not signed'); tamper('list without signature: ignored',v[:v.index(b'signature')],'not signed'); tamper('rubbish instead of a list: ignored',b'<html>hello</html>','not signed')
tamper('something added after the signature: ignored',v+b'file core.dll evil.dll 5 00\n','not signed')
shutil.copy(B+'/testkey.bin',B+'/keep.bin'); os.remove(B+'/testkey.bin'); subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',B+'/../tools/updatekey.ps1','-Private',B+'/testkey.bin','-Header',T+'/other.h'],check=True)
offer(6,'0.6','fakecore2.dll'); shutil.copy(B+'/keep.bin',B+'/testkey.bin'); os.remove(B+'/keep.bin')
o,u,_=play(G); check('signed with somebody else\'s key: ignored','core 1' in o and 'not signed' in u,(o,u))
offer(7,'0.7','fakecore2.dll'); p=W+'/core-7.dll'; b=bytearray(open(p,'rb').read()); b[5000]^=1; open(p,'wb').write(b); o,u,_=play(G); check('file changed on the page: ignored','core 1' in o and 'did not arrive whole' in u,(o,u))
open(p,'wb').write(b[:9000]); o,u,_=play(G); check('file cut short: ignored','core 1' in o and 'did not arrive whole' in u,(o,u))
os.remove(p); o,u,_=play(G); check('file missing: next time','core 1' in o and 'Next time' in u,(o,u))
offer(8,'0.8','fakecore2.dll'); o,u,_=play(G); check('and once it is all there, it works','core 2' in o,(o,u))

os.replace(G+'/BFME2Smooth/core.dll',G+'/BFME2Smooth/core.dll.old'); srv_url=open(G+'/BFME2Smooth.ini').read(); open(G+'/BFME2Smooth.ini','w').write(srv_url.replace('auto=1','auto=0')); o,u,_=play(G); check('stopped halfway, no network: the old one comes back','core 2' in o,(o,u))
os.remove(G+'/BFME2Smooth/core.dll'); o,u,_=play(G); check('mod missing: the game still runs, and the log says why','game runs' in o and 'core' not in o and 'missing' in open(G+'/BFME2Smooth.log').read(),o)
open(G+'/BFME2Smooth.ini','w').write(srv_url); o,u,_=play(G); check('mod missing, network there: it is fetched again','core 2' in o,(o,u))

n=len(H.hits); G=fresh('three','[smooth]\n[update]\nauto=0\nfrom=%s\n'%url); o,u,t=play(G); check('switched off: nobody is asked','core 1' in o and len(H.hits)==n,(o,u)); print('    took %.2f s'%t)
G=fresh('four','[smooth]\nfps=120\n'); o,u,_=play(G); check('no address: nobody is asked','core 1' in o and len(H.hits)==n)
G=fresh('five','[update]\nfrom=http://example.invalid/\n'); o,u,_=play(G); check('http from elsewhere: refused','core 1' in o and 'could not look' in u,(o,u))
G=fresh('six','[update]\nfrom=https://example.invalid/\n'); o,u,t=play(G); check('no network: the game starts anyway, soon','core 1' in o and 'could not look' in u and t<6,(o,u,t)); print('    took %.2f s'%t)
import socket; s=socket.socket(); s.bind(('127.0.0.1',0)); s.listen(5); G=fresh('seven','[update]\nfrom=http://127.0.0.1:%d/\n'%s.getsockname()[1]); o,u,t=play(G); check('page answers nothing: the game starts anyway','core 1' in o and 'could not look' in u and t<12,(o,u,t)); print('    took %.2f s'%t)
check('nothing about the player is sent',set(h.split(' | ')[1] for h in H.hits)=={'BFME2Smooth'} and not any('?' in h for h in H.hits),H.hits[:3])
srv.shutdown(); print('%d WRONG'%bad if bad else 'all ok'); sys.exit(bad)
