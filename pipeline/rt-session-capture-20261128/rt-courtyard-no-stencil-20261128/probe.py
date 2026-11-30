import os,sys,json,subprocess
from pathlib import Path
ROOT=Path('/Users/ian/projects/escape-from-butcher-bay'); sys.path.insert(0,str(ROOT/'tools/mac'))
import rt_level_sweep as sweep
source=Path('/var/folders/js/1r1swrbn61q0995p6h3c3lr40000gn/T/efbb-rt-session-gcz26ebd/data')
orig=sweep.env_for
def env_for(*args,**kwargs):
    env=orig(*args,**kwargs); env['RECOMP_RT_DIAG_PRESERVE_DEPTH']='1'; env['RECOMP_NV2A_DIAG_NO_STENCIL']='1'; return env
def clone(dst):
    subprocess.run(['/bin/cp','-c','-R',str(source),str(dst)],check=True)
sweep.env_for=env_for; sweep.cap.clone_saves=clone
os.environ.pop('EFBB_RT_TRACE_DIAG',None)
for rec in sweep.capture_session(['Pa2_Courtyard'],60,pre_capture_pad='lup:4000'):
    if rec['capture_ready']:
        frames=sweep.frame_stats(Path(rec['snaps']))
        rec['frames']=frames
        rec['trace_mode']=0
    target=ROOT/'pipeline/rt-session-capture-20261128/rt-courtyard-no-stencil-20261128.json'
    with target.open('x') as f: json.dump(rec,f,indent=2); f.write('\n')
    print('RESULT',rec['level'],'ready',rec['capture_ready'],'run',rec['run'],'classes',[x.get('classification_counts') for x in rec.get('frames',[])],flush=True)
