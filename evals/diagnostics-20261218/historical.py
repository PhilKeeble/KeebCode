"""Summarize logged metadata without executing any recorded actions."""
import json,collections,re
counts=collections.Counter()
times=collections.Counter()
files=collections.Counter()
revisions=collections.defaultdict(set)
timed=[]
runs=[]
def kind(text):
    if re.match(r'ERROR shell (?:Shell )?timed out',text): return 'timeout'
    if 'ld returned ' in text: return 'linker'
    if re.search(r'\.(?:cpp|c|hpp|h|cc):\d+.*(?:error:|fatal error:)',text): return 'compile'
    if 'Traceback (most recent call last)' in text: return 'python trace'
    if 'ancelled' in text: return 'cancel'
    if 'o output' in text: return 'empty'
    return 'other'
for e in map(json.loads,open('/author.jsonl')):
    if e['type']=='tool_batch': batch=e['calls']
    if e['type']!='tool_result': continue
    n=e['name']
    text=e['text']
    if n=='shell' and e['success']: n='shell ok'
    elif n=='shell': n=kind(text)
    else: n+=' ok' if e['success'] else ' fail'
    if n=='timeout': timed.append([e['request'],e['elapsed_ms']])
    if n in ('write ok','edit ok'):
        a=json.loads(batch[e['index']]['arguments'])
        p=a['path']
        files[p]+=1
        if 'content' in a: revisions[p].add(a['content'])
    if n=='shell ok' and 'error:' in text: runs.append(e['request'])
    counts[n]+=1
    times[n]+=e['duration_ms']
print(counts,dict(times))
print('timeouts first,third,last',timed[0],timed[2],timed[-1])
print('saved paths',len(files),'top revisions',sorted(files.values(),reverse=True)[:8], 'unique writes',sum(map(len,revisions.values())))
print('success with error string',runs)

import json,re,collections
counts=collections.Counter()
for e in map(json.loads,open('/author.jsonl')):
 if e['type']!='tool_result' or e['name']!='shell':continue
 t=e['text']
 if "error:" not in t:continue
 items=re.findall(r'[^:\n]+\.(?:cpp|cc|c|hpp|h):(\d+):(?:\d+:)?\s*(?:fatal )?error:\s*([^\n]*)',t)
 kinds=[]
 for num,msg in items:
  key=next((w for w in ['not declared','not a member','no match','no matching','expected','redefinition','cannot convert','invalid conversion','ambiguous','too few','too many','no such file','has no member','conflicting','incomplete','undefined','narrowing'] if w in msg.lower()),"other")
  kinds.append(key)
 if kinds:counts.update(kinds)
 print(e['request'],e['success'],len(items),set(kinds),'link' if 'ld returned ' in t else '')
print(counts)
