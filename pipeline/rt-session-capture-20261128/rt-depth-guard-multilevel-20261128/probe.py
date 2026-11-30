import os,sys,json,subprocess
from pathlib import Path
ROOT=Path('/Users/ian/projects/escape-from-butcher-bay'); sys.path.insert(0,str(ROOT/'tools/mac'))
import rt_level_sweep as sweep
source=Path('/var/folders/js/1r1swrbn61q0995p6h3c3lr40000gn/T/efbb-rt-session-gcz26ebd/data')
orig=sweep.env_for
def env_for(*args,**kwargs):
    env=orig(*args,**kwargs); env['RECOMP_RT_DIAG_PRESERVE_DEPTH']='1'; return env
def clone(dst): subprocess.run(['/bin/cp','-c','-R',str(source),str(dst)],check=True)
sweep.env_for=env_for; sweep.cap.clone_saves=clone
os.environ['EFBB_RT_TRACE_DIAG']='1'
target=ROOT/'pipeline/rt-session-capture-20261128/rt-depth-guard-multilevel-20261128.json'
with target.open('x') as f: json.dump([],f)
rows=[]
for rec in sweep.capture_session(['Pa1_Infirmary','Pa3_FinalBattle'],60):
    if rec['capture_ready']:
        rec['frames']=sweep.frame_stats(Path(rec['snaps']),trace_mode=1)
        rec['trace_mode']=1
    rows.append(rec)
    target.write_text(json.dumps(rows,indent=2)+'\n')
    print('RESULT',rec['level'],'ready',rec['capture_ready'],'run',rec['run'],'classes',[x.get('classification_counts') for x in rec.get('frames',[])],flush=True)
