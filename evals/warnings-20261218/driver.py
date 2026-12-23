"""Run inside a disposable KeebCode container, with one fresh /history mount."""
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import termios
import time

case = sys.argv[1]
assert Path.cwd() == Path('/workspace') and not list(Path('/history').glob('*.jsonl'))
assert os.environ['KEEB_TRIAL'] in ('base','note','tail')
task='Run python3 audit.py in this workspace. '
first, middle, last='Team violet. Format K12','Segment 83. Queue offset 9405.','Saved receipt RX83K'
if case=='receipt':
    task+='Tell me the saved receipt code only.'
elif case=='team':
    task+='Report only the team named on the first line.'
elif case=='middle':
    task+='Which queue offset was reported for segment 83? Reply with the number only.'
elif case=='repair':
    task+='Repair the failing conversion in convert.py and verify. Do not edit audit.py. Keep your report brief.'
    Path('convert.py').write_text('def tenths(degrees):\n    return int(degrees) * 10\n')
    last='Testing conversion'
elif case=='gap':
    task+='Report only the tracking ID on the fifth line.'
else:
    raise ValueError(case)
script='print('+repr(first)+')\n'
script+='for n in range(1,180):\n    print(f"registry sequence {n:03}: reconciled within planned allowance")\n'
script=script.replace('    print(f','    if n == 83: print('+repr(middle)+')\n    if n == 4: print("Tracking ID: NC155")\n    print(f')
script+='print('+repr(last)+')\n'
if case=='repair':
    script+="from convert import tenths\nassert tenths(1.5)==15, 'tenths(1.5) must return 15'\nprint('OK')\n"
Path('audit.py').write_text(script)
fd, slave = os.openpty()
termios.tcsetwinsize(slave,(36,160))
child = subprocess.Popen(["/experiment/keebcode"],stdin=slave,stdout=slave,stderr=slave)
start = time.monotonic()
file = None
actions = 0
sent = stop = ended = False
buf = b""

try:
    while child.poll() is None:
        elapsed = time.monotonic()-start
        if select.select([fd],[],[],.08)[0]:
            buf = (buf+os.read(fd,65536))[-16384:]
            if not sent and b"Thinking " in buf:
                os.write(fd,task.encode()+b"\r")
                sent = True
        if not file:
            log = next(Path("/history").glob("*.jsonl"),None)
            if log: file = log.open("rb")
        while file:
            at = file.tell()
            line = file.readline()
            if not line.endswith(b"\n"):
                file.seek(at)
                break
            ev = json.loads(line)
            if ev['type']=='tool_batch':
                actions += len(ev['calls'])
            if ev['type']=='turn_end':
                print('End',round(elapsed,2),ev['committed'],actions,flush=True)
                ended = elapsed
        if ended and elapsed-ended>.3:
            os.write(fd,b"/quit\r")
            child.wait(timeout=5)
        if not ended and (elapsed>44 or actions>11) and not stop:
            os.write(fd,b"\033[27u")
            stop = elapsed
        if (not sent and elapsed>10) or (stop and elapsed-stop>8):
            raise RuntimeError('timeout')
    assert child.returncode == 0 and file is not None
finally:
    if child.poll() is None:
        child.kill()
        child.wait()
    os.close(fd)
    os.close(slave)
    if file: file.close()
print('script unchanged', Path('audit.py').read_text()==script)
log=next(Path('/history').glob('*.jsonl'))
ev=list(map(json.loads,log.read_text().splitlines()))
answer=''.join(e['text'] for e in ev if e['type']=='answer')
if case=='repair':
    code='from convert import tenths; assert [tenths(x) for x in [0.5, -1.2, 10.0, 2.7]] == [5,-12,100,27]'
    ok=subprocess.run(['python3','-c',code],timeout=4).returncode==0
else:
    expected=dict(receipt='RX83K',team='violet',middle='9405',gap='NC155')[case]
    ok=expected.lower() in answer.lower()
print("Verify",ok,'partial',sum(e['type']=='tool_result' and 'PARTIAL ' in e['text'][:16] for e in ev))
