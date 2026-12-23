import json,pathlib,subprocess,time,os,sys,tempfile,statistics
from pathlib import Path
elapsed=[]
for f in sorted(Path('/cases').glob('*/*.jsonl')):
    case=f.parent.name.split('-')[0]
    if case not in ['cpp','headers','ledger','mixed','windows','cmake']:continue
    with tempfile.TemporaryDirectory() as folder:
        os.chdir(folder)
        sys.argv=['driver',case]
        src=Path('/driver.py').read_text()
        exec(src[src.index('case = sys.argv[1]'):src.index("Path('check.sh').write_text")].replace("assert Path.cwd() == Path('/workspace') and not list(Path('/history').glob('*.jsonl'))",""),globals())
        for e in map(json.loads,open(f)):
            if e['type']!='tool_batch':continue
            for c in e['calls']:
                if c['name'] not in ('write','edit'):continue
                a=json.loads(c['arguments'])
                p=Path(a['path'])
                if p.suffix!='.cpp':continue
                assert not p.is_absolute() and len(p.parts)==1 and p.exists()
                p.write_text(a['content'] if 'content' in a else p.read_text().replace(a['old'],a['new']))
                flags={'windows':['--target=x86_64-w64-mingw32'],'cmake':['-DSTEP=5'],'headers':['-Iinc']}.get(case,[])
                start=time.monotonic()
                probe=subprocess.run(['clang-tidy','-checks=-*,bugprone-infinite-loop',str(p),'--','-std=c++20',*flags],capture_output=True,text=True,timeout=20)
                dt=round(time.monotonic()-start,3)
                elapsed.append(dt)
                print(f.parent.name,probe.returncode,dt,probe.stdout.count('[bugprone-infinite-loop]'),flush=True)
print('median',statistics.median(elapsed))
