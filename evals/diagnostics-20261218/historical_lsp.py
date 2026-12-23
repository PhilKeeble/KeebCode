"""Passive, offline comparison. Parse source as text, never run log commands or build targets."""
import collections, json, pathlib, re, subprocess, sys
from pathlib import Path

root=Path('/workspace')
assert Path.cwd() == root and not any(root.iterdir())
known={}
headers=set()
def check(p, includes):
    proc=subprocess.Popen(['/usr/bin/clangd','-j=2','--enable-config=false','--background-index=false','--log=error'],
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
    def send(method,params,**kw):
        s=json.dumps(dict(jsonrpc="2.0",method=method,params=params,**kw)).encode()
        proc.stdin.write(('Content-Length: %d\r\n\r\n'%len(s)).encode()+s)
        proc.stdin.flush()
    def receive():
        length=0
        while True:
            line=proc.stdout.readline()
            assert line
            if not line.strip():break
            if line.startswith(b'Content-Length:'): length=int(line.split(b':')[1])
        return json.loads(proc.stdout.read(length))
    try:
        flags=['-std=c++20']
        if includes: flags+=['-I'+str(h) for h in sorted(headers|{root})]
        send('initialize',dict(processId=None,rootUri=root.as_uri(),capabilities={},initializationOptions=dict(fallbackFlags=flags)),id=1)
        while receive().get('id')!=1:pass
        send('initialized',{})
        send('textDocument/didOpen',dict(textDocument=dict(uri=p.as_uri(),languageId='cpp',text=p.read_text(),version=1)))
        while True:
            msg=receive()
            if msg.get('method')=='textDocument/publishDiagnostics' and msg['params']['uri']==p.as_uri():
                return [d for d in msg['params']['diagnostics'] if d.get('severity')==1]
    finally:
        proc.kill()
        proc.wait()

print('request expected matched diagnostics missing_include',flush=True)
for e in map(json.loads,open('/author.jsonl')):
    if e['type']=='tool_batch': batch=e['calls']
    if e['type']!='tool_result':continue
    if e['name'] in ('write','edit') and e['success']:
        a=json.loads(batch[e['index']]['arguments'])
        path=Path(a['path'])
        if path.is_relative_to('/tmp'):path=Path('scratch')/path.relative_to('/tmp')
        if not re.fullmatch(r'(?:[a-zA-Z0-9_-]+/)*[a-zA-Z0-9_.-]+\.(?:cpp|hpp|h|cc)',str(path)): continue
        path=root/path
        if path.suffix in ('.hpp','.h'):headers.add(path.parent)
        if 'content' in a:content=a['content']
        elif path.is_file() and path.read_text().count(a['old'])==1: content=path.read_text().replace(a['old'],a['new'])
        else:
            known.pop(path.name,None)
            continue
        path.parent.mkdir(exist_ok=True,parents=True)
        path.write_text(content)
        known[path.name]=path
    elif e['name']=='shell':
        matches=collections.defaultdict(set)
        for name,n in re.findall(r'([a-zA-Z0-9._+-]+\.(?:cpp|cc|c|hpp|h)):(\d+):(?:\d+:)?\s*(?:fatal )?error:',e['text']):
            matches[name].add(int(n))
        for name,target in matches.items():
            if name not in known:
                print(e['request'],len(target),'na',flush=True)
                continue
            data=check(known[name],sys.argv[1]=='headers')
            reported=set(d['range']['start']['line']+1 for d in data)
            print(e['request'],len(target),len(target & reported),len(data),sum('file not found' in d['message'] for d in data),flush=True)
