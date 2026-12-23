from pathlib import Path
import json, collections, csv
root=Path('/lab')
data=list(map(json.loads,(root/'results/probes.jsonl').read_text().splitlines()))
assert len(data)==70
for e in data:
    if e['mode']=='base':continue
    base=next(b for b in data if b['case']==e['case'] and b['rep']==e['rep'] and b['mode']=='base')
    a=e['payload']
    b=base['payload']
    assert a['messages'][:-1]==b['messages'][:-1]
    assert {k:v for k,v in a.items() if k!='messages'}=={k:v for k,v in b.items() if k!='messages'}
    if e['mode']=='note': assert a['messages'][-1]['content'].startswith(b['messages'][-1]['content']+'\n[KeebCode:')
print('70 payloads verified')
counts=collections.Counter()
for d in csv.DictReader((root/'runs.csv').open()):
    f=root/'sessions'/d['name']/d['file']
    events=list(map(json.loads,f.read_text().splitlines()))
    assert events[-1]['type']=='session_end'
    assert all(e['id']==i for i,e in enumerate(events,1))
    end,=[e for e in events if e['type']=='turn_end']
    assert end['committed']
    for k in ('sent','received'):assert end[k]==int(d[k])
    assert d['verify']=='true' and d['unchanged']=='true'
    mode=d['mode']
    results=[e['text'] for e in events if e['type']=='tool_result']
    assert len(results)==int(d['actions'])
    for r in results:
        if 'PARTIAL ' in r[:16]:
            assert ('The end of the output is missing.' in r)==(mode=='note')
            assert ('bytes omitted. Final ' in r)==(mode=='tail')
            counts[mode]+=1
print('sessions verified, partial events', counts)
