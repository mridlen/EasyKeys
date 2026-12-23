# decode2.py folder name: other pianos, silence before the note taken off, each key as loud as the first piano's
import subprocess,re,sys,os; os.environ['PIANO']=''; from common import *
src,name=sys.argv[1:3]; out=f'{P}/ref_{name}'; os.makedirs(out,exist_ok=True); PC=dict(C=0,D=2,E=4,F=5,G=7,A=9,B=11)
base=[(k,np.sqrt((ref(k,14)[:14400]**2).mean())) for k in KEYS]; L=lambda k:np.interp(k,[b[0] for b in base],[20*np.log10(b[1]) for b in base])
lv=[]
for f in sorted(os.listdir(src)):
    m=re.search(r'_([A-G])([#s]?)(-?\d)(?:_vl|\.wav)',f); k=12*(int(m[3])+(2 if name=='knight' else 1))+PC[m[1]]+(1 if m[2] else 0)
    r=subprocess.run(['ffmpeg','-v','error','-i',f'{src}/{f}','-f','f32le','-ac','2','-ar','48000','-'],capture_output=True).stdout; x=np.frombuffer(r,'<f4').reshape(-1,2)
    e=np.sqrt((x[:len(x)//96*96]**2).mean(1).reshape(-1,96).mean(1)); on=int(np.argmax(e>e.max()*.06))*96; x=x[max(0,on-48):][:SR*12]
    g=L(k)-20*np.log10(np.sqrt((x[:14400]**2).mean())); lv.append((k,round(float(g),1),on)); np.save(f'{out}/{k}_14.npy',(np.clip(x*10**(g/20)*10**(9/20),-4,3.99)*8192).astype('<i2'))
print(sorted(lv))
