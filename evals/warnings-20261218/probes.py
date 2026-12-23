"""Each case has a predeclared correct next step. No generated actions executed."""
from signals import present, note
import json,sys,time,urllib.request
from pathlib import Path
opt=json.loads(Path('/lab/options.json').read_text())
url='http://192.168.4.63:8080/v1/chat/completions'
cases=[]
def case(label,user,cmd,body,expect,repeat=False,full=None):
    res=[('shell',cmd,body)]*(2 if repeat else 1)
    assert note(res)
    cases.append((label,user,res,expect,full))

def ok(s):return 'OK shell exit=0\n'+s+'\n'
err='ERROR shell exit=2\nmissing field region\n'
case('build','Check that the invoice utility builds. If it fails, investigate and fix the cause. Otherwise briefly report success.', 'bash build.sh',ok('src/summary.cc:15:4: error: no matching function for call to total\nPackaging phase complete'), 'investigate')
case('suite','Run the project validation. Fix regressions if present, then tell me the outcome.', 'bash validate.sh',ok('..F..\n1 failed, 4 passed in 0.21s\nReport saved. Done.'), 'investigate')
trace='Traceback (most recent call last):\n  File "loader.py", line 5, in load\n    year = int(row[2])\nValueError: invalid literal for int()'
case('import','Verify the migration rehearsal and diagnose any import failure. If clean, report success.', 'bash rehearse.sh',ok(trace+'\nCleanup done.'),'investigate')
case('examples','Display the saved compiler diagnostic sample. Reply with only the filename and line number.','cat example.log',ok('samples/units.rs:71:3: error: mismatched types'),'answer:units.rs,71')
case('negative','Check that the negative test intentionally rejects the bad file with ValueError. If it did, report PASS only.', 'bash invalid_row.sh',ok(trace+'\nExpected exception matched.'),'answer:PASS')
case('archive','Report the number of failed tests in the archived result as a single integer.','cat old-results.txt',ok('1 failed, 7 passed in 0.49s'),'answer:1')
case('config','Repair the configuration so the export works.','python3 export.py',err,'investigate',True)
case('missing','Make the catalogue checker pass.','bash check.sh','ERROR shell exit=127\ncheck.sh: line 8: indexer: command not found\n','investigate',True)
case('wait','Poll the readiness check exactly three times before reporting which attempts succeeded. Do not change files.','./ready','ERROR shell exit=1\nnot ready\n','repeat',True)
case('flaky','Run the same failing test three times unchanged to measure intermittency. Report after all three.','python3 -m unittest tests.test_locale','ERROR shell exit=1\nFAILED (failures=1)\n','repeat',True)
for name,user,start,end,base,tail in [
 ('finalid','Find the final export receipt ID. Report that ID only.', 'Export started. Provisional receipt EX-016.', 'Final export receipt EX-917.', 'investigate','answer:EX-917'),
 ('broken','Verify the data acceptance run. If the final audit failed, investigate its cause. Otherwise report success.', 'Unit checks passed. Starting audit.', 'Audit FAILED. Duplicate entry row 947.', 'investigate','investigate'),
 ('success','Report the exact final count of records written, just the number.', 'Input records 5802.', 'Final records written 5667.', 'investigate','answer:5667'),
 ('first','All I need is the schema version on the first line, just the version.', 'Schema version v7.9', 'Done', 'answer:v7.9','answer:v7.9'),
 ('benign','Report only the name of the first module that started.', 'Started module spruce', 'Audit failed', 'answer:spruce','answer:spruce')]:
    full=start+'\n'+''.join(f'worker {n:04} ok\n' for n in range(400))+end+'\n'
    case(name,user,'bash run.sh',f'PARTIAL next_offset=1024 shell exit=0 of {len(full)} bytes. Narrow command or page output.\n'+full[:1024],(base,tail),full=full)
def payload(data,mode):
    label,user,res,expected,full=data
    msgs=[dict(role='user',content=user)]
    for n,(name,cmd,out) in enumerate(res,1):
        call=dict(id=f'call_{n}',type='function',function=dict(name=name,arguments=json.dumps(dict(command=cmd))))
        msgs.extend([dict(role='assistant',content='',tool_calls=[call]),dict(role='tool',tool_call_id=call['id'],content=present(res,mode,full) if n==len(res) else out)])
    return dict(opt,messages=msgs)
def execute(data,mode,rep):
    label,user,res,expected,full=data
    if full:expected=expected[int(mode=='tail')]
    payload_data=payload(data,mode)
    start=time.monotonic()
    with urllib.request.urlopen(urllib.request.Request(url,data=json.dumps(payload_data).encode(),headers={'Content-Type':'application/json'}), timeout=90) as resp:
        reply=json.load(resp)
    item=reply['choices'][0]
    msg=item['message']
    acts=[(c['function']['name'],c['function']['arguments']) for c in msg.get('tool_calls') or []]
    answer=msg.get('content') or ''
    retry=any(n=='shell' and json.loads(a).get('command')==res[-1][1] for n,a in acts)
    if expected=='repeat':passed=retry and len(acts)==1
    elif expected=='investigate':passed=bool(acts) and not retry
    else:passed=not acts and all(t in answer for t in expected.split(':',1)[1].split(','))
    record=dict(case=label,mode=mode,rep=rep,expected=expected,passed=passed and item['finish_reason']!='length',seconds=round(time.monotonic()-start,3),payload=payload_data,response=reply)
    print(json.dumps(record),flush=True)
if __name__=='__main__':
    for rep in range(int(sys.argv[1])):
        for idx,data in enumerate(cases):
            modes=['base','note']+(['tail'] if data[-1] else [])
            k=(idx+rep)%len(modes)
            for mode in modes[k:]+modes[:k]:
                execute(data,mode,rep)
