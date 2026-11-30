import os,sys,json,subprocess,threading,time,re
from pathlib import Path
ROOT=Path('/Users/ian/projects/escape-from-butcher-bay'); sys.path.insert(0,str(ROOT/'tools/mac'))
import rt_level_sweep as sweep
source=Path('/var/folders/js/1r1swrbn61q0995p6h3c3lr40000gn/T/efbb-rt-session-gcz26ebd/data')
original_env=sweep.env_for
def env_for(*args,**kwargs):
    env=original_env(*args,**kwargs); env['RECOMP_RT_DIAG_PRESERVE_DEPTH']='1'; return env
def clone(dst): subprocess.run(['/bin/cp','-c','-R',str(source),str(dst)],check=True)
sweep.env_for=env_for;sweep.cap.clone_saves=clone
os.environ.pop('EFBB_RT_TRACE_DIAG',None)
original_popen=subprocess.Popen
workers=[]
def monitored_popen(args,*pa,**kw):
    proc=original_popen(args,*pa,**kw)
    if str(args[0]) == str(sweep.wh.BIN):
        root=Path(kw['cwd']); log=root.parent/'run.log'
        def watch():
            sampled=False
            while proc.poll() is None and not sampled:
                data=log.read_text(errors='ignore')
                start=data.rfind('[WARP] active map -> Pa2_Diner')
                vals=re.findall(r'fresh ([0-9.]+) fps',data[start:]) if start>=0 else []
                if len(vals)>=3 and all(float(v)==0 for v in vals[-3:]):
                    output=root.parent/'stall.sample.txt'
                    try:
                        completed=subprocess.run(['/usr/bin/sample',str(proc.pid),'3','-file',str(output)],capture_output=True,text=True,timeout=15)
                        (root.parent/'stall.sample.command.txt').write_text(completed.stdout+completed.stderr)
                        print('SAMPLE',completed.returncode,output,flush=True)
                    except Exception as exc: print('SAMPLE_ERROR',repr(exc),flush=True)
                    sampled=True
                time.sleep(0.5)
        t=threading.Thread(target=watch,daemon=True);t.start();workers.append(t)
    return proc
sweep.subprocess.Popen=monitored_popen
results=[]
for rec in sweep.capture_session(['Pa2_Diner'],60,pre_capture_pad='lup:4000'):
    if rec['capture_ready']: rec['frames']=sweep.frame_stats(Path(rec['snaps']))
    results.append(rec)
    target=ROOT/'pipeline/rt-session-capture-20261128/rt-diner-watchdog-20261128.json'
    with target.open('x') as f: json.dump(rec,f,indent=2);f.write('\n')
    print('RESULT',rec['level'],'ready',rec['capture_ready'],'note',rec['note'],'run',rec['run'],flush=True)
for t in workers: t.join(timeout=10)
sys.exit(0 if results and results[0]['capture_ready'] else 1)
