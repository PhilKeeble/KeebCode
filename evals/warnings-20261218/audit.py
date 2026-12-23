"""Read history as inert records. Count signals only. Never execute any stored command."""
from pathlib import Path
from collections import Counter
from signals import note
import json

def replay(paths):
    summary=Counter()
    for p in paths:
        events=[]
        categories=set()
        summary['sessions']+=1
        for e in map(json.loads,p.open()):
            if e['type']=='tool_batch': batch=e['calls']
            if e['type']=='user': events.clear()
            if e['type']!='tool_result': continue
            summary['results']+=1
            if e.get('cancelled'):events.clear();continue
            call=batch[e['index']]
            try: args=json.loads(call['arguments'])
            except ValueError: args=call['arguments']
            events.append((call['name'],args,e['text']))
            hint=note(events)
            if hint:
                key=hint.split('.')[0]
                summary[key]+=1
                categories.add(key)
        for key in categories:summary['sessions '+key]+=1
    return dict(summary)

for group in ('library','retrieval','memory-wording','diagnostics'):
    root=Path('/evals')/(group+'-20261218')
    print(group,json.dumps(replay(p for p in root.rglob('*.jsonl') if 'mount' not in p.parts)))
print('long',json.dumps(replay([Path('/author.jsonl')])))
