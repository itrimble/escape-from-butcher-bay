import sys,os,time,tempfile,subprocess,signal,re,hashlib
from pathlib import Path
ROOT=Path('/Users/ian/projects/escape-from-butcher-bay')
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/mac')]
import warp_hotkeys as wh
import capture_rt_showcase as cap
run=Path(tempfile.mkdtemp(prefix='efbb-ninth-worker-')); root=wh.prepare_overlay(run,'Pa1_Infirmary'); cap.clone_saves(run/'data')
env=wh.launch_env(root,run/'data'); env['RECOMP_HYBRID_RT']='0'; env['RECOMP_PRESENT_FPS_LOG']='1'; env['RECOMP_THREAD_STACK_LIMIT']='9'
exe=ROOT/'build/EscapeFromButcherBay'; (run/'binary.sha256').write_text(hashlib.sha256(exe.read_bytes()).hexdigest()+'\n')
log=run/'run.log'; print('RUN',run,flush=True)
args=[str(exe), '--level', 'Pa1_Infirmary']
with log.open('wb') as out: proc=subprocess.Popen(args,cwd=root,env=env,stdout=out,stderr=subprocess.STDOUT,start_new_session=True)
try:
    levels=['Pa1_Infirmary','Pa2_Diner','Pa2_Hangar','Pa3_CryoPyramids','Pa3_FinalBattle']
    for i,level in enumerate(levels):
        off=log.stat().st_size if i else 0
        if i: cap.press(root/'hotkeys','warp:'+level)
        deadline=time.monotonic()+(160 if i==0 else 55); next_press=time.monotonic()+20; presses=0; active=False
        while time.monotonic()<deadline and proc.poll() is None:
            txt=log.read_bytes()[off:].decode('latin1','ignore')
            if re.search(r'\[WARP\] active map -> '+re.escape(level)+r'\b',txt,re.I): active=True; break
            if i==0 and time.monotonic()>next_press:
                alltext=log.read_text(errors='ignore')
                if alltext.count('PAD: live "a:500"')>=presses:
                    cap.press(root/'pad','a:500'); presses+=1; next_press=time.monotonic()+4
            time.sleep(.4)
        if not active: print('FAILED active',level,'lldb',proc.poll(),flush=True); break
        off=log.stat().st_size; time.sleep(16)
        txt=log.read_bytes()[off:].decode('latin1','ignore')
        fps=[float(x) for x in re.findall(r'fresh ([0-9.]+) fps',txt)]
        print('LEVEL',level,'fps',fps[-5:],flush=True)
        if len(fps)<2 or any(v<=0 for v in fps[-2:]):
            sample = subprocess.run(['/usr/bin/sample', str(proc.pid), '3', '-file', str(run/'sample.txt')], capture_output=True, text=True, timeout=15)
            (run/'sample-command.txt').write_text(sample.stdout + sample.stderr)
            inspector = '/var/folders/js/1r1swrbn61q0995p6h3c3lr40000gn/T/efbb-heap-stages-8wnnm2af/inspect_heap.py'
            cmd = ['/usr/bin/lldb', '-b', '-o', f'process attach --pid {proc.pid}', '-o', 'command script import '+inspector, '-o', 'inspect_heap', '-o', 'detach']
            info = subprocess.run(cmd, capture_output=True, text=True, timeout=25)
            (run/'heap.lldb.txt').write_text(info.stdout+info.stderr)
            break
finally:
    if proc.poll() is None:
        os.killpg(proc.pid,signal.SIGTERM)
        try: proc.wait(timeout=8)
        except subprocess.TimeoutExpired: os.killpg(proc.pid,signal.SIGKILL); proc.wait()
    print('DONE',run,'lldb',proc.returncode,flush=True)
