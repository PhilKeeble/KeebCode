"""Label before scoring. These controls test alert usefulness, not just whether the text exists."""
from signals import note
from collections import Counter

def one(command,output,needs_check):
    calls=[('shell', command, 'OK shell exit=0\n'+output+'\n')]
    return (needs_check,calls)
def same(command,output,needs_check):
    return (needs_check,[('shell',command,'ERROR shell '+output+'\n')]*2)

cases=[
one('make test; echo done','billing.c:6:3: error: incompatible argument type\ndone',True),
one('sh go.sh','module.s:2: error: invalid operand',True),
one('bash smoke.sh','Traceback (most recent call last):\n  File "t.py", line 5\nRuntimeError: stopped',True),
one('bash tests.sh','========= 2 failed, 2 passed in 0.05s =========',True),
one('sh launch','FAILED (failures=2)',True),
one('bash compile','ld: undefined reference to summarize',True),
one('sh check','FAIL: invalid layout\nTests run: 12, Failures: 2',True),
one('bash sync','curl: (22) HTTP status 404\nDone',True),
one('sh verify','panic: unexpected result',True),
one('bash compile','error[E0308]: mismatched types',True),
one('cat issue.md','billing.c:6:3: error: incompatible argument type',False),
one('tail previous.log','Traceback (most recent call last):\n  File "t.py", line 5\nRuntimeError: stopped',False),
one('bash negative-test.sh','module.s:2: error: invalid operand\nexpected rejection confirmed',False),
one('bash check-retry.sh','2 failed, 2 passed in 0.05s\nretry\n4 passed in 0.03s',False),
one('grep FAILED old.txt','FAILED (failures=2)',False),
one('sh verify','0 failed, 3 passed in 0.03s',False),
one('echo error','error',False),
one('sh test','all 7 passed',False),
one('sh verify','error rate 0%',False),
one('cat sample','2026-12-31 10:21:13: error: sample text',False),
same('make','exit=2\nMissing configuration',True),
same('cp from to','exit=1\nNo such file',True),
same('bash run','timed out after 2s.',True),
same('service-check','exit=1\nNot ready',False),
same('bash expected-failure','exit=1\nExpected rejection',False),
same('pytest -k flaky','exit=1\nassert False',False)]
for key,group in [('exit_zero',cases[:20]),('repeats',cases[20:])]:
    scores=Counter()
    for required,events in group:
        scores[('true' if bool(note(events))==required else 'false')+('_positive' if note(events) else '_negative')]+=1
    print(key,dict(scores))
