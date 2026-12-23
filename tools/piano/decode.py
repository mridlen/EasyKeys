import subprocess,sys; from common import *
D=sys.argv[1]; N=dict(zip(['A','C','Ds','Fs'],[9,0,3,6]))
for k in KEYS:
    nm={v:n for n,v in N.items()}[k%12]+str(k//12-1)
    for l in VEL:
        r=subprocess.run(['ffmpeg','-v','error','-i',f'{D}/{nm}v{l}.flac','-f','s16le','-ac','2','-ar','48000','-'],capture_output=True).stdout
        np.save(f'{P}/ref/{k}_{l}.npy',np.frombuffer(r,'<i2').reshape(-1,2))
